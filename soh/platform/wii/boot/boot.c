/*
 * boot.dol: cargador de Ship of Harkinian para Wii.
 *
 * El juego no cabe en MEM1 y parte de el vive en MEM2 (ver ../soh-wii.ld), pero el
 * Homebrew Channel solo carga ejecutables de unos 19 MB como maximo y nada en
 * MEM2. Este programa lleva el juego comprimido, lo reparte entre las dos
 * memorias y salta a su punto de entrada.
 */
#include <gccore.h>
#include <ogc/irq.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "boot_format.h"
#include "boot_unpack.h"

/* Copia de los argumentos: el juego la lee (y la mueve) antes de borrar su .bss */
static char sCommandLine[1024];

static uint8_t* MapAddress(uint32_t addr) {
    return (uint8_t*)addr;
}

static void FlushSegment(void* ptr, uint32_t dataSize, uint32_t codeSize) {
    DCFlushRange(ptr, dataSize);
    if (codeSize != 0) {
        ICInvalidateRange(ptr, codeSize);
    }
}

/* Solo se inicia el video si algo falla */
static void Fail(const char* message) {
    GXRModeObj* mode;
    void* framebuffer;
    int frame;

    VIDEO_Init();
    mode = VIDEO_GetPreferredMode(NULL);
    framebuffer = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
    console_init(framebuffer, 20, 20, mode->fbWidth, mode->xfbHeight, mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(framebuffer);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();

    printf("\n\n  boot.dol: %s\n", message);
    for (frame = 0; frame < 600; frame++) {
        VIDEO_WaitVSync();
    }
    exit(1);
}

/* El Homebrew Channel nos paso los argumentos (la ruta del .dol): se los damos al juego */
static void PassArguments(uint32_t entry) {
    /* El arranque de libogc deja en entry+4 la marca "_arg" y despues la estructura */
    u32* header = (u32*)entry;
    struct __argv* target = (struct __argv*)&header[2];
    int length;

    if (header[1] != ARGV_MAGIC || __system_argv->argvMagic != ARGV_MAGIC) {
        return;
    }
    length = __system_argv->length;
    if (length <= 0 || length > (int)sizeof(sCommandLine)) {
        return;
    }

    memcpy(sCommandLine, __system_argv->commandLine, length);
    target->argvMagic = ARGV_MAGIC;
    target->commandLine = sCommandLine;
    target->length = length;

    /* El juego empieza invalidando la cache: todo tiene que estar ya en memoria */
    DCFlushRange(sCommandLine, length);
    DCFlushRange(target, sizeof(*target));
}

int main(void) {
    const uint8_t* payload = (const uint8_t*)BOOT_PAYLOAD_ADDR;
    uint8_t* buffer = (uint8_t*)BOOT_BUFFER_ADDR;
    const char* error;
    uint32_t total;
    uint32_t entry = 0;

    if (BootRead32(payload) != BOOT_MAGIC) {
        Fail("no se encuentran los datos del juego");
    }

    /* Se apartan los datos a MEM2 porque el juego se descomprime encima de ellos */
    total = BootRead32(payload + 12);
    if (total > BOOT_BASE_ADDR - BOOT_PAYLOAD_ADDR || total > BOOT_MEM2_END - BOOT_BUFFER_ADDR) {
        Fail("datos del juego demasiado grandes");
    }
    memcpy(buffer, payload, total);

    error = BootUnpack(buffer, MapAddress, FlushSegment, &entry);
    if (error != NULL) {
        Fail(error);
    }
    PassArguments(entry);

    SYS_ResetSystem(SYS_SHUTDOWN, 0, 0);
    IRQ_Disable();
    ((void (*)(void))entry)();
    return 0;
}
