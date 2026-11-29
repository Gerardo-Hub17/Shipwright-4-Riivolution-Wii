#!/usr/bin/env python3
"""Resume el mapa del enlazador: cuanto ocupa cada carpeta o biblioteca en MEM1 y MEM2.

Uso: memory_map.py soh.map [--top 30] [--files 30] [--functions 20]

Ademas lista los archivos y las funciones con mas codigo, para saber donde recortar.
Las lineas son cortas para poder leerlas en un telefono.

Al principio avisa si queda alguna variable thread_local, que en Wii corrompe memoria.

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


def short_file(path, width):
    """Quita el principio comun de las rutas y recorta por la izquierda."""
    name = re.sub(r"^.*CMakeFiles/[^/]+\.dir/(soh/)?", "", path)
    name = re.sub(r"^.*/([^/]+\.a\()", r"\1", name)
    return name if len(name) <= width else "..." + name[3 - width:]


def summarize(lines):
    """Devuelve (carpetas, codigo por archivo, codigo por funcion)."""
    groups, files, functions = {}, {}, {}
    for output, section, address, size, path in read_map(lines):
        if size == 0 or output is None:
            continue
        if 0x80000000 <= address < 0x82000000:
            memory = 1
        elif 0x90000000 <= address < 0x94000000:
            memory = 2
        else:
            continue  # secciones de depuracion
        kind = kind_of(output)
        row = groups.setdefault(group_name(path), {})
        row[(memory, kind)] = row.get((memory, kind), 0) + size
        if kind == "codigo":
            files[path] = files.get(path, 0) + size
            if section.startswith(".text."):
                key = (section[len(".text."):], path)
                functions[key] = functions.get(key, 0) + size
    return groups, files, functions


def table(groups, top):
    def sizes(row):
        return (sum(size for key, size in row.items() if key[0] == 1),
                sum(size for key, size in row.items() if key[0] == 2),
                row.get((1, "codigo"), 0) + row.get((2, "codigo"), 0))

    def line(name, row):
        return "%-28s %6.2f %6.2f %6.2f" % ((name[-28:],) + tuple(size / MB for size in sizes(row)))

    ordered = sorted(groups, key=lambda g: -sum(groups[g].values()))
    rest, total = {}, {}
    for index, name in enumerate(ordered):
        for key, size in groups[name].items():
            total[key] = total.get(key, 0) + size
            if index >= top:
                rest[key] = rest.get(key, 0) + size
    out = ["MB por carpeta o biblioteca    MEM1   MEM2 codigo"]
    out += [line(name, groups[name]) for name in ordered[:top]]
    if rest:
        out.append(line("(%d mas)" % (len(ordered) - top), rest))
    out.append(line("TOTAL", total))
    return out


def thread_locals(lines):
    """Variables thread_local que quedan: las secciones .tbss y .tdata."""
    found = {}
    for _, section, _, size, path in read_map(lines):
        if size and section.startswith((".tbss", ".tdata")):
            found[(section, path)] = found.get((section, path), 0) + size
    if not found:
        return ["Variables thread_local: ninguna (bien)"]
    out = ["OJO: quedan variables thread_local (fallan en Wii)"]
    for (section, path), size in sorted(found.items(), key=lambda item: -item[1]):
        out.append("%6d bytes %s" % (size, short_file(path, 39)))
        out.append("       " + section[:45])
    return out


def largest(files, functions, file_count, function_count):
    out = ["", "Archivos con mas codigo (MB)"]
    for path, size in sorted(files.items(), key=lambda item: -item[1])[:file_count]:
        out.append("%6.2f %s" % (size / MB, short_file(path, 45)))
    out += ["", "Funciones mas grandes (KB)"]
    for (name, path), size in sorted(functions.items(), key=lambda item: -item[1])[:function_count]:
        out.append("%6d %s" % (size // 1024, short_file(path, 45)))
        out.append("       " + name[:45])
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("map")
    parser.add_argument("--top", type=int, default=30)
    parser.add_argument("--files", type=int, default=30)
    parser.add_argument("--functions", type=int, default=20)
    args = parser.parse_args()
    with open(args.map, encoding="utf-8", errors="replace") as stream:
        lines = stream.readlines()
    groups, files, functions = summarize(lines)
    if not groups:
        sys.exit("memory_map: no se encontro ninguna seccion en " + args.map)
    out = thread_locals(lines) + [""] + table(groups, args.top)
    out += largest(files, functions, args.files, args.functions)
    print("\n".join(out))


if __name__ == "__main__":
    main()
