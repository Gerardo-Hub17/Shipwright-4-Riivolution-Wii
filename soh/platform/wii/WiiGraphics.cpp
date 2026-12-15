/*
 * Backend grafico de Fast3D para Wii.
 *
 *  - RenderingWiiGX dibuja con GX (el dibujo esta en WiiGX.cpp).
 *  - RenderingWiiNull no dibuja nada: sirve para ver si el juego arranca aunque falle
 *    el dibujo. Se usa si existe el archivo "sin-gx.txt" en la carpeta del juego.
 *  - WindowWii es la ventana: video a 640x480, mandos (SDL) y salida con HOME.
 *
 * WiiCreateGraphicsBackends() es lo unico que libultraship pide (Fast3dWindow.cpp).
 */
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>

#include <SDL2/SDL.h>
#include <ogc/video.h> // no gccore.h: su tipo Mtx choca con el de Fast3D
#include <spdlog/spdlog.h>

#include "fast/Fast3dGui.h"
#include "fast/backends/gfx_rendering_api.h"
#include "fast/backends/gfx_window_manager_api.h"
#include "fast/interpreter.h"
#include "ship/Context.h"

#include "WiiGX.h"
#include "WiiSystem.h"

// Los elementos del combinador deben coincidir con los de Fast3D
static_assert(static_cast<int>(WiiGx::ITEM_0) == static_cast<int>(SHADER_0) &&
                  static_cast<int>(WiiGx::ITEM_INPUT_1) == static_cast<int>(SHADER_INPUT_1) &&
                  static_cast<int>(WiiGx::ITEM_TEXEL0) == static_cast<int>(SHADER_TEXEL0) &&
                  static_cast<int>(WiiGx::ITEM_TEXEL0A) == static_cast<int>(SHADER_TEXEL0A) &&
                  static_cast<int>(WiiGx::ITEM_TEXEL1) == static_cast<int>(SHADER_TEXEL1) &&
                  static_cast<int>(WiiGx::ITEM_TEXEL1A) == static_cast<int>(SHADER_TEXEL1A) &&
                  static_cast<int>(WiiGx::ITEM_1) == static_cast<int>(SHADER_1) &&
                  static_cast<int>(WiiGx::ITEM_COMBINED) == static_cast<int>(SHADER_COMBINED) &&
                  static_cast<int>(WiiGx::ITEM_NOISE) == static_cast<int>(SHADER_NOISE),
              "SHADER_* de Fast3D cambio: actualizar WiiGx::Item");

namespace Fast {

struct ShaderProgram {
    WiiGx::Shader gx;
};

namespace {

constexpr uint32_t kWidth = WiiGx::kWidth;
constexpr uint32_t kHeight = WiiGx::kHeight;

void FillShader(ShaderProgram& program, uint64_t shaderId0, uint64_t shaderId1) {
    CCFeatures f = {};
    gfx_cc_get_features(shaderId0, shaderId1, &f);
    WiiGx::Shader& s = program.gx;
    memset(&s, 0, sizeof(s));
    memcpy(s.c, f.c, sizeof(s.c));
    memcpy(s.doSingle, f.do_single, sizeof(s.doSingle));
    memcpy(s.doMultiply, f.do_multiply, sizeof(s.doMultiply));
    memcpy(s.doMix, f.do_mix, sizeof(s.doMix));
    memcpy(s.colorAlphaSame, f.color_alpha_same, sizeof(s.colorAlphaSame));
    s.alpha = f.opt_alpha;
    s.fog = f.opt_fog;
    s.textureEdge = f.opt_texture_edge;
    s.twoCycle = f.opt_2cyc;
    s.alphaThreshold = f.opt_alpha_threshold;
    s.invisible = f.opt_invisible;
    s.grayscale = f.opt_grayscale;
    for (int i = 0; i < 2; i++) {
        s.usedTextures[i] = f.usedTextures[i];
        s.clamp[i][0] = f.clamp[i][0];
        s.clamp[i][1] = f.clamp[i][1];
    }
    s.numInputs = f.numInputs;
    WiiGx::Prepare(&s);
}

/* Lo que el juego pidio dibujar, para saber que avanza */
struct DrawCounters {
    uint32_t frames = 0;
    uint64_t triangles = 0;
    uint32_t textures = 0;
    uint64_t textureBytes = 0;
};

class RenderingWiiBase : public GfxRenderingAPI {
  public:
    int GetMaxTextureSize() override {
        return 256; // el motor reserva un bufer de ancho x alto x 4 bytes
    }
    GfxClipParameters GetClipParameters() override {
        return { true, false }; // z de 0 a 1; y positiva hacia arriba
    }

