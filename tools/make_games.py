#!/usr/bin/env python3
# license:BSD-3-Clause
"""Writes the list of MAME's systems the frontend shows, from MAME's sources.

    make_games.py <MAME folder> <output.tsv>

Every driver is run through the preprocessor alone, with the few macros that
declare games and ROMs turned into marks, so that games declared by macros of
their own are found too.  Nothing is compiled: it takes some seconds.

One line each, tab between: ROM name, title, maker, year, source file, original
("" when it is not a clone), and letters for what is true of it:
    h console or computer      w works          v vertical screen
    s save states              d needs a disk   r needs ROMs
    p its ROMs are all in the original's
    b a BIOS, not something to play
"""
import concurrent.futures
import os
import re
import subprocess
import sys

MACROS = """
#define CRC(x) "R" #x
#define SHA1(x) "S" #x
#define NO_DUMP "!"
#define BAD_DUMP "^"
#define PM_GAME(HOME, YEAR, NAME, PARENT, COMPANY, FULLNAME, FLAGS) @@G HOME @, #NAME @, #PARENT @, #YEAR @, COMPANY @, FULLNAME @, FLAGS @, ROM_NAME(NAME) @;
#define GAME(YEAR, NAME, PARENT, MACHINE, INPUT, CLASS, INIT, MONITOR, COMPANY, FULLNAME, FLAGS) PM_GAME(0, YEAR, NAME, PARENT, COMPANY, FULLNAME, MONITOR | FLAGS)
#define GAMEL(YEAR, NAME, PARENT, MACHINE, INPUT, CLASS, INIT, MONITOR, COMPANY, FULLNAME, FLAGS, LAYOUT) PM_GAME(0, YEAR, NAME, PARENT, COMPANY, FULLNAME, MONITOR | FLAGS)
#define SYST(YEAR, NAME, PARENT, COMPAT, MACHINE, INPUT, CLASS, INIT, COMPANY, FULLNAME, FLAGS) PM_GAME(1, YEAR, NAME, PARENT, COMPANY, FULLNAME, FLAGS)
#define CONS SYST
#define COMP SYST
"""

INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(?:"([^"]+)"|<[^>]+>).*$', re.M)
SYSTEM = re.compile(r"@@G (.*?)@;", re.S)
ROMS = re.compile(r"\brom_(\w+)\s*\[\]\s*=\s*\{(.*?)ROMENTRYTYPE_END", re.S)
ENTRY = re.compile(r'\{\s*((?:nullptr|"(?:[^"\\]|\\.)*"\s*)+)\s*,\s*((?:nullptr|"(?:[^"\\]|\\.)*"\s*)+)\s*,([^{}]*)\}', re.S)
STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def rom_macros(mame):
    """romentry.h's own macros: the types and constants they use stay as names"""
    text = open(mame + "/src/emu/romentry.h", encoding="utf-8").read().replace("\\\n", " ")
    lines = [line for line in text.splitlines() if re.match(r"#define\s+(ROM\w*|DISK_\w+)\(", line) or re.match(r"#define\s+ROM_END\b", line)]
    return "\n".join(lines) + "\n" + MACROS


def gather(path, root, seen):
    """a source with MAME's driver headers put in place, and no others"""
    seen.add(path)
    text = open(path, encoding="utf-8", errors="replace").read()

    def replace(match):
        name = match[1]
        for folder in (os.path.dirname(path), root, root + "/shared") if name else ():
            found = os.path.normpath(os.path.join(folder, name))
            if found.startswith(root) and os.path.isfile(found) and not found.endswith((".lh", ".png")):
                return "" if found in seen else gather(found, root, seen)
        return ""
    return INCLUDE.sub(replace, text)


def literal(text):
    joined = "".join(STRING.findall(text))
    return joined.encode("utf-8").decode("unicode_escape").encode("latin-1", "ignore").decode("utf-8", "replace") if "\\" in joined else joined


def number(text):
    try:
        return eval(re.sub(r"(?<=[0-9a-fA-F])[uUlL]+\b", "", text), {"__builtins__": {}})
    except Exception:
        return text.strip()


