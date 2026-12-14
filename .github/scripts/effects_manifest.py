#!/usr/bin/env python3
"""Writes effects.json: the plugins that were actually built and packaged, for VialLauncher.

    effects_manifest.py <out.json> <dir or archive>...

Looks through directories and .zip / .tar.gz archives for <name>.vst3, <name>.clap, <name>.component and <name>.lv2
(at any depth) and lists each <name> once: {"effects":[{"name":"Vial Chorus"},...]}.
"""
import json, os, sys, tarfile, zipfile

EXT = (".vst3", ".clap", ".component", ".lv2")


def names_in(path_parts):
    for part in path_parts:
        if part.lower().endswith(EXT):
            yield part[: part.rfind(".")]
            return


def scan(p, found):
    if os.path.isdir(p):
        for root, dirs, files in os.walk(p):
            for n in dirs + files:
                found.update(names_in([n]))
    elif p.endswith(".zip"):
        for n in zipfile.ZipFile(p).namelist():
            found.update(names_in(n.split("/")))
    elif p.endswith((".tar.gz", ".tgz")):
        with tarfile.open(p) as t:
            for n in t.getnames():
                found.update(names_in(n.split("/")))


def main():
    out, found = sys.argv[1], set()
    for p in sys.argv[2:]:
        scan(p, found)
    if not found:
        sys.exit("error: no plugins found in %s" % sys.argv[2:])
    with open(out, "w") as f:
        json.dump({"effects": [{"name": n} for n in sorted(found)]}, f, separators=(",", ":"))
        f.write("\n")
    print(open(out).read())


main()