    void UnloadShader(ShaderProgram* oldPrg) override {
    }
    void LoadShader(ShaderProgram* newPrg) override {
        mCurrent = newPrg;
    }
    void ClearShaderCache() override {
        mCurrent = nullptr;
        mShaders.clear();
    }
    ShaderProgram* CreateAndLoadNewShader(uint64_t shaderId0, uint64_t shaderId1) override {
        ShaderProgram& program = mShaders[{ shaderId0, shaderId1 }];
        FillShader(program, shaderId0, shaderId1);
        mCurrent = &program;
        return &program;
    }
    ShaderProgram* LookupShader(uint64_t shaderId0, uint64_t shaderId1) override {
        auto found = mShaders.find({ shaderId0, shaderId1 });
        return found == mShaders.end() ? nullptr : &found->second;
    }
    void ShaderGetInfo(ShaderProgram* prg, uint8_t* numInputs, bool usedTextures[2]) override {
        *numInputs = static_cast<uint8_t>(prg->gx.numInputs);
        usedTextures[0] = prg->gx.usedTextures[0];
        usedTextures[1] = prg->gx.usedTextures[1];
    }

    void OnResize() override {
    }
    int CreateFramebuffer() override {
        return ++mLastFramebuffer; // el 0 es la pantalla
    }
    void UpdateFramebufferParameters(int fbId, uint32_t width, uint32_t height, uint32_t msaaLevel, bool openglInvertY,
                                     bool renderTarget, bool hasDepthBuffer, bool canExtractDepth) override {
    }
    void CopyFramebuffer(int fbDstId, int fbSrcId, int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0,
                         int dstX1, int dstY1) override {
    }
    void ReadFramebufferToCPU(int fbId, uint32_t width, uint32_t height, uint16_t* rgba16Buf) override {
        std::fill_n(rgba16Buf, static_cast<size_t>(width) * height, 0);
    }
    void ResolveMSAAColorBuffer(int fbIdTarget, int fbIdSrc) override {
    }
    void* GetFramebufferTextureId(int fbId) override {
        return nullptr;
    }
    void SelectTextureFb(int fbId) override {
    }
    void SetTextureFilter(FilteringMode mode) override {
        mFilter = mode;
    }
    FilteringMode GetTextureFilter() override {
        return mFilter;
    }
    void SetSrgbMode() override {
    }
    ImTextureID GetTextureById(int id) override {
        return {};
    }
    void SetCurrentPrimDepth(float depth) override {
    }

  protected:
    std::map<std::pair<uint64_t, uint64_t>, ShaderProgram> mShaders;
    ShaderProgram* mCurrent = nullptr;
    int mLastFramebuffer = 0;
    FilteringMode mFilter = FILTER_THREE_POINT;
};

class RenderingWiiNull final : public RenderingWiiBase {
  public:
    const char* GetName() override {
        return "Wii (sin dibujar)";
    }

    uint32_t NewTexture() override {
        return ++mLastTexture;
    }
    void SelectTexture(int tile, uint32_t textureId) override {
    }
    void UploadTexture(const uint8_t* rgba32Buf, uint32_t width, uint32_t height) override {
        mCounters.textures++;
        mCounters.textureBytes += static_cast<uint64_t>(width) * height * 4;
    }
    void SetSamplerParameters(int sampler, bool linearFilter, uint32_t cms, uint32_t cmt) override {
    }
    void SetDepthTestAndMask(bool depthTest, bool zUpd) override {
    }
    void SetZmodeDecal(bool decal) override {
    }
    void SetViewport(int x, int y, int width, int height) override {
    }
    void SetScissor(int x, int y, int width, int height) override {
    }
    void SetUseAlpha(bool useAlpha) override {
    }
    void DrawTriangles(float bufVbo[], size_t bufVboLen, size_t bufVboNumTris) override {
        mCounters.triangles += bufVboNumTris;
    }

    void Init() override {
    }
    void StartFrame() override {
    }
    void EndFrame() override {
        mCounters.frames++;
        // El primero, a los pocos segundos y luego cada 10 segundos
        if (mCounters.frames == 1) {
            WiiSystem_Step("Primer cuadro completo");
        }
        if (mCounters.frames == 1 || mCounters.frames == 60 || mCounters.frames % 600 == 0) {
            SPDLOG_INFO("Cuadro {}: {} triangulos, {} texturas ({} KB)", mCounters.frames, mCounters.triangles,
                        mCounters.textures, mCounters.textureBytes / 1024);
        }
    }
    void FinishRender() override {
    }