def read_source(job):
    root, source, macros = job
    text = macros + gather(root + "/" + source, root, set())
    run = subprocess.run(["clang-18", "-E", "-P", "-xc++", "-w", "-"], input=text.encode(), capture_output=True)
    out = run.stdout.decode("utf-8", "replace")
    roms = {}
    for name, body in ROMS.findall(out):
        needed, disk = set(), False
        for title, hashes, rest in ENTRY.findall(body):
            if "ROMENTRYTYPE_REGION" in rest:
                disk = disk or "DATATYPEDISK" in rest
            elif "ROMENTRYTYPE_ROM" in rest and "ROM_OPTIONAL" not in rest and "nullptr" not in title:
                digest = literal(hashes)
                if "!" not in digest:
                    needed.add((number(rest.split(",")[1]), digest))
        roms[name] = (needed, disk)
    games = []
    for body in SYSTEM.findall(out):
        home, name, parent, year, company, title, flags, table = (part.strip() for part in body.split("@,"))
        games.append((literal(name), literal(title), literal(company), literal(year), literal(parent), home == "1", flags, table))
    problem = run.stderr.decode("utf-8", "replace") if run.returncode else ""
    return source, games, roms, problem


def main():
    mame, target = sys.argv[1], sys.argv[2]
    root = mame + "/src/mame"
    wanted, source = {}, None
    for line in open(root + "/mame.lst", encoding="utf-8"):
        line = line.split("//")[0].strip()
        if line.startswith("@source:"):
            source = line[8:]
        elif re.fullmatch(r"\w+", line):
            wanted[line] = source
    macros = rom_macros(mame)
    sources = sorted(set(wanted.values()))
    games, roms = {}, {}
    with concurrent.futures.ProcessPoolExecutor(max_workers=max(os.cpu_count() - 4, 1)) as pool:
        for source, found, tables, problem in pool.map(read_source, ((root, name, macros) for name in sources), chunksize=16):
            if problem:
                print(f"{source}: {problem[:300]}", file=sys.stderr)
            for table, value in tables.items():
                roms[source, table] = value
            for game in found:
                if game[0] in wanted and wanted[game[0]] == source:
                    games[game[0]] = (source,) + game

    missing = sorted(set(wanted) - set(games) - {"___empty"})
    print(f"{len(wanted)} systems in mame.lst, {len(games)} read", file=sys.stderr)
    if missing:
        sys.exit(f"{len(missing)} not found: {' '.join(missing[:40])}")

    bios = {name for name, game in games.items() if "MACHINE_IS_BIOS_ROOT" in game[7]}
    nothing = (set(), False)

    def table(name):
        return roms.get((games[name][0], games[name][8].removeprefix("rom_")))

    unknown = [name for name in games if name not in bios and table(name) is None and games[name][8] != "rom_0"]
    if unknown:
        sys.exit(f"{len(unknown)} without a ROM table: {' '.join(unknown[:40])}")

    count = 0
    with open(target, "w", encoding="utf-8", newline="\n") as out:
        for name, (source, _, title, company, year, parent, home, flags, _) in sorted(games.items()):
            if name.startswith("_"):
                continue
            if parent not in games or parent in bios:
                parent = ""
            needed, disk = table(name) or nothing
            letters = "".join(letter for letter, true in (
                    ("h", home),
                    ("w", "MACHINE_NOT_WORKING" not in flags),
                    ("v", bool(re.search(r"\bROT90\b|\bROT270\b|SWAP_XY", flags))),
                    ("s", "MACHINE_SUPPORTS_SAVE" in flags),
                    ("d", disk),
                    ("r", bool(needed)),
                    ("p", bool(parent) and needed <= (table(parent) or nothing)[0]),
                    ("b", name in bios)) if true)
            out.write("\t".join((name, title, company, year, source, parent, letters)) + "\n")
            count += 1
    print(f"{count} systems written, {len(bios)} of them BIOSes", file=sys.stderr)


if __name__ == "__main__":
    main()
