/*
 * El programa ocupa el principio de MEM2 (ver soh-wii.ld). libogc declara esta
 * variable como "weak" y la usa como inicio del heap en MEM2: sin redefinirla,
 * malloc pisaria el codigo y los datos que viven alli.
 */
extern unsigned char __mem2_end[]; /* definido en soh-wii.ld */

/* En .sdata porque libogc puede acceder a ella como dato pequeno */
__attribute__((section(".sdata"))) void* __myArena2Lo = __mem2_end;
