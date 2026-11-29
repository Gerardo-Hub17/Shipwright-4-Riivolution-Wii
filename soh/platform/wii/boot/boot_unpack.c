/* Parte de boot.dol que no depende de la consola (se puede probar en un PC) */
#include <stddef.h>
#include <string.h>
#include <zlib.h>

#include "boot_format.h"
#include "boot_unpack.h"

uint32_t BootRead32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

uint32_t BootBufferAddr(uint32_t size) {
    return (BOOT_MEM2_END - size) & ~31u;
}

/*
 * Descomprime los segmentos que van a una de las dos memorias. Los datos se leen de
 * "source", del que solo son validos los primeros "sourceSize" bytes.
 */
static const char* UnpackMemory(int mem2, const uint8_t* source, uint32_t sourceSize, uint32_t buffer, BootMapFn map,
                                BootFlushFn flush) {
    uint32_t count = BootRead32(source + 16);
    uint32_t i;

    for (i = 0; i < count; i++) {
        const uint8_t* seg = source + BOOT_HEADER_SIZE + i * BOOT_SEGMENT_SIZE;
        uint32_t dest = BootRead32(seg);
        uint32_t fileSize = BootRead32(seg + 4);
        uint32_t memSize = BootRead32(seg + 8);
        uint32_t offset = BootRead32(seg + 12);
        uint32_t packedSize = BootRead32(seg + 16);
        int inMem2 = dest >= BOOT_MEM2_ADDR;
        uint32_t written;
        uint8_t* out;

        if (inMem2 != mem2) {
            continue;
        }
        if (fileSize > memSize || offset > sourceSize || packedSize > sourceSize - offset) {
            return "segmento no valido";
        }
        /* En MEM1 el .bss lo borra el propio juego: puede llegar hasta donde esta boot.dol */
        if (inMem2 ? (dest > buffer || memSize > buffer - dest)
                   : (dest > BOOT_BASE_ADDR || fileSize > BOOT_BASE_ADDR - dest)) {
            return "un segmento pisaria al cargador";
        }

        out = map(dest);
        if (fileSize != 0) {
            uLongf length = fileSize;
            if (uncompress(out, &length, source + offset, packedSize) != Z_OK || length != fileSize) {
                return "error al descomprimir";
            }
        }

        written = fileSize;
        if (inMem2 && memSize > fileSize) {
            memset(out + fileSize, 0, memSize - fileSize);
            written = memSize;
        }
        if (written != 0) {
            flush(out, written, fileSize);
        }
    }

    return NULL;
}

const char* BootUnpack(const uint8_t* payload, BootMapFn map, BootFlushFn flush, uint32_t* entry) {
    uint32_t total, count, keep, buffer, start;
    uint8_t* copy;
    const char* error;

    if (BootRead32(payload) != BOOT_MAGIC || BootRead32(payload + 4) != BOOT_VERSION) {
        return "no se encuentran los datos del juego";
    }

    /* La cabecera se lee ahora: al descomprimir MEM1 se escribe encima */
    start = BootRead32(payload + 8);
    total = BootRead32(payload + 12);
    count = BootRead32(payload + 16);
    keep = BootRead32(payload + 20);
    if (count == 0 || count > BOOT_MAX_SEGMENTS) {
        return "tabla de segmentos no valida";
    }
    if (total > BOOT_BASE_ADDR - BOOT_PAYLOAD_ADDR) {
        return "datos del juego demasiado grandes";
    }
    if (keep < BOOT_HEADER_SIZE + count * BOOT_SEGMENT_SIZE || keep > total) {
        return "cabecera no valida";
    }
    buffer = BootBufferAddr(keep);

    /* 1. MEM2, directamente desde los datos que estan en MEM1 */
    error = UnpackMemory(1, payload, total, buffer, map, flush);
    if (error != NULL) {
        return error;
    }

    /* 2. Se aparta a MEM2 lo que hace falta para MEM1 y se descomprime desde la copia */
    copy = map(buffer);
    memcpy(copy, payload, keep);
    error = UnpackMemory(0, copy, keep, buffer, map, flush);
    if (error != NULL) {
        return error;
    }

    *entry = start;
    return NULL;
}
