#!/usr/bin/env python3
"""Resume el mapa del enlazador: cuanto ocupa cada carpeta o biblioteca en MEM1 y MEM2.

Uso: memory_map.py soh.map [--top 30]

Sirve tambien cuando el enlace falla porque algo no cabe: ld escribe el mapa igual.
"""
import argparse
import re
import sys

MB = 1024 * 1024

NUMBERS = re.compile(r"^\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)\s+(\S.*)$")
INPUT = re.compile(r"^ (\.[^\s]*|COMMON)(.*)$")
OUTPUT = re.compile(r"^(\.[^\s]+)")


def group_name(path):
    """"soh/CMakeFiles/soh.dir/soh/Enhancements/x.o" -> "soh/Enhancements"; "a/libz.a(inflate.o)" -> "libz.a"."""
    archive = re.search(r"([^/\\]+\.a)\([^()]*\)$", path)
    if archive:
        return archive.group(1)
    inside = re.search(r"CMakeFiles/[^/]+\.dir/(.*)$", path)
    if not inside:
        return path.replace("\\", "/").rsplit("/", 1)[-1]
    folders = inside.group(1).split("/")[:-1]
    if folders[:3] == ["soh", "Enhancements", "randomizer"]:
        return "soh/Enhancements/randomizer"
    return "/".join(folders[:2]) or inside.group(1)


def read_map(lines):
    """Genera (seccion de salida, seccion de entrada, direccion, tamano, archivo)."""
    started = False
    output = None
    pending = None
    for line in lines:
        line = line.rstrip("\n")
        if not started:
            started = line.startswith("Linker script and memory map")
            continue
        if pending is not None:
            numbers = NUMBERS.match(line)
            name, pending = pending, None
            if numbers:
                yield output, name, int(numbers.group(1), 16), int(numbers.group(2), 16), numbers.group(3)
                continue
        found = OUTPUT.match(line)
        if found:
            output = found.group(1)
            continue
        found = INPUT.match(line)
        if found:
            rest = found.group(2)
            if not rest.strip():
                pending = found.group(1)  # nombre largo: los numeros van en la linea siguiente
                continue
            numbers = NUMBERS.match(rest)
            if numbers:
                yield output, found.group(1), int(numbers.group(1), 16), int(numbers.group(2), 16), numbers.group(3)


def kind_of(output):
    if output.startswith(".text") or output == ".init":
        return "codigo"
    if "bss" in output:
        return "bss"
    return "datos"


def summarize(lines):
    groups = {}
    for output, _, address, size, path in read_map(lines):
        if size == 0 or output is None:
            continue
        if 0x80000000 <= address < 0x82000000:
            memory = 1
        elif 0x90000000 <= address < 0x94000000:
            memory = 2
        else:
            continue  # secciones de depuracion
        row = groups.setdefault(group_name(path), {})
        key = (memory, kind_of(output))
        row[key] = row.get(key, 0) + size
    return groups


def table(groups, top):
    columns = [(memory, kind) for memory in (1, 2) for kind in ("codigo", "datos", "bss")]
    header = "%-34s %25s | %25s" % ("MB por carpeta o biblioteca", "---------- MEM1 ---------",
                                    "---------- MEM2 ---------")
    names = "%-34s %8s %8s %7s | %8s %8s %7s" % (("",) + tuple(kind for _, kind in columns))
    ordered = sorted(groups, key=lambda g: -sum(groups[g].values()))
    shown = ordered[:top]
    rows = [(name, groups[name]) for name in shown]
    rest, total = {}, {}
    for name in ordered:
        for key, size in groups[name].items():
            total[key] = total.get(key, 0) + size
            if name not in shown:
                rest[key] = rest.get(key, 0) + size
    if rest:
        rows.append(("(%d mas)" % (len(ordered) - len(shown)), rest))
    rows.append(("TOTAL", total))
    out = [header, names]
    for name, row in rows:
        values = tuple(row.get(key, 0) / MB for key in columns)
        out.append("%-34s %8.2f %8.2f %7.2f | %8.2f %8.2f %7.2f" % ((name[-34:],) + values))
    for memory in (1, 2):
        out.append("MEM%d en total: %.2f MB" % (
            memory, sum(size for key, size in total.items() if key[0] == memory) / MB))
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("map")
    parser.add_argument("--top", type=int, default=30)
    args = parser.parse_args()
    with open(args.map, encoding="utf-8", errors="replace") as stream:
        groups = summarize(stream)
    if not groups:
        sys.exit("memory_map: no se encontro ninguna seccion en " + args.map)
    print(table(groups, args.top), end="")


if __name__ == "__main__":
    main()
