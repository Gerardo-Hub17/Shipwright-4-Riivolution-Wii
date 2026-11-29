/*
 * Arranque de la Wii, diagnostico en pantalla y salida al Homebrew Channel.
 */
#ifndef WII_SYSTEM_H
#define WII_SYSTEM_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Lo primero de main(): consola en pantalla, mandos y tarjeta SD */
void WiiSystem_Init(void);

/* Anuncia un paso del arranque. Se ve en pantalla y queda en wii-arranque.txt */
void WiiSystem_Step(const char* text);

/* Escribe en la pantalla y en wii-arranque.txt */
void WiiSystem_Report(const char* text);

/* Muestra el motivo, espera a que se pueda leer y sale al Homebrew Channel */
void WiiSystem_Fail(const char* reason) __attribute__((noreturn));

/* true si se pulso HOME (o START en un mando de GameCube) o los botones Power/Reset.
 * No lee los mandos: eso ya lo hace SDL al procesar sus eventos. */
bool WiiSystem_PollExit(void);

#ifdef __cplusplus
}
#endif

#endif
