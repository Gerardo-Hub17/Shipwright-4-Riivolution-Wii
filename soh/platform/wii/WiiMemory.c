#include <stddef.h>

/*
 * El programa ocupa el principio de MEM2 (ver soh-wii.ld). libogc declara esta
 * variable como "weak" y la usa como inicio del heap en MEM2: sin redefinirla,
 * malloc pisaria el codigo y los datos que viven alli.
 */
extern unsigned char __mem2_end[]; /* definido en soh-wii.ld */

/* En .sdata porque libogc puede acceder a ella como dato pequeno */
__attribute__((section(".sdata"))) void* __myArena2Lo = __mem2_end;

/*
 * Pila del hilo principal. La de libogc mide 128 KB, poco para un programa
 * pensado para PC, y desbordarla corrompe memoria sin avisar. Va en MEM1 (ver
 * soh-wii.ld), que es mas rapida.
 */
#define MAIN_STACK_SIZE (512 * 1024)

__attribute__((section(".bss.wii_main_stack"), aligned(32))) static unsigned char sMainStack[MAIN_STACK_SIZE];

__attribute__((section(".sdata"))) void* __ppc_main_sp = &sMainStack[MAIN_STACK_SIZE];

/*
 * Los demas hilos (carga de recursos, audio, guardado) reciben 64 KB si nadie
 * pide otra cosa, y std::thread no deja pedirlo: -Wl,--wrap lo cambia aqui.
 */
#define THREAD_STACK_SIZE (128 * 1024)

struct __pthread_t;

int __real___syscall_thread_create(struct __pthread_t** thread, void* (*func)(void*), void* arg, void* stack,
                                   size_t stackSize);

int __wrap___syscall_thread_create(struct __pthread_t** thread, void* (*func)(void*), void* arg, void* stack,
                                   size_t stackSize) {
    return __real___syscall_thread_create(thread, func, arg, stack, stackSize != 0 ? stackSize : THREAD_STACK_SIZE);
}
