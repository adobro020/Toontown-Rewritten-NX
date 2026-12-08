#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - the Phase 8 symbol coverage report: every X11, GLX,
# GL and audio symbol TTREngine imports (docs/recon/engine-91bff107-imports.txt:
# the DT_NEEDED imports and the 174 names it asks glXGetProcAddress for) must
# be exported by the library the guest gives Box64 for it:
#
#   libX11.so.6     guest/shims/x11 (179 imports)
#   libOpenGL.so.0  guest/shims/gl, libGL.so.1 (86)
#   libGLX.so.0     the same library (14)
#   glXGetProcAddress  the same library: a GL function or GLX's own (174)
#   libopenal.so.1  Debian's OpenAL Soft 1.19.1 (26), whose ALSA backend
#                   loads our libasound.so.2: every snd_ function it and
#                   libsndio name is checked too
#
# and lists the imports the shims answer as a failure (logged once), read
# from the shims' source (x11/misc.c's NO_DRAW, nx2x_log_once).
#
# usage: shim_coverage.py <imports.txt> <shim lib dir> <libopenal.so.1> <libsndio.so.7> <shim source dir>
# Runs nm and strings (the bench container). Prints a Markdown report; exit 1
# if anything is missing.
import re
import subprocess
import sys
from pathlib import Path


def imports(path: str) -> dict[str, list[str]]:
    groups: dict[str, list[str]] = {}
    section = engine = None
    for line in Path(path).read_text().splitlines():
        if line.startswith("## "):
            engine = line[3:].strip()
            section = "procaddress" if engine.startswith("GL and GLX") else None
            continue
        m = re.match(r"### (\S+)", line)
        if m:
            section = m.group(1) if engine == "TTREngine" else None
            continue
        if section and line.startswith("    "):
            groups.setdefault(section, []).append(line.strip())
    return groups


def exported(lib: str) -> set[str]:
    out = subprocess.run(["nm", "-D", "--defined-only", lib], capture_output=True, text=True, check=True).stdout
    return {ln.split()[-1].split("@")[0] for ln in out.splitlines() if ln.strip()}


def undefined(lib: str, prefix: str) -> set[str]:
    out = subprocess.run(["nm", "-D", "--undefined-only", lib], capture_output=True, text=True, check=True).stdout
    return {ln.split()[-1].split("@")[0] for ln in out.splitlines() if ln.split()[-1].startswith(prefix)}


def dlsym_names(lib: str, prefix: str) -> set[str]:
    out = subprocess.run(["strings", lib], capture_output=True, text=True, check=True).stdout
    return {s for s in out.splitlines() if re.fullmatch(prefix + r"[a-z0-9_]+", s)}


def failures(src: str) -> set[str]:
    names: set[str] = set()
    for f in Path(src).rglob("*.c"):
        text = f.read_text()
        names |= set(re.findall(r"NO_DRAW\((X\w+)", text))
        names |= set(re.findall(r'nx2x_log_once\("(X\w+)', text))
        names |= set(re.findall(r'nx2gl_log\("glx: (glX\w+) is not available', text))
    return names


def main() -> int:
    imp_path, shim_dir, openal, sndio, src = sys.argv[1:6]
    groups = imports(imp_path)
    lib = Path(shim_dir)
    x11 = exported(str(lib / "libX11.so.6"))
    gl = exported(str(lib / "libGL.so.1"))
    al = exported(openal)
    asound = exported(str(lib / "libasound.so.2"))
    rows = [
        ("libX11.so.6", "guest/shims/x11 → libX11.so.6", groups.get("libX11.so.6", []), x11),
        ("libOpenGL.so.0", "guest/shims/gl → libGL.so.1", groups.get("libOpenGL.so.0", []), gl),
        ("libGLX.so.0", "guest/shims/gl → libGL.so.1", groups.get("libGLX.so.0", []), gl),
        ("glXGetProcAddress", "guest/shims/gl → libGL.so.1", groups.get("procaddress", []), gl),
        ("libopenal.so.1", "Debian OpenAL Soft 1.19.1", groups.get("libopenal.so.1", []), al),
    ]
    snd = sorted(dlsym_names(openal, "snd_") | undefined(sndio, "snd_"))
    rows.append(("libasound.so.2 (for OpenAL Soft, libsndio)", "guest/shims/alsa → libasound.so.2", snd, asound))
    missing_any = False
    print("| Imported from | Given by | Imports | Exported | Missing |")
    print("|---|---|---|---|---|")
    for name, by, wanted, have in rows:
        missing = sorted(set(wanted) - have)
        missing_any |= bool(missing)
        print(f"| {name} | {by} | {len(wanted)} | {len(wanted) - len(missing)} | "
              f"{', '.join(missing) if missing else 'none'} |")
    failed = sorted(failures(src) & (set(groups.get("libX11.so.6", [])) | set(groups.get("libGLX.so.0", []))))
    print()
    print(f"Imports answered as a failure, logged once ({len(failed)}): " + ", ".join(failed))
    return 1 if missing_any else 0


if __name__ == "__main__":
    sys.exit(main())
