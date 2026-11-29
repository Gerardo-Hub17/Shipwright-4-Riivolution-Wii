/*
 * Formato de los datos comprimidos que lleva boot.dol. Lo escribe pack_boot.py
 * (que tambien lee los #define de este archivo) y lo lee boot_unpack.c.
 *
 * Todos los campos son enteros de 32 bits en big-endian.
 *
 *   cabecera  (32 bytes): magic, version, entry, total_size, segment_count, 0, 0, 0
 *   segmentos (32 bytes c/u): dest, file_size, mem_size, data_offset, packed_size, 0, 0, 0
 *   datos zlib de cada segmento, alineados a 32 bytes
 */
#ifndef SOH_WII_BOOT_FORMAT_H
#define SOH_WII_BOOT_FORMAT_H

#define BOOT_MAGIC 0x534F4842u /* "SOHB" */
#define BOOT_VERSION 1u
#define BOOT_HEADER_SIZE 32u
#define BOOT_SEGMENT_SIZE 32u
#define BOOT_MAX_SEGMENTS 16u

/* Mapa de memoria mientras carga boot.dol. soh-wii.ld usa los mismos limites. */
#define BOOT_PAYLOAD_ADDR 0x80100000u /* el .dol deja aqui los datos comprimidos */
#define BOOT_BASE_ADDR 0x81180000u    /* codigo de boot.dol; lo que el juego carga en MEM1 termina antes */
#define BOOT_MEM2_ADDR 0x90002000u    /* inicio de MEM2 para el juego */
#define BOOT_MEM2_END 0x933E0000u     /* a partir de aqui es de IOS */
/* boot.dol copia los datos comprimidos justo antes de BOOT_MEM2_END (ver BootBufferAddr):
   el juego en MEM2 tiene que terminar antes de esa copia */

#endif