    void StartDrawToFramebuffer(int fbId, float noiseScale) override {
    }
    void ClearFramebuffer(bool color, bool depth) override {
    }
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
    GetPixelDepth(int fbId, const std::set<std::pair<float, float>>& coordinates) override {
        std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff> depths;
        for (const auto& coordinate : coordinates) {
            depths.emplace(coordinate, 0xFFFC); // lo mas lejano: nada delante
        }
        return depths;
    }
    void DeleteTexture(uint32_t texId) override {
    }

  private:
    DrawCounters mCounters;
    uint32_t mLastTexture = 0;
};

class RenderingWiiGX final : public RenderingWiiBase {
  public:
    const char* GetName() override {
        return "Wii (GX)";
    }

    uint32_t NewTexture() override {
        return WiiGx::NewTexture();
    }
    void SelectTexture(int tile, uint32_t textureId) override {
        WiiGx::SelectTexture(tile, textureId);
    }
    void UploadTexture(const uint8_t* rgba32Buf, uint32_t width, uint32_t height) override {
        WiiGx::UploadTexture(rgba32Buf, width, height);
    }
    void SetSamplerParameters(int sampler, bool linearFilter, uint32_t cms, uint32_t cmt) override {
        WiiGx::SetSampler(sampler, linearFilter, cms, cmt);
    }
    void SetDepthTestAndMask(bool depthTest, bool zUpd) override {
        mDepthTest = depthTest;
        mDepthMask = zUpd;
        WiiGx::SetDepth(mDepthTest, mDepthMask, mDecal);
    }
    void SetZmodeDecal(bool decal) override {
        mDecal = decal;
        WiiGx::SetDepth(mDepthTest, mDepthMask, mDecal);
    }
    void SetViewport(int x, int y, int width, int height) override {
        WiiGx::SetViewport(x, y, width, height);
    }
    void SetScissor(int x, int y, int width, int height) override {
        WiiGx::SetScissor(x, y, width, height);
    }
    void SetUseAlpha(bool useAlpha) override {
        WiiGx::SetBlend(useAlpha);
    }
    void DrawTriangles(float bufVbo[], size_t bufVboLen, size_t bufVboNumTris) override {
        if (!mDrewOnce) {
            mDrewOnce = true;
            WiiSystem_Step("Primer dibujo");
        }
        if (mCurrent != nullptr) {
            WiiGx::Draw(&mCurrent->gx, bufVbo, bufVboLen, bufVboNumTris);
        }
    }

    void Init() override {
        if (!WiiGx::Init()) {
            WiiSystem_Fail("No se pudo preparar el video (GX)");
        }
        WiiSystem_Step("GX listo");
    }
    void StartFrame() override {
        if (!mStartedOnce) {
            mStartedOnce = true;
            WiiSystem_Step("Primer cuadro: empieza");
        }
        WiiGx::StartFrame();
    }
    void EndFrame() override {
        WiiGx::EndFrame();
        const WiiGx::Stats& st = WiiGx::GetStats();
        if (st.frames == 1) {
            WiiSystem_Step("Primer cuadro dibujado");
        }
        if (st.frames == 1 || st.frames == 60 || st.frames % 600 == 0) {
            SPDLOG_INFO("Cuadro {}: {} triangulos, {} dibujos, {} texturas ({} KB), {} programas, {} formulas sin cupo",
                        st.frames, st.triangles, st.drawCalls, st.textures, st.textureBytes / 1024, st.programs,
                        st.degraded);
        }
    }
    void FinishRender() override {
        WiiGx::FinishFrame();
        if (!mFinishedOnce) {
            mFinishedOnce = true;
            WiiSystem_Step("Primer cuadro: GPU lista");
        }
    }

    void StartDrawToFramebuffer(int fbId, float noiseScale) override {
        // Solo existe la pantalla (fb 0). Lo que el juego dibuje en otros se descarta
        WiiGx::SetOffscreen(fbId != 0);
    }
    void ClearFramebuffer(bool color, bool depth) override {
        WiiGx::Clear(color, depth);
    }
    void ClearDepthRegion(int x, int y, int w, int h) override {
        WiiGx::ClearDepthRegion(x, y, w, h);
    }
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
    GetPixelDepth(int fbId, const std::set<std::pair<float, float>>& coordinates) override {
        std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff> depths;
        for (const auto& coordinate : coordinates) {
            depths.emplace(coordinate,
                           WiiGx::PeekDepth(static_cast<int>(coordinate.first), static_cast<int>(coordinate.second)));
        }
        return depths;
    }
    void DeleteTexture(uint32_t texId) override {
        WiiGx::DeleteTexture(texId);
    }
    void SetTextureFilter(FilteringMode mode) override {
        RenderingWiiBase::SetTextureFilter(mode);
        WiiGx::SetFilterMode(static_cast<int>(mode));
    }

