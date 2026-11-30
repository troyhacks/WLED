#!/usr/bin/env python3
"""Syntax-check the WLED sources without a build.

Takes the compile command for wled.cpp from .pio/build/<env>/compile_commands.json,
turns it into a -fsyntax-only run, and adds the flags the database does not
carry: the -D macros from platformio/idf/esp32p4.ini, the include paths of the
libraries under .pio/libdeps, and the include paths of the IDF components the
(stale) database lacks.

    python tools/hub75_syntax_check.py [env] [file ...]
"""

import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENV = sys.argv[1] if len(sys.argv) > 1 else "esp32p4_idf_rev3"
FILES = sys.argv[2:] or ["wled00/wled.cpp"]
IDF = os.path.join(os.path.expanduser("~"), ".platformio/packages/framework-espidf")


def ini_defines():
    """The -D macros of the env, from platformio/idf/esp32p4.ini."""
    text = open(os.path.join(ROOT, "platformio/idf/esp32p4.ini"), encoding="utf-8").read()
    section = re.search(r"\[esp32p4_idf_flags\](.*?)(?=\n\[)", text, re.S)
    if not section:
        return []
    defines = []
    for line in section.group(1).splitlines():
        line = line.split(";", 1)[0].strip()
        if line.startswith("-D"):
            defines.append(line)
    return defines


def extra_includes():
    """The include paths the database does not carry, as -I flags."""
    out = []
    # The libraries under .pio/libdeps: their src and include directories.
    base = os.path.join(ROOT, ".pio/libdeps", ENV)
    for lib in sorted(os.listdir(base)) if os.path.isdir(base) else []:
        for sub in ("src", "include", "examples"):
            p = os.path.join(base, lib, sub)
            if os.path.isdir(p):
                out.append("-I" + p.replace("\\", "/"))
    # Every IDF component's include directory, except the ones that shadow the
    # chip's own headers (the Linux and newlib ones).
    skip = {"linux", "newlib", "vfs", "hal"}
    comp = os.path.join(IDF, "components")
    for name in sorted(os.listdir(comp)):
        if name in skip:
            continue
        for sub in ("include", "priv_include"):
            p = os.path.join(comp, name, sub)
            if os.path.isdir(p):
                out.append("-I" + p.replace("\\", "/"))
                # Some components nest their headers one level deeper.
                for nested in sorted(os.listdir(p)):
                    n = os.path.join(p, nested)
                    if os.path.isdir(n):
                        out.append("-I" + n.replace("\\", "/"))
    return sorted(set(out))


def main():
    db_path = os.path.join(ROOT, ".pio/build", ENV, "compile_commands.json")
    db = json.load(open(db_path, encoding="utf-8"))
    entry = next(e for e in db if e["file"].replace("\\", "/").endswith("wled.cpp"))
    # The command's own quoting has escaped quotes in it (-Dfoo=\"bar\"), so
    # the split is on the whitespace that is not escaped.
    argv = [t.strip('"') for t in re.split(r"(?<!\\)\s+", entry["command"]) if t]

    out = []
    skip = False
    for a in argv:
        if skip:
            skip = False
            continue
        if a == "-o":
            skip = True
            continue
        if a == "-c":
            out.append("-fsyntax-only")
            continue
        out.append(a)

    # The command carries its own response file (the toolchain's cxxflags).
    # A response file inside a response file is not expanded, so its contents
    # are spliced in here.
    flat = []
    for a in out:
        if a.startswith("@"):
            path = a[1:].strip('"')
            if os.path.isfile(path):
                for line in open(path, encoding="utf-8"):
                    line = line.strip()
                    if line:
                        flat.append(line)
                continue
        flat.append(a)
    out = flat

    # The database lacks the project's own macros and the library paths.
    for d in ini_defines():
        if d not in out:
            out.append(d)
    # A macro whose value is quoted (the IDF's version strings) confuses the
    # response file's quoting, and none of them matters for the check.
    out = [a for a in out if '\\"' not in a]
    for i in extra_includes():
        if i not in out:
            out.append(i)

    # The command is longer than Windows' command line allows, so it goes
    # through a response file, which the compiler reads verbatim.
    rsp = os.path.join(ROOT, ".pio", "hub75_syntax_check.rsp")
    os.makedirs(os.path.dirname(rsp), exist_ok=True)

    rc = 0
    for f in FILES:
        src = os.path.join(ROOT, f).replace("\\", "/")
        # The response file's own rules: a backslash escapes the next
        # character, so the paths go in with forward slashes.
        args = [a for a in out[1:] if not a.replace("\\", "/").endswith("wled.cpp")]
        args.append(src)
        with open(rsp, "w", encoding="utf-8") as fh:
            # A path with spaces has to be quoted for the response file.
            fh.write("\n".join('"%s"' % a if " " in a else a for a in args))
        print("==>", f)
        p = subprocess.run([argv[0], "@" + rsp], cwd=entry["directory"],
                           capture_output=True, text=True)
        text = (p.stdout or "") + (p.stderr or "")
        # The colour escapes are noise in a log.
        text = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", text)
        sys.stdout.write(text)
        if p.returncode:
            rc = p.returncode
    sys.exit(rc)


if __name__ == "__main__":
    main()
