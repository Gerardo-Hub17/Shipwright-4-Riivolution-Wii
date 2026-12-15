/*
 * Dibujo con GX (libogc) para Fast3D. Ver WiiGX.h.
 *
 * NO PROBADO EN UNA WII: se compila y se enlaza, pero nadie lo ha visto dibujar.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <malloc.h>

#include <algorithm>
#include <vector>

#include <math.h>
#include <unistd.h>

#include "WiiGX.h"
#include "WiiSystem.h"

namespace WiiGx {
namespace {

constexpr u32 kFifoSize = 256 * 1024;
constexpr uint32_t kMaxTextureBytes = 32 * 1024; // lo que cabe en una region de la cache de texturas
constexpr uint32_t kMaxTextureSide = 1024;
constexpr float kDecalBias = 1.5e-5f; // el "polygon offset" del modo decal

Stats sStats = {};

/* ------------------------------------------------------------------------- */
/*  Estado general                                                            */
/* ------------------------------------------------------------------------- */

bool sReady = false;
bool sFrameOn = false;
GXRModeObj sMode;
void* sXfb[2] = { nullptr, nullptr };
int sCurrentXfb = 0;
void* sFifo = nullptr;
bool sEfbClean = true;
bool sNeedDrawDone = false;
bool sDisplayOn = false; /* ya se muestra lo que dibuja GX (antes se ve el registro) */
bool sDebug = false;     /* gx-debug.txt: registro detallado y espera a la GPU en cada dibujo */
int sDebugDraws = 0;
volatile bool sDrawDoneFlag = false;

enum DirtyBits : uint32_t {
    DIRTY_VIEWPORT = 1,
    DIRTY_SCISSOR = 2,
    DIRTY_ZMODE = 4,
    DIRTY_BLEND = 8,
    DIRTY_ALL = 15,
};
uint32_t sDirty = DIRTY_ALL;

int sVpX = 0, sVpY = 0, sVpW = kWidth, sVpH = kHeight;
int sScX = 0, sScY = 0, sScW = kWidth, sScH = kHeight;
bool sScissorEmpty = false;
bool sDepthTest = false, sDepthMask = false, sDecal = false;
bool sBlend = false;
bool sOffscreen = false;

/* ------------------------------------------------------------------------- */
/*  Texturas                                                                  */
/* ------------------------------------------------------------------------- */

struct Texture {
    void* data = nullptr;
    uint16_t width = 0; /* con relleno, multiplo de 4 */
    uint16_t height = 0;
    uint16_t origWidth = 0; /* el tamano que cuenta Fast3D (tras reducir) */
    uint16_t origHeight = 0;
    uint32_t bytes = 0;
    uint8_t format = GX_TF_RGB565;
    uint32_t cms = 0;
    uint32_t cmt = 0;
    bool linear = true;
};

std::vector<Texture> sTextures(1); /* el 0 no se usa */
std::vector<void*> sPendingFree;
uint32_t sCurrentTexture[2] = { 0, 0 };
int sActiveTile = 0;
bool sTexDirty = false;
int sFilterMode = 0;
Texture sDummy;

void FreeLater(void* data) {
    if (data != nullptr) {
        sPendingFree.push_back(data);
    }
}

inline bool IsPow2(uint32_t v) {
    return v != 0 && (v & (v - 1)) == 0;
}

uint8_t WrapFor(uint32_t cm, bool pow2) {
    if (cm & 2) { /* G_TX_CLAMP */
        return GX_CLAMP;
    }
    if (!pow2) {
        return GX_CLAMP; /* GX solo repite texturas de lado potencia de 2 */
    }
    return (cm & 1) ? GX_MIRROR : GX_REPEAT; /* G_TX_MIRROR */
}

/* Lee un pixel repitiendo el borde, para el relleno hasta multiplo de 4 */
inline const uint8_t* Pixel(const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t x, uint32_t y) {
    if (x >= w) {
        x = w - 1;
    }
    if (y >= h) {
        y = h - 1;
    }
    return rgba + (static_cast<size_t>(y) * w + x) * 4;
}

