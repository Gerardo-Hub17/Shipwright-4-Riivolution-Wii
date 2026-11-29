#!/usr/bin/env python3
"""Genera boot.dol: el cargador (boot.elf) mas el juego (soh.elf) comprimido.

Uso: pack_boot.py --loader soh_boot.elf --program soh.elf --output boot.dol [--report memoria.txt]
"""
import argparse
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))

# Limites del Homebrew Channel (config.h): fuera de esto no carga el .dol
HBC_MIN_ADDR = 0x80003400
HBC_MAX_ADDR = 0x8132FBFF
HBC_MAX_SIZE = HBC_MAX_ADDR - HBC_MIN_ADDR

MEM1_END = 0x81800000
MB = 1024 * 1024


def fail(message):
    sys.exit("pack_boot: error: " + message)


def read_constants():
    with open(os.path.join(HERE, "boot_format.h"), encoding="utf-8") as header:
        found = re.findall(r"#define\s+(BOOT_\w+)\s+(0x[0-9A-Fa-f]+|\d+)u?\b", header.read())
    return {name: int(value, 0) for name, value in found}


def read_elf(path):
    """Devuelve (entry, [(direccion, datos, tamano en memoria, flags)]) de un ELF PowerPC."""
    with open(path, "rb") as stream:
        data = stream.read()
    if data[:6] != b"\x7fELF\x01\x02" or struct.unpack_from(">H", data, 18)[0] != 20:
        fail(path + " no es un ELF PowerPC de 32 bits")
    entry, table = struct.unpack_from(">II", data, 24)
    entry_size, count = struct.unpack_from(">HH", data, 42)
    segments = []
    for index in range(count):
        kind, offset, addr, _, file_size, mem_size, flags, _ = struct.unpack_from(
            ">8I", data, table + index * entry_size)
        if kind != 1 or mem_size == 0:  # solo PT_LOAD
            continue
        if offset + file_size > len(data) and file_size:
            fail(path + ": segmento truncado")
        segments.append((addr, data[offset:offset + file_size] if file_size else b"", mem_size, flags))
    return entry, sorted(segments, key=lambda s: s[0])


def pad(data, align=32):
    return data + bytes(-len(data) % align)


def build_payload(c, entry, segments):
    stored = []
    mem1_end = mem1_loaded_end = 0x80000000
    mem2_end = c["BOOT_MEM2_ADDR"]
    for addr, data, mem_size, _ in segments:
        end = addr + mem_size
        if HBC_MIN_ADDR <= addr and end <= MEM1_END:
            mem1_end = max(mem1_end, end)
            if data:
                mem1_loaded_end = max(mem1_loaded_end, addr + len(data))
                if addr + len(data) > c["BOOT_BASE_ADDR"]:
                    fail("lo que el juego carga en MEM1 llega a 0x%08X y boot.dol empieza en 0x%08X. "
                         "Hay que quitar cosas de la lista de MEM1 en soh-wii.ld" % (addr + len(data), c["BOOT_BASE_ADDR"]))
                stored.append((addr, data, mem_size))
        elif c["BOOT_MEM2_ADDR"] <= addr and end <= c["BOOT_MEM2_END"]:
            mem2_end = max(mem2_end, end)
            stored.append((addr, data, mem_size))
        else:
            fail("segmento fuera de rango: 0x%08X - 0x%08X" % (addr, end))

    if not stored or len(stored) > c["BOOT_MAX_SEGMENTS"]:
        fail("numero de segmentos no admitido: %d" % len(stored))

    # Primero los datos de MEM1: son los unicos que boot.dol tiene que apartar (boot_format.h)
    stored.sort(key=lambda s: (s[0] >= c["BOOT_MEM2_ADDR"], s[0]))
    offset = c["BOOT_HEADER_SIZE"] + len(stored) * c["BOOT_SEGMENT_SIZE"]
    offset += -offset % 32
    table = b""
    blobs = b""
    keep = offset
    for addr, data, mem_size in stored:
        packed = zlib.compress(data, 9) if data else b""
        table += struct.pack(">8I", addr, len(data), mem_size, offset + len(blobs), len(packed), 0, 0, 0)
        blobs += pad(packed)
        if addr < c["BOOT_MEM2_ADDR"]:
            keep = offset + len(blobs)
    total = offset + len(blobs)
    header = struct.pack(">8I", c["BOOT_MAGIC"], c["BOOT_VERSION"], entry, total, len(stored), keep, 0, 0)
    payload = pad(header + table) + blobs
    assert len(payload) == total

    limit = c["BOOT_BASE_ADDR"] - c["BOOT_PAYLOAD_ADDR"]
    if total > limit:
        fail("los datos comprimidos ocupan %.2f MB y solo caben %.2f MB. Hay que reducir el tamano del juego"
             % (total / MB, limit / MB))
    # La misma cuenta que BootBufferAddr() en boot_unpack.c
    buffer_addr = (c["BOOT_MEM2_END"] - keep) & ~31
    if mem2_end > buffer_addr:
        fail("el juego en MEM2 llega a 0x%08X y la copia temporal de boot.dol empieza en 0x%08X "
             "(sobran %.1f MB)" % (mem2_end, buffer_addr, (mem2_end - buffer_addr) / MB))

    stats = {
        "mem1_used": mem1_end - 0x80000000,
        "mem1_loaded_end": mem1_loaded_end,
        "mem2_used": mem2_end - 0x90000000,
        "raw": sum(len(data) for _, data, _ in stored),
        "packed": total,
        "packed_limit": limit,
    }
    return payload, stats


