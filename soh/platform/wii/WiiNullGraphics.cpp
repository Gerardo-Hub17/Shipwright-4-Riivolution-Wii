/*
 * Backend grafico vacio para Wii.
 *
 * El juego corre entero: carga recursos y recorre las listas de dibujo, pero no
 * dibuja nada, asi que la pantalla sigue mostrando el registro. Sirve para llegar
 * lo mas lejos posible antes de escribir el backend de GX, que ocupara su lugar:
 * WiiCreateGraphicsBackends() es lo unico que libultraship pide (Fast3dWindow.cpp).
 */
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

#include "WiiSystem.h"

namespace Fast {

struct ShaderProgram {
    uint8_t numInputs;
    bool usedTextures[2];
};

namespace {

constexpr uint32_t kWidth = 640;
constexpr uint32_t kHeight = 480;

/* Lo que el juego pidio dibujar, para saber que avanza */
struct DrawCounters {
    uint32_t frames = 0;
    uint64_t triangles = 0;
    uint32_t textures = 0;
    uint64_t textureBytes = 0;
};

class RenderingWiiNull final : public GfxRenderingAPI {
  public:
    const char* GetName() override {
        return "Wii (sin dibujar)";
    }
    int GetMaxTextureSize() override {
        return 1024; // el maximo de GX
    }
    GfxClipParameters GetClipParameters() override {
        return { false, false };
    }

    void UnloadShader(ShaderProgram* oldPrg) override {
    }
    void LoadShader(ShaderProgram* newPrg) override {
    }
    void ClearShaderCache() override {
        mShaders.clear();
    }
    ShaderProgram* CreateAndLoadNewShader(uint64_t shaderId0, uint64_t shaderId1) override {
        CCFeatures features = {};
        gfx_cc_get_features(shaderId0, shaderId1, &features);
        ShaderProgram& program = mShaders[{ shaderId0, shaderId1 }];
        program = { static_cast<uint8_t>(features.numInputs), { features.usedTextures[0], features.usedTextures[1] } };
        return &program;
    }
    ShaderProgram* LookupShader(uint64_t shaderId0, uint64_t shaderId1) override {
        auto found = mShaders.find({ shaderId0, shaderId1 });
        return found == mShaders.end() ? nullptr : &found->second;
    }
    void ShaderGetInfo(ShaderProgram* prg, uint8_t* numInputs, bool usedTextures[2]) override {
        *numInputs = prg->numInputs;
        usedTextures[0] = prg->usedTextures[0];
        usedTextures[1] = prg->usedTextures[1];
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
    void OnResize() override {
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

    int CreateFramebuffer() override {
        return ++mLastFramebuffer; // el 0 es la pantalla
    }
    void UpdateFramebufferParameters(int fbId, uint32_t width, uint32_t height, uint32_t msaaLevel, bool openglInvertY,
                                     bool renderTarget, bool hasDepthBuffer, bool canExtractDepth) override {
    }
    void StartDrawToFramebuffer(int fbId, float noiseScale) override {
    }
    void CopyFramebuffer(int fbDstId, int fbSrcId, int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0,
                         int dstX1, int dstY1) override {
    }
    void ClearFramebuffer(bool color, bool depth) override {
    }
    void ReadFramebufferToCPU(int fbId, uint32_t width, uint32_t height, uint16_t* rgba16Buf) override {
        std::fill_n(rgba16Buf, static_cast<size_t>(width) * height, 0);
    }
    void ResolveMSAAColorBuffer(int fbIdTarget, int fbIdSrc) override {
    }
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
    GetPixelDepth(int fbId, const std::set<std::pair<float, float>>& coordinates) override {
        std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff> depths;
        for (const auto& coordinate : coordinates) {
            depths.emplace(coordinate, 0xFFFC); // lo mas lejano: nada delante
        }
        return depths;
    }
    void* GetFramebufferTextureId(int fbId) override {
        return nullptr;
    }
    void SelectTextureFb(int fbId) override {
    }
    void DeleteTexture(uint32_t texId) override {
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

  private:
    std::map<std::pair<uint64_t, uint64_t>, ShaderProgram> mShaders;
    DrawCounters mCounters;
    uint32_t mLastTexture = 0;
    int mLastFramebuffer = 0;
    FilteringMode mFilter = FILTER_LINEAR;
};

class WindowWiiNull final : public GfxWindowBackend {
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
    *rendering = new RenderingWiiNull();
    *window = new WindowWiiNull();
}

} // namespace Fast
