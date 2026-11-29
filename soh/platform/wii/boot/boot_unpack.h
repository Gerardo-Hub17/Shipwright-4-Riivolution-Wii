#ifndef SOH_WII_BOOT_UNPACK_H
#define SOH_WII_BOOT_UNPACK_H

#include <stdint.h>

/* Convierte una direccion de la Wii en un puntero utilizable */
typedef uint8_t* (*BootMapFn)(uint32_t addr);
/* Se llama tras escribir un segmento: data_size bytes escritos, code_size posibles instrucciones */
typedef void (*BootFlushFn)(void* ptr, uint32_t data_size, uint32_t code_size);

uint32_t BootRead32(const uint8_t* p);

/* Direccion de MEM2 donde se copian los datos comprimidos, segun su tamano */
uint32_t BootBufferAddr(uint32_t total);

/*
 * Descomprime todos los segmentos en su destino y pone a cero la parte sin datos
 * de los que van en MEM2. Devuelve NULL si todo va bien o un mensaje de error.
 */
const char* BootUnpack(const uint8_t* payload, BootMapFn map, BootFlushFn flush, uint32_t* entry);

#endif