inline uint16_t To565(const uint8_t* p) {
    uint32_t r = (p[0] * 31 + 127) / 255;
    uint32_t g = (p[1] * 63 + 127) / 255;
    uint32_t b = (p[2] * 31 + 127) / 255;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline uint16_t To5A3(const uint8_t* p) {
    if (p[3] >= 224) { /* opaco: 1 + RGB555 */
        uint32_t r = (p[0] * 31 + 127) / 255;
        uint32_t g = (p[1] * 31 + 127) / 255;
        uint32_t b = (p[2] * 31 + 127) / 255;
        return static_cast<uint16_t>(0x8000 | (r << 10) | (g << 5) | b);
    }
    uint32_t a = p[3] >> 5;
    uint32_t r = (p[0] * 15 + 127) / 255;
    uint32_t g = (p[1] * 15 + 127) / 255;
    uint32_t b = (p[2] * 15 + 127) / 255;
    return static_cast<uint16_t>((a << 12) | (r << 8) | (g << 4) | b);
}

void ConvertTiles(const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t wp, uint32_t hp, uint8_t format, uint8_t* out) {
    for (uint32_t ty = 0; ty < hp; ty += 4) {
        for (uint32_t tx = 0; tx < wp; tx += 4) {
            if (format == GX_TF_RGBA8) {
                for (uint32_t py = 0; py < 4; py++) {
                    for (uint32_t px = 0; px < 4; px++) {
                        const uint8_t* p = Pixel(rgba, w, h, tx + px, ty + py);
                        uint32_t o = (py * 4 + px) * 2;
                        out[o] = p[3];
                        out[o + 1] = p[0];
                        out[o + 32] = p[1];
                        out[o + 33] = p[2];
                    }
                }
                out += 64;
            } else {
                uint16_t* tile = reinterpret_cast<uint16_t*>(out);
                for (uint32_t py = 0; py < 4; py++) {
                    for (uint32_t px = 0; px < 4; px++) {
                        const uint8_t* p = Pixel(rgba, w, h, tx + px, ty + py);
                        uint16_t value;
                        if (format == GX_TF_RGB565) {
                            value = To565(p);
                        } else if (format == GX_TF_RGB5A3) {
                            value = To5A3(p);
                        } else { /* GX_TF_IA8: alfa arriba, intensidad abajo */
                            value = static_cast<uint16_t>((p[3] << 8) | p[0]);
                        }
                        tile[py * 4 + px] = value;
                    }
                }
                out += 32;
            }
        }
    }
}

/* Reduce a la mitad por lado, promediando */
void HalveImage(std::vector<uint8_t>& image, uint32_t& w, uint32_t& h) {
    uint32_t nw = std::max<uint32_t>(1, w / 2);
    uint32_t nh = std::max<uint32_t>(1, h / 2);
    std::vector<uint8_t> out(static_cast<size_t>(nw) * nh * 4);
    for (uint32_t y = 0; y < nh; y++) {
        for (uint32_t x = 0; x < nw; x++) {
            uint32_t sum[4] = { 0, 0, 0, 0 };
            for (uint32_t dy = 0; dy < 2; dy++) {
                for (uint32_t dx = 0; dx < 2; dx++) {
                    const uint8_t* p = Pixel(image.data(), w, h, x * 2 + dx, y * 2 + dy);
                    for (int c = 0; c < 4; c++) {
                        sum[c] += p[c];
                    }
                }
            }
            for (int c = 0; c < 4; c++) {
                out[(static_cast<size_t>(y) * nw + x) * 4 + c] = static_cast<uint8_t>(sum[c] / 4);
            }
        }
    }
    image.swap(out);
    w = nw;
    h = nh;
}

uint32_t BytesFor(uint8_t format, uint32_t w, uint32_t h) {
    uint32_t wp = (w + 3) & ~3u;
    uint32_t hp = (h + 3) & ~3u;
    return wp * hp * (format == GX_TF_RGBA8 ? 4 : 2);
}

/* ------------------------------------------------------------------------- */
/*  Combinador -> TEV                                                         */
/* ------------------------------------------------------------------------- */

enum Kind : uint8_t {
    K_ZERO,
    K_ONE,
    K_HALF,
    K_TEX,    /* color de la textura (en alfa: su alfa) */
    K_TEXA,   /* alfa de la textura repartido en RGB */
    K_RAS,    /* color del vertice */
    K_REG,    /* registro TEV 0..2 */
    K_REGA,   /* su alfa repartido en RGB */
    K_KONST,  /* constante K0..K3 */
    K_KONSTA, /* su alfa repartido en RGB */
    K_PREV,   /* resultado de la etapa anterior */
    K_PREVA,
    K_TEMP, /* el registro de trabajo de las formulas de dos etapas */
};

struct Operand {
    Kind kind = K_ZERO;
    uint8_t idx = 0; /* registro o konst */
    uint8_t tex = 0; /* textura 0 o 1 */
};

enum FormulaKind { F_SINGLE, F_MUL, F_MIX, F_GENERAL };

struct Formula {
    FormulaKind kind = F_SINGLE;
    Operand a, b, c, d;
};

struct MicroOp {
    Operand a, b, c, d;
    bool sub = false;
    bool clamp = true;
};

constexpr uint8_t kNone = 0xFF;

struct Stage {
    uint8_t texSlot = kNone; /* textura 0 o 1 */
    uint8_t texCoord = kNone;
    uint8_t chan = kNone; /* 0: color 0, 1: color 1 */
    uint8_t cIn[4] = { GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO };
    uint8_t aIn[4] = { GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO };
    uint8_t cOp = GX_TEV_ADD, cClamp = GX_TRUE, cDest = GX_TEVPREV;
    uint8_t aOp = GX_TEV_ADD, aClamp = GX_TRUE, aDest = GX_TEVPREV;
    uint8_t kc = kNone; /* kNone: ninguna, se deja la constante 1 */
    uint8_t ka = kNone;
};

struct SlotLoc {
    uint8_t kind = 0; /* 0 sin sitio, 1 registro TEV, 2 constante K */
    uint8_t idx = 0;
};

struct Compiled {
    uint16_t mask = 0;
    uint8_t numStages = 0;
    Stage stages[16];
    SlotLoc slot[7];
    int8_t rasRgbSlot = -1;
    int8_t rasAlphaSlot = -1;
    uint8_t numTex = 0;
    uint8_t coordOfTex[2] = { kNone, kNone };
    uint8_t texOfCoord[2] = { 0, 0 };
    bool fog = false;
    uint8_t alphaFunc = GX_ALWAYS;
    uint8_t alphaRef = 0;
};

struct Cache {
    std::vector<Compiled*> list;
};

/* Lo que ayuda a traducir un operando */
struct Builder {
    const Shader* sh;
    Compiled* out;
    uint8_t tempReg = GX_TEVPREV;  /* registro de trabajo (id de GX) */
    std::vector<uint8_t> freeRegs; /* ids de GX libres de constantes */
    bool varyRgb[7] = {};
    bool varyA[7] = {};
};

Operand RegOperand(uint8_t gxId, bool alphaSplat) {
    Operand o;
    if (gxId == GX_TEVPREV) {
        o.kind = alphaSplat ? K_PREVA : K_PREV;
    } else {
        o.kind = alphaSplat ? K_REGA : K_REG;
        o.idx = static_cast<uint8_t>(gxId - GX_TEVREG0);
    }
    return o;
}

Operand Resolve(const Builder& b, int item, int cycle, bool isAlpha) {
    Operand o;
    const Shader& sh = *b.sh;
    if (item >= ITEM_INPUT_1 && item <= ITEM_INPUT_1 + 6) {
        int j = item - ITEM_INPUT_1;
        bool varies = isAlpha ? b.varyA[j] : b.varyRgb[j];
        if (varies) {
            o.kind = K_RAS;
        } else if (b.out->slot[j].kind == 1) {
            o.kind = K_REG;
            o.idx = b.out->slot[j].idx;
        } else if (b.out->slot[j].kind == 2) {
            o.kind = K_KONST;
            o.idx = b.out->slot[j].idx;
        } else {
            sStats.degraded++;
        }
        return o;
    }
    switch (item) {
        case ITEM_0:
            return o;
        case ITEM_1:
            o.kind = K_ONE;
            return o;
        case ITEM_TEXEL0:
        case ITEM_TEXEL0A:
        case ITEM_TEXEL1:
        case ITEM_TEXEL1A: {
            bool isTexel0 = item == ITEM_TEXEL0 || item == ITEM_TEXEL0A;
            int slot = (cycle == 0) == isTexel0 ? 0 : 1; /* en el 2.o ciclo se intercambian */
            if (!sh.usedTextures[slot]) {
                return o;
            }
            bool alphaOnly = item == ITEM_TEXEL0A || item == ITEM_TEXEL1A;
            o.kind = (alphaOnly && !isAlpha) ? K_TEXA : K_TEX;
            o.tex = static_cast<uint8_t>(slot);
            return o;
        }
        case ITEM_COMBINED:
            if (cycle > 0) {
                o.kind = K_PREV;
            }
            return o;
        case ITEM_NOISE:
            o.kind = K_HALF; /* el ruido no se imita */
            return o;
    }
    return o;
}

Formula MakeFormula(const Builder& b, int cycle, bool isAlpha) {
    const Shader& sh = *b.sh;
    int ch = (isAlpha && !sh.colorAlphaSame[cycle]) ? 1 : 0;
    Formula f;
    const int* c = sh.c[cycle][ch];
    Operand A = Resolve(b, c[0], cycle, isAlpha);
    Operand B = Resolve(b, c[1], cycle, isAlpha);
    Operand C = Resolve(b, c[2], cycle, isAlpha);
    Operand D = Resolve(b, c[3], cycle, isAlpha);
    if (sh.doSingle[cycle][ch]) {
        f.kind = F_SINGLE;
        f.d = D;
    } else if (sh.doMultiply[cycle][ch]) {
        f.kind = F_MUL;
        f.a = A;
        f.c = C;
    } else if (sh.doMix[cycle][ch]) {
        f.kind = F_MIX;
        f.a = A;
        f.b = B;
        f.c = C;
    } else {
        f.kind = F_GENERAL;
        f.a = A;
        f.b = B;
        f.c = C;
        f.d = D;
    }
    return f;
}

/* Una formula de la N64 son una o dos etapas TEV (una etapa hace d + (1-c)*a + c*b) */
int ToMicroOps(const Formula& f, MicroOp* ops) {
    Operand zero;
    switch (f.kind) {
        case F_SINGLE:
            ops[0].a = ops[0].b = ops[0].c = zero;
            ops[0].d = f.d;
            return 1;
        case F_MUL: /* a * c */
            ops[0].a = zero;
            ops[0].b = f.a;
            ops[0].c = f.c;
            ops[0].d = zero;
            return 1;
        case F_MIX: /* b + (a - b) * c = (1-c)*b + c*a */
            ops[0].a = f.b;
            ops[0].b = f.a;
            ops[0].c = f.c;
            ops[0].d = zero;
            return 1;
        case F_GENERAL:
        default:
            if (f.b.kind == K_ZERO) { /* a * c + d */
                ops[0].a = zero;
                ops[0].b = f.a;
                ops[0].c = f.c;
                ops[0].d = f.d;
                return 1;
            }
            /* (a - b) * c + d, en dos etapas: t = d - b*c ; t + a*c */
            ops[0].a = zero;
            ops[0].b = f.b;
            ops[0].c = f.c;
            ops[0].d = f.d;
            ops[0].sub = true;
            ops[0].clamp = false;
            ops[1].a = zero;
            ops[1].b = f.a;
            ops[1].c = f.c;
            ops[1].d.kind = K_TEMP;
            return 2;
    }
}

bool UsesTex(const Operand& o) {
    return o.kind == K_TEX || o.kind == K_TEXA;
}

/* Traduce un operando a la entrada de color de GX. kc recibe la constante pedida */
uint8_t ColorIn(const Operand& o, uint8_t* kc, bool* conflict) {
    auto wantK = [&](uint8_t sel) {
        if (*kc != kNone && *kc != sel) {
            *conflict = true;
        }
        *kc = sel;
        return static_cast<uint8_t>(GX_CC_KONST);
    };
    switch (o.kind) {
        case K_ONE:
            return GX_CC_ONE;
        case K_HALF:
            return GX_CC_HALF;
        case K_TEX:
            return GX_CC_TEXC;
        case K_TEXA:
            return GX_CC_TEXA;
        case K_RAS:
            return GX_CC_RASC;
        case K_REG:
            return static_cast<uint8_t>(GX_CC_C0 + 2 * o.idx);
        case K_REGA:
            return static_cast<uint8_t>(GX_CC_A0 + 2 * o.idx);
        case K_KONST:
            return wantK(static_cast<uint8_t>(GX_TEV_KCSEL_K0 + o.idx));
        case K_KONSTA:
            return wantK(static_cast<uint8_t>(GX_TEV_KCSEL_K0_A + o.idx));
        case K_PREV:
            return GX_CC_CPREV;
        case K_PREVA:
            return GX_CC_APREV;
        default:
            return GX_CC_ZERO;
    }
}

uint8_t AlphaIn(const Operand& o, uint8_t* ka, bool* conflict) {
    auto wantK = [&](uint8_t sel) {
        if (*ka != kNone && *ka != sel) {
            *conflict = true;
        }
        *ka = sel;
        return static_cast<uint8_t>(GX_CA_KONST);
    };
    switch (o.kind) {
        case K_ONE:
            return wantK(GX_TEV_KASEL_1);
        case K_HALF:
            return wantK(GX_TEV_KASEL_1_2);
        case K_TEX:
        case K_TEXA:
            return GX_CA_TEXA;
        case K_RAS:
            return GX_CA_RASA;
        case K_REG:
        case K_REGA:
            return static_cast<uint8_t>(GX_CA_A0 + o.idx);
        case K_KONST:
        case K_KONSTA:
            return wantK(static_cast<uint8_t>(GX_TEV_KASEL_K0_A + o.idx));
        case K_PREV:
        case K_PREVA:
            return GX_CA_APREV;
        default:
            return GX_CA_ZERO;
    }
}

/* Agrega una etapa que hace c y a en paralelo, repartiendo texturas si hacen falta dos */
void EmitStage(Builder& b, MicroOp color, MicroOp alpha, uint8_t dest, bool firstOfPair) {
    Compiled* out = b.out;
    Operand* cops[4] = { &color.a, &color.b, &color.c, &color.d };
    Operand* aops[4] = { &alpha.a, &alpha.b, &alpha.c, &alpha.d };

    /* el registro de trabajo */
    for (int i = 0; i < 4; i++) {
        if (cops[i]->kind == K_TEMP) {
            *cops[i] = RegOperand(b.tempReg, false);
        }
        if (aops[i]->kind == K_TEMP) {
            *aops[i] = RegOperand(b.tempReg, false);
        }
    }

    /* texturas pedidas por esta etapa */
    uint8_t slots[2] = { 0, 0 };
    int numSlots = 0;
    bool seen[2] = { false, false };
    for (int i = 0; i < 8; i++) {
        const Operand* o = i < 4 ? cops[i] : aops[i - 4];
        if (UsesTex(*o) && !seen[o->tex]) {
            seen[o->tex] = true;
            slots[numSlots++] = o->tex;
        }
    }
    if (numSlots == 2) {
        /* La etapa solo lee una textura: la segunda pasa antes a un registro */
        uint8_t extra = slots[1];
        uint8_t scratch = GX_TEVPREV;
        bool found = false;
        for (uint8_t reg : b.freeRegs) {
            if (reg != b.tempReg || firstOfPair) {
                scratch = reg;
                found = true;
                break;
            }
        }
        if (!found && b.tempReg != GX_TEVPREV && firstOfPair) {
            scratch = b.tempReg;
            found = true;
        }
        if (found) {
            Stage& pre = out->stages[out->numStages++];
            pre.texSlot = extra;
            pre.cIn[3] = GX_CC_TEXC;
            pre.aIn[3] = GX_CA_TEXA;
            pre.cDest = pre.aDest = scratch;
            for (int i = 0; i < 4; i++) {
                if (UsesTex(*cops[i]) && cops[i]->tex == extra) {
                    *cops[i] = RegOperand(scratch, cops[i]->kind == K_TEXA);
                }
                if (UsesTex(*aops[i]) && aops[i]->tex == extra) {
                    *aops[i] = RegOperand(scratch, false);
                }
            }
        } else {
            sStats.degraded++;
            for (int i = 0; i < 4; i++) {
                if (UsesTex(*cops[i]) && cops[i]->tex == extra) {
                    *cops[i] = Operand();
                }
                if (UsesTex(*aops[i]) && aops[i]->tex == extra) {
                    *aops[i] = Operand();
                }
            }
        }
    }

    if (out->numStages >= 16) {
        sStats.degraded++;
        return;
    }
    Stage& st = out->stages[out->numStages++];
    st.texSlot = numSlots > 0 ? slots[0] : kNone;
    bool conflict = false;
    bool ras = false;
    for (int i = 0; i < 4; i++) {
        st.cIn[i] = ColorIn(*cops[i], &st.kc, &conflict);
        st.aIn[i] = AlphaIn(*aops[i], &st.ka, &conflict);
        ras = ras || cops[i]->kind == K_RAS || aops[i]->kind == K_RAS;
    }
    if (conflict) {
        sStats.degraded++;
    }
    st.chan = ras ? 0 : kNone;
    st.cOp = color.sub ? GX_TEV_SUB : GX_TEV_ADD;
    st.aOp = alpha.sub ? GX_TEV_SUB : GX_TEV_ADD;
    st.cClamp = color.clamp ? GX_TRUE : GX_FALSE;
    st.aClamp = alpha.clamp ? GX_TRUE : GX_FALSE;
    st.cDest = st.aDest = dest;
}

Compiled* Compile(const Shader& sh, uint16_t mask) {
    Compiled* out = new Compiled();
    out->mask = mask;
    Builder b;
    b.sh = &sh;
    b.out = out;
    for (int j = 0; j < 7; j++) {
        b.varyRgb[j] = (mask >> j) & 1;
        b.varyA[j] = sh.alpha && ((mask >> (8 + j)) & 1);
    }
    int cycles = sh.twoCycle ? 2 : 1;

    /* texturas: cada una tiene su juego de coordenadas */
    for (int s = 0; s < 2; s++) {
        if (sh.usedTextures[s]) {
            out->coordOfTex[s] = out->numTex;
            out->texOfCoord[out->numTex] = static_cast<uint8_t>(s);
            out->numTex++;
        }
    }
    out->fog = sh.fog;

    /* de donde salen el color y el alfa del vertice */
    for (int j = 0; j < 7; j++) {
        if (!(sh.usedInputs & (1 << j))) {
            continue;
        }
        if (b.varyRgb[j] && out->rasRgbSlot < 0) {
            out->rasRgbSlot = static_cast<int8_t>(j);
        }
        if (b.varyA[j] && out->rasAlphaSlot < 0) {
            out->rasAlphaSlot = static_cast<int8_t>(j);
        }
    }

    /* hace falta un registro de trabajo si alguna formula usa dos etapas o hay dos texturas */
    bool needScratch = sh.usedTextures[0] && sh.usedTextures[1];
    for (int k = 0; k < cycles; k++) {
        for (int ch = 0; ch < 2; ch++) {
            if (!sh.doSingle[k][ch] && !sh.doMultiply[k][ch] && !sh.doMix[k][ch] && sh.c[k][ch][1] != ITEM_0) {
                needScratch = true;
            }
        }
    }
    int regsForConst = needScratch ? 2 : 3;
    int regsUsed = 0;
    int konstUsed = 0;
    for (int j = 0; j < 7; j++) {
        if (!(sh.usedInputs & (1 << j))) {
            continue;
        }
        bool needs = !b.varyRgb[j] || (sh.alpha && !b.varyA[j]);
        if (!needs) {
            continue;
        }
        if (regsUsed < regsForConst) {
            out->slot[j].kind = 1;
            out->slot[j].idx = static_cast<uint8_t>(regsUsed++);
        } else if (konstUsed < 4) {
            out->slot[j].kind = 2;
            out->slot[j].idx = static_cast<uint8_t>(konstUsed++);
        } else {
            sStats.degraded++;
        }
    }
    for (int r = regsUsed; r < 3; r++) {
        b.freeRegs.push_back(static_cast<uint8_t>(GX_TEVREG0 + r));
    }
    b.tempReg = b.freeRegs.empty() ? static_cast<uint8_t>(GX_TEVPREV) : b.freeRegs.front();

    for (int k = 0; k < cycles; k++) {
        Formula fc = MakeFormula(b, k, false);
        Formula fa;
        if (sh.alpha) {
            fa = MakeFormula(b, k, true);
            if (sh.invisible && k == cycles - 1) {
                fa = Formula();
            }
        } else {
            fa.kind = F_SINGLE;
            fa.d.kind = K_ONE;
        }
        MicroOp cm[2], am[2];
        int nc = ToMicroOps(fc, cm);
        int na = ToMicroOps(fa, am);
        int n = std::max(nc, na);
        for (int s = 0; s < n; s++) {
            MicroOp nop;
            MicroOp c = nc == n ? cm[s] : (s == 0 ? nop : cm[0]);
            MicroOp a = na == n ? am[s] : (s == 0 ? nop : am[0]);
            uint8_t dest = (s == n - 1) ? static_cast<uint8_t>(GX_TEVPREV) : b.tempReg;
            EmitStage(b, c, a, dest, s == 0 && n == 2);
        }
    }

    if (sh.fog && out->numStages < 16) {
        /* mezcla con el color de niebla (color 1 del vertice) segun su alfa */
        Stage& st = out->stages[out->numStages++];
        st.chan = 1;
        st.cIn[0] = GX_CC_CPREV;
        st.cIn[1] = GX_CC_RASC;
        st.cIn[2] = GX_CC_RASA;
        st.cIn[3] = GX_CC_ZERO;
        st.aIn[3] = GX_CA_APREV;
    }

    if (sh.textureEdge) {
        out->alphaFunc = GX_GREATER;
        out->alphaRef = 48; /* alfa > 0.19 */
    } else if (sh.alphaThreshold) {
        out->alphaFunc = GX_GEQUAL;
        out->alphaRef = 8; /* alfa >= 8/256 */
    }
    sStats.programs++;
    return out;
}

Compiled* FindProgram(Shader& sh, uint16_t mask) {
    Cache* cache = static_cast<Cache*>(sh.cache);
    if (cache == nullptr) {
        cache = new Cache();
        sh.cache = cache;
    }
    for (Compiled* p : cache->list) {
        if (p->mask == mask) {
            return p;
        }
    }
    Compiled* p = Compile(sh, mask);
    cache->list.push_back(p);
    return p;
}

/* ------------------------------------------------------------------------- */
/*  Estado de GX que sigue el pedido de Fast3D                                */
/* ------------------------------------------------------------------------- */

Compiled* sCurrent = nullptr;
uint32_t sConst[7];
uint32_t sConstValid = 0;

inline u8 ToByte(float f) {
    int v = static_cast<int>(f * 255.0f + 0.5f);
    return static_cast<u8>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

void ApplyFixedState() {
    if (sDirty & DIRTY_VIEWPORT) {
        GX_SetViewport(static_cast<f32>(sVpX), static_cast<f32>(kHeight - sVpY - sVpH), static_cast<f32>(sVpW),
                       static_cast<f32>(sVpH), 0.0f, 1.0f);
    }
    if (sDirty & DIRTY_SCISSOR) {
        int top = kHeight - sScY - sScH;
        int x0 = std::max(0, sScX);
        int y0 = std::max(0, top);
        int x1 = std::min<int>(kWidth, sScX + sScW);
        int y1 = std::min<int>(kHeight, top + sScH);
        sScissorEmpty = x1 <= x0 || y1 <= y0;
        if (!sScissorEmpty) {
            GX_SetScissor(x0, y0, x1 - x0, y1 - y0);
        }
    }
    if (sDirty & DIRTY_ZMODE) {
        if (sDepthTest || sDepthMask) {
            GX_SetZMode(GX_TRUE, sDepthTest ? (sDecal ? GX_LEQUAL : GX_LESS) : GX_ALWAYS,
                        sDepthMask ? GX_TRUE : GX_FALSE);
        } else {
            GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
        }
    }
    if (sDirty & DIRTY_BLEND) {
        if (sBlend) {
            GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        } else {
            GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
        }
    }
    sDirty = 0;
}

void BindProgram(Compiled* p) {
    GX_SetNumChans(p->fog ? 2 : 1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);

    GX_SetNumTexGens(p->numTex);
    static const u8 sources[2] = { GX_TG_NRM, GX_TG_BINRM };
    for (int i = 0; i < p->numTex; i++) {
        GX_SetTexCoordGen(GX_TEXCOORD0 + i, GX_TG_MTX3x4, sources[i], GX_IDENTITY);
    }

    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    if (p->numTex == 1) {
        GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
    } else if (p->numTex == 2) {
        GX_SetVtxDesc(GX_VA_NBT, GX_DIRECT);
    }
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    if (p->fog) {
        GX_SetVtxDesc(GX_VA_CLR1, GX_DIRECT);
    }

    GX_SetNumTevStages(p->numStages);
    for (int i = 0; i < p->numStages; i++) {
        const Stage& st = p->stages[i];
        u8 coord = GX_TEXCOORDNULL;
        u8 map = GX_TEXMAP_NULL;
        if (st.texSlot != kNone) {
            coord = static_cast<u8>(GX_TEXCOORD0 + p->coordOfTex[st.texSlot]);
            map = static_cast<u8>(GX_TEXMAP0 + st.texSlot);
        }
        u8 chan = st.chan == 0 ? GX_COLOR0A0 : (st.chan == 1 ? GX_COLOR1A1 : GX_COLORNULL);
        GX_SetTevOrder(i, coord, map, chan);
        GX_SetTevColorIn(i, st.cIn[0], st.cIn[1], st.cIn[2], st.cIn[3]);
        GX_SetTevColorOp(i, st.cOp, GX_TB_ZERO, GX_CS_SCALE_1, st.cClamp, st.cDest);
        GX_SetTevAlphaIn(i, st.aIn[0], st.aIn[1], st.aIn[2], st.aIn[3]);
        GX_SetTevAlphaOp(i, st.aOp, GX_TB_ZERO, GX_CS_SCALE_1, st.aClamp, st.aDest);
        GX_SetTevKColorSel(i, st.kc == kNone ? GX_TEV_KCSEL_1 : st.kc);
        GX_SetTevKAlphaSel(i, st.ka == kNone ? GX_TEV_KASEL_1 : st.ka);
    }

    if (p->alphaFunc != GX_ALWAYS) {
        GX_SetAlphaCompare(p->alphaFunc, p->alphaRef, GX_AOP_AND, GX_ALWAYS, 0);
        GX_SetZCompLoc(GX_FALSE); /* la prueba de profundidad va despues de descartar por alfa */
    } else {
        GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
        GX_SetZCompLoc(GX_TRUE);
    }
    sCurrent = p;
    sConstValid = 0;
}

void BindTexture(int slot, float* scaleS, float* scaleT) {
    const Texture* t = &sDummy;
    uint32_t id = sCurrentTexture[slot];
    if (id != 0 && id < sTextures.size() && sTextures[id].data != nullptr) {
        t = &sTextures[id];
    }
    bool pow2 = t->origWidth == t->width && t->origHeight == t->height && IsPow2(t->width) && IsPow2(t->height);
    bool powS = t->origWidth == t->width && IsPow2(t->width);
    bool powT = t->origHeight == t->height && IsPow2(t->height);
    (void)pow2;
    GXTexObj obj;
    GX_InitTexObj(&obj, t->data, t->width, t->height, t->format, WrapFor(t->cms, powS), WrapFor(t->cmt, powT),
                  GX_FALSE);
    u8 filter = t->linear ? GX_LINEAR : GX_NEAR;
    GX_InitTexObjLOD(&obj, filter, filter, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GX_LoadTexObj(&obj, GX_TEXMAP0 + slot);
    *scaleS = static_cast<float>(t->origWidth) / static_cast<float>(t->width);
    *scaleT = static_cast<float>(t->origHeight) / static_cast<float>(t->height);
}

/* Programa fijo y sencillo para los rellenos */
void DrawFlatRect(float x0, float y0, float x1, float y1, float z, bool color, bool depth, u8 r, u8 g, u8 b) {
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(0);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetNumTevStages(1);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetZCompLoc(GX_TRUE);
    GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    GX_SetZMode(depth ? GX_TRUE : GX_FALSE, GX_ALWAYS, depth ? GX_TRUE : GX_FALSE);
    GX_SetColorUpdate(color ? GX_TRUE : GX_FALSE);

    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    const float xs[4] = { x0, x1, x1, x0 };
    const float ys[4] = { y0, y0, y1, y1 };
    for (int i = 0; i < 4; i++) {
        GX_Position3f32(xs[i], ys[i], z);
        GX_Color4u8(r, g, b, 255);
    }
    GX_End();

    GX_SetColorUpdate(GX_TRUE);
    sCurrent = nullptr;
    sDirty = DIRTY_ALL;
    sEfbClean = false;
    sNeedDrawDone = true;
}

void DrawFlatQuad(float z, bool color, bool depth) {
    DrawFlatRect(-1.0f, -1.0f, 1.0f, 1.0f, z, color, depth, 0, 0, 0);
}

void DrawDoneCallback() {
    sDrawDoneFlag = true;
}

/* Espera a que la GPU termine lo enviado. false si no responde en "ms" milisegundos */
bool WaitGpu(int ms) {
    sDrawDoneFlag = false;
    GX_SetDrawDone();
    GX_Flush();
    u64 start = gettime();
    while (!sDrawDoneFlag) {
        if (ticks_to_millisecs(diff_ticks(start, gettime())) > static_cast<u64>(ms)) {
            return false;
        }
    }
    return true;
}

void GpuStuck(const char* where) {
    char text[200];
    GXFifoObj fifo;
    void* rd = nullptr;
    void* wt = nullptr;
    GX_GetGPFifo(&fifo);
    GX_GetFifoPtrs(&fifo, &rd, &wt);
    snprintf(text, sizeof(text), "La GPU no responde (%s). FIFO: lee %p, escribe %p, ocupado %u bytes", where, rd, wt,
             static_cast<unsigned>(GX_GetFifoCount(&fifo)));
    WiiSystem_Fail(text);
}

/* Cuatro cuadros de colores en las esquinas: prueba de que el video de GX sale */
void DrawTestBars() {
    GX_SetViewport(0, 0, kWidth, kHeight, 0, 1);
    GX_SetScissor(0, 0, kWidth, kHeight);
    const float s = 0.25f;
    DrawFlatRect(-1.0f, 1.0f - s, -1.0f + s, 1.0f, 0.0f, true, false, 255, 0, 0);
    DrawFlatRect(1.0f - s, 1.0f - s, 1.0f, 1.0f, 0.0f, true, false, 0, 255, 0);
    DrawFlatRect(-1.0f, -1.0f, -1.0f + s, -1.0f + s, 0.0f, true, false, 0, 0, 255);
    DrawFlatRect(1.0f - s, -1.0f, 1.0f, -1.0f + s, 0.0f, true, false, 255, 255, 255);
}

bool Finite(float v) {
    return isfinite(v) && fabsf(v) < 1.0e6f;
}

} // namespace

/* ------------------------------------------------------------------------- */
/*  Interfaz                                                                  */
/* ------------------------------------------------------------------------- */

const Stats& GetStats() {
    return sStats;
}

bool Init() {
    if (sReady) {
        return true;
    }
    VIDEO_Init();
    GXRModeObj* mode = VIDEO_GetPreferredMode(nullptr);
    if (mode == nullptr) {
        return false;
    }
    sMode = *mode;
    sMode.efbHeight = kHeight; /* el juego dibuja siempre 640x480 */

    for (int i = 0; i < 2; i++) {
        sXfb[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
        if (sXfb[i] == nullptr) {
            return false;
        }
        VIDEO_ClearFrameBuffer(mode, sXfb[i], COLOR_BLACK);
    }
    sFifo = memalign(32, kFifoSize);
    if (sFifo == nullptr) {
        return false;
    }
    memset(sFifo, 0, kFifoSize);
    DCFlushRange(sFifo, kFifoSize);
    GX_Init(sFifo, kFifoSize);

    GXColor black = { 0, 0, 0, 255 };
    GX_SetCopyClear(black, GX_MAX_Z24);
    GX_SetViewport(0, 0, kWidth, kHeight, 0, 1);
    f32 yscale = GX_GetYScaleFactor(kHeight, mode->xfbHeight);
    u32 xfbHeight = GX_SetDispCopyYScale(yscale);
    GX_SetScissor(0, 0, kWidth, kHeight);
    GX_SetDispCopySrc(0, 0, kWidth, kHeight);
    GX_SetDispCopyDst(mode->fbWidth, xfbHeight);
    GX_SetCopyFilter(GX_FALSE, sMode.sample_pattern, GX_TRUE, sMode.vfilter);
    GX_SetFieldMode(mode->field_rendering, (mode->viHeight == 2 * mode->xfbHeight) ? GX_ENABLE : GX_DISABLE);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetClipMode(GX_CLIP_ENABLE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);

    /* Los vertices ya llegan divididos entre w: proyeccion ortografica que no cambia nada.
     * GX deja z entre -1 y 0 (z' = z - 1): la profundidad que entrega Fast3D va de 0 a 1 */
    Mtx44 projection;
    memset(projection, 0, sizeof(projection));
    projection[0][0] = 1.0f;
    projection[1][1] = 1.0f;
    projection[2][2] = 1.0f;
    projection[2][3] = -1.0f;
    projection[3][3] = 1.0f;
    GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
    Mtx identity;
    guMtxIdentity(identity);
    GX_LoadPosMtxImm(identity, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);

    /* Formatos de vertice: 0 = posicion + una textura, 1 = dos texturas (normal, binormal, tangente) */
    for (int fmt = 0; fmt < 2; fmt++) {
        GX_SetVtxAttrFmt(GX_VTXFMT0 + fmt, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        if (fmt == 0) {
            GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
        } else {
            GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_NBT, GX_NRM_NBT, GX_F32, 0);
        }
        GX_SetVtxAttrFmt(GX_VTXFMT0 + fmt, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GX_SetVtxAttrFmt(GX_VTXFMT0 + fmt, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0);
    }

    /* Textura de reserva (blanca) para cuando Fast3D pide una que no se ha subido */
    sDummy.bytes = 32;
    sDummy.data = memalign(32, 32);
    if (sDummy.data != nullptr) {
        memset(sDummy.data, 0xFF, 32);
        DCFlushRange(sDummy.data, 32);
    }
    sDummy.width = sDummy.height = sDummy.origWidth = sDummy.origHeight = 4;

    GX_SetDrawDoneCallback(DrawDoneCallback);
    sDebug = access("gx-debug.txt", F_OK) == 0;

    /* Se sigue viendo el registro de texto hasta que GX termine el primer cuadro */
    sCurrentXfb = 0;
    sReady = true;
    {
        char text[160];
        snprintf(text, sizeof(text), "GX: modo %lux%lu (efb %lu), xfb %p y %p, fifo %p%s",
                 static_cast<unsigned long>(mode->fbWidth), static_cast<unsigned long>(mode->xfbHeight),
                 static_cast<unsigned long>(mode->efbHeight), sXfb[0], sXfb[1], sFifo, sDebug ? ", gx-debug.txt" : "");
        WiiSystem_Report(text);
    }
    sTexDirty = true;
    return true;
}

void Shutdown() {
    if (!sReady) {
        return;
    }
    WaitGpu(1000);
    sReady = false;
}

void StartFrame() {
    sFrameOn = sReady;
    sDirty = DIRTY_ALL;
    sCurrent = nullptr;
    sOffscreen = false;
}

void EndFrame() {
    if (!sReady) {
        return;
    }
    /* El borrado al copiar obedece estas banderas */
    if (sStats.frames < 180) {
        DrawTestBars();
    }
    GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);
    GX_CopyDisp(sXfb[sCurrentXfb], GX_TRUE);
    GX_Flush();
    sEfbClean = true;
    sDirty = DIRTY_ALL;
    sCurrent = nullptr;
    sFrameOn = false;
    sStats.frames++;
}

void FinishFrame() {
    if (!sReady) {
        return;
    }
    if (!WaitGpu(3000)) {
        GpuStuck("fin del cuadro");
    }
    sNeedDrawDone = false;
    if (!sDisplayOn) {
        WiiSystem_Report("GX: primer cuadro terminado, se muestra la pantalla de GX");
        sDisplayOn = true;
    }
    VIDEO_SetNextFramebuffer(sXfb[sCurrentXfb]);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    sCurrentXfb ^= 1;

    /* Ya nada usa las texturas viejas */
    for (void* data : sPendingFree) {
        free(data);
    }
    sPendingFree.clear();
}

void Prepare(Shader* sh) {
    int floats = 4;
    for (int t = 0; t < 2; t++) {
        sh->uvOffset[t] = -1;
        if (sh->usedTextures[t]) {
            sh->uvOffset[t] = floats;
            floats += 2 + (sh->clamp[t][0] ? 1 : 0) + (sh->clamp[t][1] ? 1 : 0);
        }
    }
    sh->fogOffset = -1;
    if (sh->fog) {
        sh->fogOffset = floats;
        floats += 4;
    }
    if (sh->grayscale) {
        floats += 4;
    }
    sh->inputOffset = floats;
    floats += sh->numInputs * (sh->alpha ? 4 : 3);
    sh->numFloats = floats;
    sh->cache = nullptr;

    int cycles = sh->twoCycle ? 2 : 1;
    sh->usedInputs = 0;
    for (int k = 0; k < cycles; k++) {
        for (int ch = 0; ch < 2; ch++) {
            for (int i = 0; i < 4; i++) {
                int item = sh->c[k][ch][i];
                if (item >= ITEM_INPUT_1 && item <= ITEM_INPUT_1 + 6) {
                    sh->usedInputs |= static_cast<uint8_t>(1 << (item - ITEM_INPUT_1));
                }
            }
        }
    }
}

void Draw(Shader* sh, const float* buf, size_t floatCount, size_t tris) {
    if (!sFrameOn || sOffscreen || tris == 0) {
        return;
    }
    ApplyFixedState();
    if (sScissorEmpty) {
        return;
    }
    if (sTexDirty) {
        GX_InvalidateTexAll();
        sTexDirty = false;
    }

    const int stride = sh->numFloats;
    const int inStride = sh->alpha ? 4 : 3;

    /* Que entradas cambian de un vertice a otro dentro del lote (el color del vertice) */
    uint16_t mask = 0;
    for (size_t t = 0; t < tris; t++) {
        const float* v0 = buf + t * 3 * stride + sh->inputOffset;
        const float* v1 = v0 + stride;
        const float* v2 = v1 + stride;
        for (int j = 0; j < sh->numInputs; j++) {
            if (!(sh->usedInputs & (1 << j))) {
                continue;
            }
            const float* a = v0 + j * inStride;
            const float* b = v1 + j * inStride;
            const float* c = v2 + j * inStride;
            if (a[0] != b[0] || a[1] != b[1] || a[2] != b[2] || a[0] != c[0] || a[1] != c[1] || a[2] != c[2]) {
                mask |= static_cast<uint16_t>(1 << j);
            }
            if (sh->alpha && (a[3] != b[3] || a[3] != c[3])) {
                mask |= static_cast<uint16_t>(1 << (8 + j));
            }
        }
    }

    Compiled* prog = FindProgram(*sh, mask);
    if (prog != sCurrent) {
        BindProgram(prog);
    }

    if (sDebug && sDebugDraws < 25) {
        char text[200];
        snprintf(text, sizeof(text),
                 "GX dibujo %d: %u triangulos, etapas %d, texturas %d, niebla %d, vertice %d floats, mascara %x",
                 sDebugDraws, static_cast<unsigned>(tris), prog->numStages, prog->numTex, prog->fog ? 1 : 0, stride,
                 mask);
        WiiSystem_Report(text);
        for (int i = 0; i < prog->numStages; i++) {
            const Stage& st = prog->stages[i];
            snprintf(text, sizeof(text), "  etapa %d: tex %d, color %d, C(%d,%d,%d,%d) A(%d,%d,%d,%d) -> %d", i,
                     st.texSlot == kNone ? -1 : st.texSlot, st.chan == kNone ? -1 : st.chan, st.cIn[0], st.cIn[1],
                     st.cIn[2], st.cIn[3], st.aIn[0], st.aIn[1], st.aIn[2], st.aIn[3], st.cDest);
            WiiSystem_Report(text);
        }
    }

    float scale[2][2] = { { 1, 1 }, { 1, 1 } };
    for (int s = 0; s < 2; s++) {
        if (sh->usedTextures[s]) {
            BindTexture(s, &scale[s][0], &scale[s][1]);
        }
    }

    const u8 fmt = prog->numTex == 2 ? GX_VTXFMT1 : GX_VTXFMT0;
    const float zBias = sDecal ? kDecalBias : 0.0f;
    const int slotRgb = prog->rasRgbSlot;
    const int slotA = prog->rasAlphaSlot;

    for (size_t t = 0; t < tris; t++) {
        const float* tri = buf + t * 3 * stride;

        /* Valores fijos de la entrada: constantes TEV */
        for (int j = 0; j < sh->numInputs; j++) {
            const SlotLoc& loc = prog->slot[j];
            if (loc.kind == 0) {
                continue;
            }
            const float* in = tri + sh->inputOffset + j * inStride;
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (!(mask & (1 << j))) {
                r = ToByte(in[0]);
                g = ToByte(in[1]);
                b = ToByte(in[2]);
            }
            if (sh->alpha && !(mask & (1 << (8 + j)))) {
                a = ToByte(in[3]);
            } else if (sh->alpha) {
                a = 0;
            }
            uint32_t packed = (static_cast<uint32_t>(r) << 24) | (g << 16) | (b << 8) | a;
            if (!(sConstValid & (1u << j)) || sConst[j] != packed) {
                sConst[j] = packed;
                sConstValid |= 1u << j;
                GXColor color = { r, g, b, a };
                if (loc.kind == 1) {
                    GX_SetTevColor(GX_TEVREG0 + loc.idx, color);
                } else {
                    GX_SetTevKColor(GX_KCOLOR0 + loc.idx, color);
                }
            }
        }

        float w[3];
        bool skip = false;
        for (int i = 0; i < 3; i++) {
            w[i] = tri[i * stride + 3];
            if (!(w[i] > 1e-3f) || !Finite(w[i])) {
                skip = true;
            }
            const float* v = tri + i * stride;
            if (!Finite(v[0]) || !Finite(v[1]) || !Finite(v[2])) {
                skip = true;
            } else if (fabsf(v[0]) > 1.0e4f * w[i] || fabsf(v[1]) > 1.0e4f * w[i]) {
                skip = true; /* fuera de pantalla por miles de veces: GX se atora con esas cifras */
            }
            for (int c = 0; c < prog->numTex; c++) {
                const float* uv = v + sh->uvOffset[prog->texOfCoord[c]];
                if (!Finite(uv[0]) || !Finite(uv[1])) {
                    skip = true;
                }
            }
        }
        if (skip) {
            continue;
        }

        GX_Begin(GX_TRIANGLES, fmt, 3);
        for (int i = 0; i < 3; i++) {
            const float* v = tri + i * stride;
            float iw = 1.0f / w[i];
            float z = v[2] * iw - zBias;
            z = z < 0.0f ? 0.0f : (z > 1.0f ? 1.0f : z);
            GX_Position3f32(v[0] * iw, v[1] * iw, z);

            for (int c = 0; c < prog->numTex; c++) {
                int ts = prog->texOfCoord[c];
                const float* uv = v + sh->uvOffset[ts];
                GX_Normal3f32(uv[0] * scale[ts][0] * iw, uv[1] * scale[ts][1] * iw, iw);
            }
            if (prog->numTex == 2) {
                GX_Normal3f32(0.0f, 0.0f, 0.0f); /* tangente sin uso */
            }

            const float* in = v + sh->inputOffset;
            u8 r = 255, g = 255, b = 255, a = 255;
            if (slotRgb >= 0) {
                const float* p = in + slotRgb * inStride;
                r = ToByte(p[0]);
                g = ToByte(p[1]);
                b = ToByte(p[2]);
            }
            if (slotA >= 0) {
                a = ToByte(in[slotA * inStride + 3]);
            }
            GX_Color4u8(r, g, b, a);
            if (prog->fog) {
                const float* f = v + sh->fogOffset;
                GX_Color4u8(ToByte(f[0]), ToByte(f[1]), ToByte(f[2]), ToByte(f[3]));
            }
        }
        GX_End();
    }

    sEfbClean = false;
    sNeedDrawDone = true;
    sStats.triangles += tris;
    sStats.drawCalls++;

    if (sDebug && sDebugDraws < 25) {
        if (!WaitGpu(2000)) {
            char where[40];
            snprintf(where, sizeof(where), "dibujo %d", sDebugDraws);
            GpuStuck(where);
        }
        sDebugDraws++;
    }
}

uint32_t NewTexture() {
    sTextures.emplace_back();
    return static_cast<uint32_t>(sTextures.size() - 1);
}

void DeleteTexture(uint32_t id) {
    if (id == 0 || id >= sTextures.size()) {
        return;
    }
    Texture& t = sTextures[id];
    sStats.textureBytes -= t.bytes;
    FreeLater(t.data);
    t = Texture();
    sStats.textures = sStats.textures > 0 ? sStats.textures - 1 : 0;
}

void SelectTexture(int tile, uint32_t id) {
    if (tile < 0 || tile > 1) {
        return;
    }
    sActiveTile = tile;
    sCurrentTexture[tile] = id;
}

void SetSampler(int tile, bool linear, uint32_t cms, uint32_t cmt) {
    if (tile < 0 || tile > 1) {
        return;
    }
    uint32_t id = sCurrentTexture[tile];
    if (id == 0 || id >= sTextures.size()) {
        return;
    }
    Texture& t = sTextures[id];
    t.linear = linear && sFilterMode != 2;
    t.cms = cms;
    t.cmt = cmt;
}

void SetFilterMode(int mode) {
    sFilterMode = mode;
}

void UploadTexture(const uint8_t* rgba, uint32_t width, uint32_t height) {
    uint32_t id = sCurrentTexture[sActiveTile];
    if (id == 0 || id >= sTextures.size() || width == 0 || height == 0) {
        return;
    }
    Texture& t = sTextures[id];

    /* que formato le sienta: se mira el contenido */
    bool opaque = true;
    bool gray = true;
    size_t pixels = static_cast<size_t>(width) * height;
    for (size_t i = 0; i < pixels; i++) {
        const uint8_t* p = rgba + i * 4;
        if (p[3] < 255) {
            opaque = false;
        }
        if (p[0] != p[1] || p[0] != p[2]) {
            gray = false;
        }
    }
    uint8_t format;
    if (opaque) {
        format = GX_TF_RGB565;
    } else if (gray) {
        format = GX_TF_IA8;
    } else {
        bool binary = true;
        for (size_t i = 0; i < pixels && binary; i++) {
            uint8_t a = rgba[i * 4 + 3];
            binary = a == 0 || a == 255;
        }
        format = binary ? GX_TF_RGB5A3 : GX_TF_RGBA8;
    }

    std::vector<uint8_t> scaled;
    uint32_t w = width;
    uint32_t h = height;
    while (w > kMaxTextureSide || h > kMaxTextureSide || BytesFor(format, w, h) > kMaxTextureBytes) {
        if (scaled.empty()) {
            scaled.assign(rgba, rgba + pixels * 4);
        }
        HalveImage(scaled, w, h);
        if (w == 1 && h == 1) {
            break;
        }
    }
    const uint8_t* source = scaled.empty() ? rgba : scaled.data();

    uint32_t wp = (w + 3) & ~3u;
    uint32_t hp = (h + 3) & ~3u;
    uint32_t bytes = BytesFor(format, w, h);
    void* data = memalign(32, bytes);
    if (data == nullptr) {
        /* sin memoria: la textura queda sin imagen (se dibuja la blanca de reserva) */
        sStats.degraded++;
        return;
    }
    ConvertTiles(source, w, h, wp, hp, format, static_cast<uint8_t*>(data));
    DCFlushRange(data, bytes);

    sStats.textureBytes -= t.bytes;
    if (t.data == nullptr) {
        sStats.textures++;
    }
    FreeLater(t.data);
    t.data = data;
    t.bytes = bytes;
    t.width = static_cast<uint16_t>(wp);
    t.height = static_cast<uint16_t>(hp);
    t.origWidth = static_cast<uint16_t>(w);
    t.origHeight = static_cast<uint16_t>(h);
    t.format = format;
    sStats.textureBytes += bytes;
    sTexDirty = true;
}

void SetDepth(bool test, bool mask, bool decal) {
    if (test != sDepthTest || mask != sDepthMask || decal != sDecal) {
        sDepthTest = test;
        sDepthMask = mask;
        sDecal = decal;
        sDirty |= DIRTY_ZMODE;
    }
}

void SetViewport(int x, int y, int width, int height) {
    sVpX = x;
    sVpY = y;
    sVpW = width < 1 ? 1 : width;
    sVpH = height < 1 ? 1 : height;
    sDirty |= DIRTY_VIEWPORT;
}

void SetScissor(int x, int y, int width, int height) {
    sScX = x;
    sScY = y;
    sScW = width;
    sScH = height;
    sDirty |= DIRTY_SCISSOR;
}

void SetBlend(bool enabled) {
    if (enabled != sBlend) {
        sBlend = enabled;
        sDirty |= DIRTY_BLEND;
    }
}

void SetOffscreen(bool offscreen) {
    sOffscreen = offscreen;
}

void Clear(bool color, bool depth) {
    if (!sFrameOn || sOffscreen || (!color && !depth)) {
        return;
    }
    if (sEfbClean) {
        return; /* la copia a pantalla ya lo dejo limpio */
    }
    int vp[4] = { sVpX, sVpY, sVpW, sVpH };
    int sc[4] = { sScX, sScY, sScW, sScH };
    GX_SetViewport(0, 0, kWidth, kHeight, 0, 1);
    GX_SetScissor(0, 0, kWidth, kHeight);
    DrawFlatQuad(1.0f, color, depth);
    sVpX = vp[0];
    sVpY = vp[1];
    sVpW = vp[2];
    sVpH = vp[3];
    sScX = sc[0];
    sScY = sc[1];
    sScW = sc[2];
    sScH = sc[3];
    sDirty = DIRTY_ALL;
}

void ClearDepthRegion(int x, int y, int width, int height) {
    if (!sFrameOn || sOffscreen) {
        return;
    }
    int top = kHeight - y - height;
    int x0 = std::max(0, x);
    int y0 = std::max(0, top);
    int x1 = std::min<int>(kWidth, x + width);
    int y1 = std::min<int>(kHeight, top + height);
    if (x1 <= x0 || y1 <= y0) {
        return;
    }
    GX_SetViewport(0, 0, kWidth, kHeight, 0, 1);
    GX_SetScissor(x0, y0, x1 - x0, y1 - y0);
    DrawFlatQuad(1.0f, false, true);
    sDirty = DIRTY_ALL;
}

uint16_t PeekDepth(int x, int y) {
    if (!sReady) {
        return 0xFFFC;
    }
    if (sNeedDrawDone) {
        if (!WaitGpu(3000)) {
            GpuStuck("lectura de profundidad");
        }
        sNeedDrawDone = false;
    }
    x = x < 0 ? 0 : (x >= kWidth ? kWidth - 1 : x);
    y = kHeight - 1 - y;
    y = y < 0 ? 0 : (y >= kHeight ? kHeight - 1 : y);
    u32 z = 0;
    GX_PeekZ(static_cast<u16>(x), static_cast<u16>(y), &z);
    return static_cast<uint16_t>((z >> 10) << 2); /* como OpenGL: 24 bits a 16 */
}

} // namespace WiiGx