def build_dol(c, entry, segments, payload):
    text, data_sections, bss = [], [], []
    for addr, data, mem_size, flags in segments:
        if addr < c["BOOT_BASE_ADDR"] or addr + mem_size > MEM1_END:
            fail("el cargador tiene un segmento fuera de su zona: 0x%08X" % addr)
        if data:
            if addr + len(data) - 1 > HBC_MAX_ADDR:
                fail("el cargador supera el limite del Homebrew Channel")
            (text if flags & 1 else data_sections).append((addr, pad(data)))
        if mem_size > len(data):
            bss.append((addr + len(data), addr + mem_size))
    if not any(addr <= entry < addr + len(data) for addr, data in text):
        fail("el punto de entrada del cargador no esta en su codigo")

    data_sections.append((c["BOOT_PAYLOAD_ADDR"], pad(payload)))
    if len(text) > 7 or len(data_sections) > 11:
        fail("demasiadas secciones para un .dol")
    loaded = sorted(text + data_sections)
    for (addr, data), (next_addr, _) in zip(loaded, loaded[1:]):
        if addr + len(data) > next_addr:
            fail("secciones solapadas en 0x%08X" % next_addr)

    offsets = [0] * 18
    addresses = [0] * 18
    sizes = [0] * 18
    body = b""
    for first, sections in ((0, text), (7, data_sections)):
        for index, (addr, data) in enumerate(sections, first):
            offsets[index] = 0x100 + len(body)
            addresses[index] = addr
            sizes[index] = len(data)
            body += data
    bss_start = min((start for start, _ in bss), default=0)
    bss_size = max((end for _, end in bss), default=0) - bss_start
    header = struct.pack(">57I", *offsets, *addresses, *sizes, bss_start, bss_size, entry)
    dol = pad(header, 0x100) + body
    if len(dol) > HBC_MAX_SIZE:
        fail("boot.dol ocupa %d bytes; el Homebrew Channel admite %d" % (len(dol), HBC_MAX_SIZE))
    return dol


def report(stats, dol_size):
    return "\n".join([
        "MEM1: el juego usa %.1f MB de 24 (quedan %.1f MB)" % (
            stats["mem1_used"] / MB, 24 - stats["mem1_used"] / MB),
        "MEM1: la parte que se carga llega a 0x%08X (limite 0x81180000)" % stats["mem1_loaded_end"],
        "MEM2: el juego usa %.1f MB de 64 (quedan unos %.1f MB para el heap)" % (
            stats["mem2_used"] / MB, (0x033E0000 - stats["mem2_used"]) / MB),
        "boot.dol: %.1f MB (limite %.1f); el juego pasa de %.1f MB a %.1f MB comprimido" % (
            dol_size / MB, HBC_MAX_SIZE / MB, stats["raw"] / MB, stats["packed"] / MB),
        "Comprimido: quedan %.2f MB antes del limite de %.1f MB" % (
            (stats["packed_limit"] - stats["packed"]) / MB, stats["packed_limit"] / MB),
    ]) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--loader", required=True)
    parser.add_argument("--program", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--report")
    args = parser.parse_args()

    constants = read_constants()
    program_entry, program = read_elf(args.program)
    loader_entry, loader = read_elf(args.loader)
    payload, stats = build_payload(constants, program_entry, program)
    dol = build_dol(constants, loader_entry, loader, payload)

    with open(args.output, "wb") as stream:
        stream.write(dol)
    summary = report(stats, len(dol))
    if args.report:
        with open(args.report, "w", encoding="utf-8") as stream:
            stream.write(summary)
    print(summary, end="")


if __name__ == "__main__":
    main()
