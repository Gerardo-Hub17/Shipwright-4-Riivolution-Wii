/*
 * Dibujo con GX para el backend grafico de Fast3D en Wii.
 *
 * Este archivo y WiiGX.cpp no conocen los tipos de Fast3D (su tipo Mtx choca con el
 * de libogc): reciben todo en estructuras simples y lo traducen a GX. El enlace con
 * Fast3D esta en WiiGraphics.cpp.
 *
 * Como se dibuja:
 *  - Fast3D entrega vertices en coordenadas de recorte (x, y, z, w). Aqui se divide
 *    entre w y se manda a GX con una proyeccion ortografica; la textura va como
 *    (s/w, t/w, 1/w) en la "normal" y GX la divide por pixel, asi queda bien
 *    en perspectiva.
 *  - El combinador de colores de la N64 se traduce a etapas TEV (ver WiiGX.cpp).
 *  - Las texturas se convierten a RGB565, RGB5A3, IA8 o RGBA8 segun su contenido.
 */
#ifndef WII_GX_H
#define WII_GX_H

#include <stddef.h>
#include <stdint.h>

namespace WiiGx {

/* Valores de los elementos del combinador: iguales a SHADER_* de interpreter.h */
enum Item {
    ITEM_0 = 0,
    ITEM_INPUT_1 = 1, /* ... hasta ITEM_INPUT_7 = 7 */
    ITEM_TEXEL0 = 8,
    ITEM_TEXEL0A = 9,
    ITEM_TEXEL1 = 10,
    ITEM_TEXEL1A = 11,
    ITEM_1 = 12,
    ITEM_COMBINED = 13,
    ITEM_NOISE = 14,
};

/* Un combinador de colores de la N64 con sus opciones (lo que Fast3D llama CCFeatures) */
struct Shader {
    int c[2][2][4]; /* [ciclo][color/alfa][a,b,c,d] */
    bool doSingle[2][2];
    bool doMultiply[2][2];
    bool doMix[2][2];
    bool colorAlphaSame[2];
    bool alpha;
    bool fog;
    bool textureEdge;
    bool twoCycle;
    bool alphaThreshold;
    bool invisible;
    bool grayscale;
    bool usedTextures[2];
    bool clamp[2][2];
    int numInputs;

    /* Lo calcula Prepare(): disposicion de un vertice en el bufer de Fast3D */
    int numFloats;
    int uvOffset[2];
    int fogOffset;
    int inputOffset;
    uint8_t usedInputs; /* bit j: la entrada j+1 aparece en alguna formula */
    void* cache;        /* programas TEV ya generados */
};

bool Init(); /* false si no se pudo preparar el video */
void Shutdown();

void StartFrame();
void EndFrame();    /* copia la imagen a pantalla */
void FinishFrame(); /* espera a la GPU y cambia de pantalla */

void Prepare(Shader* shader);
void Draw(Shader* shader, const float* vertices, size_t floatCount, size_t triangleCount);

uint32_t NewTexture();
void DeleteTexture(uint32_t id);
void SelectTexture(int tile, uint32_t id);
void UploadTexture(const uint8_t* rgba, uint32_t width, uint32_t height);
void SetSampler(int tile, bool linear, uint32_t cms, uint32_t cmt);
void SetFilterMode(int mode); /* 0 tres puntos, 1 lineal, 2 ninguno */

void SetDepth(bool test, bool mask, bool decal);
void SetViewport(int x, int y, int width, int height); /* origen abajo a la izquierda */
void SetScissor(int x, int y, int width, int height);
void SetBlend(bool enabled);
void SetOffscreen(bool offscreen); /* true: no dibujar (framebuffers que no existen) */

void Clear(bool color, bool depth);
void ClearDepthRegion(int x, int y, int width, int height);
uint16_t PeekDepth(int x, int y);

struct Stats {
    uint32_t frames;
    uint64_t triangles;
    uint32_t drawCalls;
    uint32_t textures;
    uint32_t textureBytes; /* en uso ahora */
    uint32_t programs;
    uint32_t degraded; /* formulas que no cupieron en GX */
};
const Stats& GetStats();

constexpr int kWidth = 640;
constexpr int kHeight = 480;

} // namespace WiiGx

#endif
