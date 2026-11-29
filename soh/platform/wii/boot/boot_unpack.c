/* Parte de boot.dol que no depende de la consola (se puede probar en un PC) */
#include <stddef.h>
#include <string.h>
#include <zlib.h>

#include "boot_format.h"
#include "boot_unpack.h"

uint32_t BootRead32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

uint32_t BootBufferAddr(uint32_t total) {
    return (BOOT_MEM2_END - total) & ~31u;
}

const char* BootUnpack(const uint8_t* payload, BootMapFn map, BootFlushFn flush, uint32_t* entry) {
    uint32_t total, count, i, buffer;

    if (BootRead32(payload) != BOOT_MAGIC || BootRead32(payload + 4) != BOOT_VERSION) {
        return "no se encuentran los datos del juego";
    }

    total = BootRead32(payload + 12);
    count = BootRead32(payload + 16);
    if (count == 0 || count > BOOT_MAX_SEGMENTS) {
        return "tabla de segmentos no valida";
    }
    if (total > BOOT_BASE_ADDR - BOOT_PAYLOAD_ADDR) {
        return "datos del juego demasiado grandes";
    }
    buffer = BootBufferAddr(total);

    for (i = 0; i < count; i++) {
        const uint8_t* seg = payload + BOOT_HEADER_SIZE + i * BOOT_SEGMENT_SIZE;
        uint32_t dest = BootRead32(seg);
        uint32_t fileSize = BootRead32(seg + 4);
        uint32_t memSize = BootRead32(seg + 8);
        uint32_t offset = BootRead32(seg + 12);
        uint32_t packedSize = BootRead32(seg + 16);
        int inMem2 = dest >= BOOT_MEM2_ADDR;
        uint32_t written;
        uint8_t* out;

        if (fileSize > memSize || offset > total || packedSize > total - offset) {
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
            if (uncompress(out, &length, payload + offset, packedSize) != Z_OK || length != fileSize) {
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

    *entry = BootRead32(payload + 8);
    return NULL;
}