  private:
    bool mDepthTest = false;
    bool mDepthMask = false;
    bool mDecal = false;
    bool mStartedOnce = false;
    bool mDrewOnce = false;
    bool mFinishedOnce = false;
};

class WindowWii final : public GfxWindowBackend {
  public:
    void Init(const char* gameName, const char* apiName, bool startFullScreen, uint32_t width, uint32_t height,
              int32_t posX, int32_t posY) override {
        // La interfaz de ImGui se prepara sin ventana ni dibujante (Backend 0 = ninguno)
        GuiWindowInitData guiData = {};
        guiData.Backend = static_cast<WindowBackend>(0);
        std::dynamic_pointer_cast<Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui())->Init(guiData);
    }
    void Close() override {
        mIsRunning = false;
    }
    void SetKeyboardCallbacks(bool (*onKeyDown)(int), bool (*onKeyUp)(int), void (*onAllKeysUp)()) override {
    }
    void SetMouseCallbacks(bool (*onMouseButtonDown)(int), bool (*onMouseButtonUp)(int)) override {
    }
    void SetFullscreenChangedCallback(void (*onFullscreenChanged)(bool)) override {
    }
    void SetFullscreen(bool fullscreen) override {
    }
    void GetActiveWindowRefreshRate(uint32_t* refreshRate) override {
        *refreshRate = 60;
    }
    void SetCursorVisibility(bool visibility) override {
    }
    void SetMousePos(int32_t posX, int32_t posY) override {
    }
    void GetMousePos(int32_t* x, int32_t* y) override {
        *x = 0;
        *y = 0;
    }
    void GetMouseDelta(int32_t* x, int32_t* y) override {
        *x = 0;
        *y = 0;
    }
    void GetMouseWheel(float* x, float* y) override {
        *x = 0.0f;
        *y = 0.0f;
    }
    bool GetMouseState(uint32_t btn) override {
        return false;
    }
    void SetMouseCapture(bool capture) override {
    }
    bool IsMouseCaptured() override {
        return false;
    }
    void GetDimensions(uint32_t* width, uint32_t* height, int32_t* posX, int32_t* posY) override {
        *width = kWidth;
        *height = kHeight;
        *posX = 0;
        *posY = 0;
    }
    void SetDimensions(uint32_t width, uint32_t height, int32_t posX, int32_t posY) override {
    }
    Ship::WindowRect GetPrimaryMonitorRect() override {
        return { 0, 0, static_cast<int32_t>(kWidth), static_cast<int32_t>(kHeight) };
    }
    void HandleEvents() override {
        SDL_Event event;
        SDL_PumpEvents();
        // Los avisos de mandos conectados y desconectados se dejan en la cola: los lee libultraship
        while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_CONTROLLERDEVICEADDED - 1) > 0 ||
               SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_CONTROLLERDEVICEREMOVED + 1, SDL_LASTEVENT) > 0) {
            if (event.type == SDL_QUIT) {
                Close();
            }
        }
        if (WiiSystem_PollExit()) {
            Close();
        }
    }
    bool IsFrameReady() override {
        return true;
    }
    void SwapBuffersBegin() override {
    }
    void SwapBuffersEnd() override {
        // Marca el ritmo y deja correr a los demas hilos (audio, carga de recursos)
        VIDEO_WaitVSync();
    }
    double GetTime() override {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    int GetTargetFps() override {
        return static_cast<int>(mTargetFps);
    }
    void SetTargetFps(int fps) override {
        mTargetFps = fps;
    }
    void SetMaxFrameLatency(int latency) override {
    }
    const char* GetKeyName(int scancode) override {
        return "";
    }
    bool CanDisableVsync() override {
        return false;
    }
    bool IsRunning() override {
        return mIsRunning;
    }
    void Destroy() override {
    }
    bool IsFullscreen() override {
        return true;
    }
};

} // namespace

void WiiCreateGraphicsBackends(GfxRenderingAPI** rendering, GfxWindowBackend** window) {
    if (access("sin-gx.txt", F_OK) == 0) {
        WiiSystem_Report("sin-gx.txt: el juego corre sin dibujar");
        *rendering = new RenderingWiiNull();
    } else {
        *rendering = new RenderingWiiGX();
    }
    *window = new WindowWii();
}

} // namespace Fast
