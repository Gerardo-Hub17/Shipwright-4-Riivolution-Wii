/*
 * libogc no prepara nada por su cuenta: sin esto no hay pantalla, ni mandos, ni
 * acceso a la SD. (SDL trae su propio main() que hace parte, pero el juego usa
 * el suyo.)
 *
 * Mientras no haya backend grafico, la pantalla muestra el registro del juego.
 * Todo error deja el mensaje a la vista antes de volver al Homebrew Channel, y
 * los pasos del arranque se guardan en wii-arranque.txt, junto a boot.dol.
 */
#include "WiiSystem.h"

#include <exception>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h> // despues de stdlib.h, o sus declaraciones chocan
#include <unistd.h>

#include <fat.h>
#include <gccore.h>
#include <wiiuse/wpad.h>

#define STEPS_FILE "wii-arranque.txt"
#define MEGABYTES(bytes) ((double)(bytes) / (1024.0 * 1024.0))

extern "C" __attribute__((noreturn)) void __real_abort(void);

static bool sVideoReady = false;
static void* sConsoleFramebuffer = NULL; /* donde se escribe el registro; el juego dibuja en otras */
static bool sStorageReady = false;
static volatile bool sPowerPressed = false;
static volatile bool sResetPressed = false;
static bool sUserExit = false;

/* Escribe en la pantalla y, si hay SD, tambien en el archivo. Se cierra cada vez para que
 * sobreviva a un cuelgue. */
static void Report(const char* format, ...) __attribute__((format(printf, 1, 2)));

static void Report(const char* format, ...) {
    char text[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    printf("%s\n", text);
    fflush(stdout);

    if (sStorageReady) {
        FILE* file = fopen(STEPS_FILE, "a");
        if (file != NULL) {
            fprintf(file, "%s\n", text);
            fclose(file);
        }
    }
}

static void StartVideo(void) {
    GXRModeObj* mode;
    void* framebuffer;

    VIDEO_Init();
    mode = VIDEO_GetPreferredMode(NULL);
    framebuffer = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
    sConsoleFramebuffer = framebuffer;
    console_init(framebuffer, 20, 20, mode->fbWidth, mode->xfbHeight, mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(framebuffer);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (mode->viTVMode & VI_NON_INTERLACE) {
        VIDEO_WaitVSync();
    }
    sVideoReady = true;
}

static void OnPowerButton(void) {
    sPowerPressed = true;
}

static void OnResetButton(u32 irq, void* context) {
    sResetPressed = true;
}

static void OnRemotePowerButton(s32 channel) {
    sPowerPressed = true;
}

/* No lee los mandos aqui: si lo hiciera durante el juego, SDL perderia pulsaciones */
extern "C" bool WiiSystem_PollExit(void) {
    if ((WPAD_ButtonsHeld(0) & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) ||
        (PAD_ButtonsHeld(0) & PAD_BUTTON_START) || sPowerPressed || sResetPressed) {
        sUserExit = true;
    }
    return sUserExit;
}

/* Deja el mensaje en pantalla hasta que se pulse HOME/START, o 60 segundos */
static void WaitBeforeLeaving(void) {
    int frame;

    if (!sVideoReady) {
        return;
    }
    // El juego dibuja en sus propias pantallas: se vuelve a la del registro para poder leerlo
    VIDEO_SetNextFramebuffer(sConsoleFramebuffer);
    VIDEO_Flush();
    Report("\nPulsa HOME o START para salir (o espera 60 segundos).");
    for (frame = 0; frame < 60 * 60; frame++) {
        VIDEO_WaitVSync();
        WPAD_ScanPads();
        PAD_ScanPads();
        if (frame > 60 && WiiSystem_PollExit()) {
            break;
        }
    }
}

/* El juego termino con exit(): por un error, o porque se pidio salir */
static void OnExit(void) {
    if (!sUserExit) {
        Report("El juego termino.");
        WaitBeforeLeaving();
    }
    if (sPowerPressed) {
        SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    }
}

/* -Wl,--wrap=abort: aqui acaban assert() y las excepciones sin capturar */
extern "C" __attribute__((noreturn)) void __wrap_abort(void) {
    static bool aborting = false;

    if (!aborting) {
        aborting = true;
        Report("\nERROR: abort(). El juego no puede continuar.");
        sUserExit = false;
        WaitBeforeLeaving();
    }
    __real_abort();
}

static void OnTerminate(void) {
    std::exception_ptr pending = std::current_exception();

    if (pending) {
        try {
            std::rethrow_exception(pending);
        } catch (const std::exception& error) {
            Report("\nERROR: excepcion sin capturar: %s", error.what());
        } catch (...) { Report("\nERROR: excepcion sin capturar de tipo desconocido"); }
    }
    abort();
}

static void ReportFile(const char* name) {
    FILE* file = fopen(name, "rb");

    if (file == NULL) {
        Report("  %-11s FALTA", name);
        return;
    }
    fseek(file, 0, SEEK_END);
    Report("  %-11s %.1f MB", name, MEGABYTES(ftell(file)));
    fclose(file);
}

/* libfat ya entra en la carpeta de boot.dol si el Homebrew Channel dio su ruta. Si no, se
 * busca en la carpeta habitual. */
static void EnterGameFolder(void) {
    static const char* const folders[] = { "sd:/apps/soh", "usb:/apps/soh" };
    unsigned i;

    if (access("soh.o2r", F_OK) == 0) {
        return;
    }
    for (i = 0; i < sizeof(folders) / sizeof(folders[0]); i++) {
        if (chdir(folders[i]) == 0 && access("soh.o2r", F_OK) == 0) {
            return;
        }
    }
    chdir(folders[0]);
}

extern "C" void WiiSystem_Init(void) {
    char folder[256];

    StartVideo();
    atexit(OnExit);
    std::set_terminate(OnTerminate);

    // Lo que haria el main() de SDL, que el juego no usa
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
    WPAD_SetVRes(WPAD_CHAN_ALL, 640, 480);
    PAD_Init();
    SYS_SetPowerCallback(OnPowerButton);
    SYS_SetResetCallback(OnResetButton);
    WPAD_SetPowerButtonCallback(OnRemotePowerButton);

    printf("\n\nShip of Harkinian para Wii (todavia sin graficos)\n\n");

    if (!fatInitDefault()) {
        Report("ERROR: no se pudo abrir la tarjeta SD ni la memoria USB.");
        exit(1);
    }
    sStorageReady = true;
    EnterGameFolder();
    remove(STEPS_FILE);

    if (getcwd(folder, sizeof(folder)) == NULL) {
        snprintf(folder, sizeof(folder), "?");
    }
    Report("IOS %d. Carpeta: %s", (int)IOS_GetVersion(), folder);
    ReportFile("soh.o2r");
    ReportFile("oot.o2r");
    ReportFile("oot-mq.o2r");
}

extern "C" void WiiSystem_Report(const char* text) {
    Report("%s", text);
}

extern "C" void WiiSystem_Fail(const char* reason) {
    Report("\nERROR: %s", reason);
    // Se espera aqui, antes de que exit() empiece a destruir objetos del juego
    sUserExit = false;
    WaitBeforeLeaving();
    sUserExit = true;
    exit(1);
}

extern "C" void WiiSystem_Step(const char* text) {
    // "heap" es lo que malloc ya tomo de esas zonas y tiene sin usar
    Report("> %s [libre: MEM1 %.1f, MEM2 %.1f, heap %.1f MB]", text, MEGABYTES(SYS_GetArena1Size()),
           MEGABYTES(SYS_GetArena2Size()), MEGABYTES(mallinfo().fordblks));
}
