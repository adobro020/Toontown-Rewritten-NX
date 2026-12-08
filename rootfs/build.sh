#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds the guest's root file system, build/rootfs/rootfs.ext4 (Phase 4):
#
#   /lib, /usr, /etc   a minimal Debian 12 arm64 base (rootfs/debian-packages.txt
#                      and their dependencies), extracted with mmdebstrap
#   /opt/python        CPython 3.12 for aarch64-unknown-linux-gnu, the stripped
#                      python-build-standalone build (rootfs/pins.env), with the
#                      launcher's packages as wheels (rootfs/requirements.lock)
#   /opt/Toontown-Rewritten-NX       our guest code (guest/adapter), the guest tests
#                      (tests/guest/python), the stub engine (tests/stub-engine)
#                      and the launcher's source, unmodified
#   /usr/bin/box64     Box64 for aarch64 with its recompiler on staged JIT
#                      regions, our patch series (box64/, Phases 7 and 10),
#                      its rc files /etc/box64.box64rc (the recompiler) and
#                      /etc/box64-interpreter.box64rc (the interpreter), and
#                      the x86-64 libraries it emulates
#                      (/usr/lib/box64-x86_64-linux-gnu); the x86-64 test
#                      programs in /opt/Toontown-Rewritten-NX/tests/x86_64 (built by
#                      `make x86-tests` in docker/ref-amd64)
#   /usr/lib/aarch64-linux-gnu  Phase 8's shims (guest/shims/build.sh): libX11
#                      and its extension libraries, libGL (also libGLX,
#                      libOpenGL), libasound; Debian's OpenAL Soft with
#                      /etc/openal/alsoft.conf; the display, input and audio
#                      tests' lists /etc/console-display.txt and
#                      /etc/bench-display.txt
#   /etc/console.txt   the list the console build runs (Phase 9's: the
#                      login UI drives the adapter, the handoff starts
#                      TTREngine through Box64; rootfs/lists), also
#                      /etc/console-play.txt; /etc/console-gui.txt Phase 6's
#                      (the fake API and the stub engine, tests/gui/lists);
#                      /etc/console-flow.txt Phase 5's scripted flow;
#                      /etc/bench.txt and /etc/bench-drive.txt the bench's
#
# Run by `make rootfs`, as root in docker/bench-arm64 (mmdebstrap and chroot);
# the results are given back to the user by the Makefile. Reproducible: the
# same pins give the same image, byte for byte (SOURCE_DATE_EPOCH, fixed ids,
# PYTHONHASHSEED=0 for the bytecode, sorted file lists). Downloads are checked
# against the hashes in rootfs/ and kept in build/rootfs-downloads/.
#
# The tree is built in the container's own file system, not in the Mac's
# shared folder: tar's hard links (terminfo) and chroot need a real one.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/rootfs/pins.env"
# shellcheck source=rootfs/wheels.sh
. "$ROOT/rootfs/wheels.sh"
export SOURCE_DATE_EPOCH LC_ALL=C TZ=UTC
OUT=$ROOT/build/rootfs
DL=$ROOT/build/rootfs-downloads
STAGE=${STAGE:-/tmp/Toontown-Rewritten-NX-rootfs}
PY=/opt/python/bin/python3.12
SITE=/opt/python/lib/python3.12/site-packages
SNAP=http://snapshot.debian.org/archive
[ "$(id -u)" = 0 ] || { echo "rootfs: run as root in the container (make rootfs)" >&2; exit 1; }

rm -rf "$STAGE" "$OUT"
mkdir -p "$OUT" "$DL/debs" "$DL/wheels"
step() { echo "== rootfs: $*"; }

# ---------- Debian base ----------
step "Debian $DEBIAN_SUITE arm64 base from snapshot $DEBIAN_SNAPSHOT"
packages=$(grep -v '^\s*#' "$ROOT/rootfs/debian-packages.txt" | grep . | paste -sd, -)
mkdir -p "$OUT/debs"
# Signatures checked with Debian's archive keyring (apt verifies the
# snapshot's Release files). The .deb files apt fetched are listed with
# their hashes (the package manifest, for the licences) and kept.
mmdebstrap --quiet --variant=extract --mode=chrootless --architectures=arm64 \
	--include="$packages" --keyring=/usr/share/keyrings/debian-archive-keyring.gpg \
	--aptopt='Acquire::Check-Valid-Until "false"' --aptopt='Acquire::Retries "5"' \
	--skip=cleanup/apt/cache \
	"$DEBIAN_SUITE" "$STAGE" \
	"deb [check-valid-until=no] $SNAP/debian/$DEBIAN_SNAPSHOT $DEBIAN_SUITE main" \
	"deb [check-valid-until=no] $SNAP/debian/$DEBIAN_SNAPSHOT $DEBIAN_SUITE-updates main" \
	"deb [check-valid-until=no] $SNAP/debian-security/$DEBIAN_SNAPSHOT $DEBIAN_SUITE-security main"
cp "$STAGE"/var/cache/apt/archives/*.deb "$OUT/debs/"
ls "$OUT"/debs/*.deb >/dev/null || { echo "rootfs: mmdebstrap fetched no packages" >&2; exit 1; }
cp -n "$OUT"/debs/*.deb "$DL/debs/" 2>/dev/null || true
{
	echo "# Debian packages in the guest's root (rootfs/build.sh): package version"
	echo "# architecture sha256-of-the-.deb. Generated; the build fails if it changes."
	for d in "$OUT"/debs/*.deb; do
		printf '%s %s %s %s\n' "$(dpkg-deb -f "$d" Package)" "$(dpkg-deb -f "$d" Version)" \
			"$(dpkg-deb -f "$d" Architecture)" "$(sha256sum "$d" | cut -d' ' -f1)"
	done | sort
} >"$OUT/debian-packages.lock"
rm -rf "$OUT/debs"
# No apt, dpkg or package database in the guest: nothing installs there.
rm -rf "$STAGE"/etc/apt "$STAGE"/var/lib/apt "$STAGE"/var/cache/apt "$STAGE"/var/lib/dpkg \
	"$STAGE"/var/log "$STAGE"/usr/share/man "$STAGE"/usr/share/info "$STAGE"/usr/share/lintian
# Mozilla's certificates as one bundle, as update-ca-certificates (the
# package's maintainer script, not run in an extract) would make it.
mkdir -p "$STAGE/etc/ssl/certs"
find "$STAGE/usr/share/ca-certificates/mozilla" -name '*.crt' | sort | while read -r c; do
	cat "$c"
	[ -z "$(tail -c1 "$c")" ] || echo
done >"$STAGE/etc/ssl/certs/ca-certificates.crt"
ln -sf certs/ca-certificates.crt "$STAGE/etc/ssl/cert.pem"

# The guest half of the host bridge (guest/shims), for nx2host.py. No -g:
# the same bytes from the same source.
mkdir -p "$STAGE/usr/lib"
gcc -O2 -Wall -Wextra -Werror -shared -fPIC -Wl,-soname,libnx2host.so -Wl,--build-id=none \
	"$ROOT/guest/shims/nx2host.c" -o "$STAGE/usr/lib/libnx2host.so"

# ---------- CPython ----------
step "CPython $PY_VERSION (python-build-standalone $PBS_RELEASE, stripped)"
tgz=cpython-$PY_VERSION+$PBS_RELEASE-aarch64-unknown-linux-gnu-install_only_stripped.tar.gz
if ! echo "$PY_SHA256  $DL/$tgz" | sha256sum -c --quiet - >/dev/null 2>&1; then
	curl -fsSL --retry 5 -o "$DL/$tgz" \
		"https://github.com/astral-sh/python-build-standalone/releases/download/$PBS_RELEASE/$tgz"
	echo "$PY_SHA256  $DL/$tgz" | sha256sum -c --quiet -
fi
mkdir -p "$STAGE/opt/python"
tar -xzf "$DL/$tgz" -C "$STAGE/opt/python" --strip-components=1 --no-same-owner
# What the guest never runs (rootfs/README.md, "What is left out").
L=$STAGE/opt/python/lib
rm -rf "$L"/python3.12/test "$L"/python3.12/idlelib "$L"/python3.12/tkinter \
	"$L"/python3.12/turtledemo "$L"/python3.12/turtle.py "$L"/python3.12/ensurepip \
	"$L"/python3.12/lib2to3 "$L"/python3.12/config-3.12-aarch64-linux-gnu \
	"$L"/python3.12/lib-dynload/_tkinter.*.so "$L"/tcl* "$L"/tk* "$L"/itcl* "$L"/thread* \
	"$L"/libpython3* "$L"/pkgconfig \
	"$STAGE"/opt/python/include "$STAGE"/opt/python/share \
	"$STAGE"/opt/python/bin/idle3* "$STAGE"/opt/python/bin/pydoc3* \
	"$STAGE"/opt/python/bin/2to3* "$STAGE"/opt/python/bin/python3*-config
find "$STAGE/opt/python" -name __pycache__ -prune -exec rm -rf {} +
# The interpreter is one static program: it must not need the shared library
# just removed.
if readelf -d "$STAGE$PY" | grep -q 'NEEDED.*libpython'; then
	echo "rootfs: $PY needs libpython" >&2
	exit 1
fi

# ---------- wheels ----------
step "wheels (rootfs/requirements.lock, --require-hashes --only-binary=:all:)"
build_pwinput "$ROOT/rootfs/build-requirements.lock" "$DL" "$DL/wheels"
"$HOST_PY" -m pip download -q --require-hashes --only-binary=:all: --no-deps \
	--find-links "$DL/wheels" -d "$DL/wheels" -r "$ROOT/rootfs/requirements.lock"
# Installed by the image's own interpreter, in the image (chroot): the paths
# in the installed files are the guest's.
mkdir -p "$STAGE/tmp/wheels" "$STAGE/dev" "$STAGE/proc"
cp "$DL"/wheels/*.whl "$ROOT/rootfs/requirements.lock" "$STAGE/tmp/wheels/"
# (The image has no env or shell: the environment is set outside the chroot.)
in_root() { env -i PATH=/opt/python/bin:/usr/bin:/bin HOME=/tmp TERM=dumb PYTHONHASHSEED=0 \
	SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" LC_ALL=C "$(command -v chroot)" "$STAGE" "$@"; }
in_root $PY -m pip install -q --no-index --find-links /tmp/wheels --require-hashes \
	--only-binary=:all: --no-deps --no-compile --no-cache-dir --disable-pip-version-check \
	--root-user-action=ignore -r /tmp/wheels/requirements.lock
# pip itself came with CPython and is not needed in the guest: nothing
# installs there.
in_root $PY -m pip uninstall -q -y --root-user-action=ignore pip
rm -rf "$STAGE/tmp/wheels"
rm -f "$STAGE"/opt/python/bin/pip*

# ---------- our code ----------
step "/opt/Toontown-Rewritten-NX: adapter, guest tests, the launcher (unmodified)"
mkdir -p "$STAGE/opt/Toontown-Rewritten-NX/adapter" "$STAGE/opt/Toontown-Rewritten-NX/tests" "$STAGE/opt/Toontown-Rewritten-NX/launcher"
# The adapter as the build carries it: NX2_BUILD=release leaves the test
# redirection out (tools/stage_adapter.py; Phase 5). Test images are debug.
python3 "$ROOT/tools/stage_adapter.py" --build "${NX2_BUILD:-debug}" "$STAGE/opt/Toontown-Rewritten-NX/adapter"
cp "$ROOT"/tests/guest/python/*.py "$STAGE/opt/Toontown-Rewritten-NX/tests/"
# The stub engine the adapter's handoff starts in tests (Phase 5): links the
# bridge for the runtime's counters. No -g, no build id: the same bytes.
gcc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/guest/shims" -Wl,--build-id=none \
	"$ROOT/tests/stub-engine/stub_engine.c" -L"$STAGE/usr/lib" -lnx2host \
	-o "$STAGE/opt/Toontown-Rewritten-NX/tests/stub-engine"
# The code mapping count (tests/bench/jitcount.c) and the library it maps,
# for the console list "jitlimit" (rootfs/lists/console-jitlimit.txt): how
# many JIT mappings RO lets gx make after a kaiHEN update (ADR 0027). It
# opens /lib/libjitprobe.so, which is /usr/lib's here (merged /usr).
gcc -O2 -shared -fPIC -Wl,-soname,libjitprobe.so -Wl,--build-id=none \
	"$ROOT/tests/bench/lib/jitprobe.c" -o "$STAGE/usr/lib/libjitprobe.so"
gcc -O2 -std=gnu11 -Wall -Wextra -Werror -I"$ROOT/guest/shims" -Wl,--build-id=none \
	"$ROOT/tests/bench/jitcount.c" -L"$STAGE/usr/lib" -lnx2host \
	-o "$STAGE/opt/Toontown-Rewritten-NX/tests/jitcount"
# Every file of the pinned launcher except its text menu's start, as it is
# (rule 3: the tree is the submodule's, byte for byte).
for f in launcher.py patcher.py encrypt.py helper.py main.py LICENSE requirements.txt; do
	cp "$ROOT/third_party/Simple-TTR-Launcher/$f" "$STAGE/opt/Toontown-Rewritten-NX/launcher/"
done
# The pin, not git: this script runs as root over a checkout that is not
# root's (CI), and git refuses such a repository ("dubious ownership"). The
# guard rails check the pin against the submodule's commit.
cp "$ROOT/third_party/launcher.pin" "$STAGE/opt/Toontown-Rewritten-NX/launcher/COMMIT"
# Our adapter is on every guest interpreter's path, and its runtime policy
# (nx2_runtime: no processes, C7) is set up at start by sitecustomize.
echo /opt/Toontown-Rewritten-NX/adapter >"$STAGE$SITE/Toontown-Rewritten-NX.pth"
cp "$ROOT/guest/adapter/sitecustomize.py" "$STAGE$SITE/sitecustomize.py"

# ---------- Box64 (Phase 7) ----------
step "Box64 (recompiler on staged JIT, box64/patches) and the x86-64 tests"
B64=$ROOT/box64/build
X86=$ROOT/build/x86_64
[ -x "$B64/gx/box64" ] || { echo "rootfs: no $B64/gx/box64 (make box64-gx)" >&2; exit 1; }
[ -e "$X86/.stamp" ] || { echo "rootfs: no x86-64 tests in $X86 (make x86-tests)" >&2; exit 1; }
mkdir -p "$STAGE/usr/bin" "$STAGE/usr/lib/box64-x86_64-linux-gnu" "$STAGE/usr/share/doc/box64" \
	"$STAGE/opt/Toontown-Rewritten-NX/tests/x86_64"
# Without its debugging sections and symbol table (the build's own copy
# keeps them, for reading the bench's fault reports); its dynamic symbols,
# which it looks itself up by, stay. The same bytes from the same build.
strip --strip-all -o "$STAGE/usr/bin/box64" "$B64/gx/box64"
cp "$ROOT/box64/box64rc" "$STAGE/etc/box64.box64rc"
# The interpreter profile (Phase 10): the same settings, the recompiler off
# in every section. BOX64_RCFILE names it.
sed 's/^BOX64_DYNAREC=1$/BOX64_DYNAREC=0/' "$ROOT/box64/box64rc" >"$STAGE/etc/box64-interpreter.box64rc"
grep -q '^BOX64_DYNAREC=1' "$STAGE/etc/box64-interpreter.box64rc" &&
	{ echo "rootfs: the interpreter profile still turns the recompiler on" >&2; exit 1; }
# Only the x86-64 libraries Box64 emulates that a program of ours needs:
# libstdc++ and libgcc_s (its bundled GCC 14 builds, x64lib/ at v0.4.4).
# Its old libssl, libcrypto, libpng12 and libunwind are left out.
for l in libstdc++.so.6 libgcc_s.so.1; do
	cp "$B64/stage/usr/lib/box64-x86_64-linux-gnu/$l" "$STAGE/usr/lib/box64-x86_64-linux-gnu/$l"
done
cp "$ROOT/third_party/box64/LICENSE" "$STAGE/usr/share/doc/box64/copyright"
{
	"$B64/gx/box64" --version | head -1
	echo "patches (box64/patches):"
	for p in "$ROOT"/box64/patches/*.patch; do echo "  ${p##*/}"; done
	echo "x86-64 libraries in /usr/lib/box64-x86_64-linux-gnu: libstdc++.so.6 and libgcc_s.so.1"
	echo "from Box64's x64lib/ (GCC 14 runtime: GPL-3.0-or-later WITH GCC-exception-3.1;"
	echo "the exception's text: /usr/share/doc/libgcc-s1/copyright)."
} >"$STAGE/usr/share/doc/box64/VERSION"
# Modes set here: CI hands the programs over as an artifact, which keeps none.
install -m 0755 "$X86"/* "$STAGE/opt/Toontown-Rewritten-NX/tests/x86_64/"
cp "$ROOT/tests/guest/x86_64/lists/console.txt" "$STAGE/etc/console-x86_64.txt"

# ---------- display, audio and input (Phase 8) ----------
step "the X11, GLX/GL and ALSA shims (guest/shims), OpenAL Soft's settings, the display tests"
# Our libraries in place of the X11, GL and ALSA ones Box64 wraps (ADRs
# 0015-0017). Debian's libasound2 (brought by OpenAL Soft's libsndio7.0)
# goes: the shim is libasound.so.2.
SHIMS=$(mktemp -d)
"$ROOT/guest/shims/build.sh" "$SHIMS" >"$OUT/shims.log"
rm -f "$STAGE"/usr/lib/aarch64-linux-gnu/libasound.so.2*
cp -P "$SHIMS"/usr/lib/aarch64-linux-gnu/* "$STAGE/usr/lib/aarch64-linux-gnu/"
rm -rf "$SHIMS"
mkdir -p "$STAGE/etc/openal" "$STAGE/opt/Toontown-Rewritten-NX/tests/x86_64/display"
cp "$ROOT/guest/shims/alsa/alsoft.conf" "$STAGE/etc/openal/alsoft.conf"
cp "$ROOT"/tests/guest/x86_64/display/*.script "$ROOT"/tests/guest/x86_64/display/*.expect \
	"$STAGE/opt/Toontown-Rewritten-NX/tests/x86_64/display/"
cp "$ROOT/tests/guest/x86_64/lists/console-display.txt" "$STAGE/etc/console-display.txt"
cp "$ROOT/tests/guest/x86_64/lists/bench-display.txt" "$STAGE/etc/bench-display.txt"

# ---------- /etc and mount points ----------
step "/etc, mount points, test lists"
# gx and the hosts mount proc, sysfs and tmpfs on these, and the SD card's
# folders under /mnt; the root is read-only, so they must be in the image.
mkdir -p "$STAGE"/{proc,sys,dev,tmp,run,root,mnt}
rm -rf "${STAGE:?}"/dev/* "${STAGE:?}"/proc/*
echo "127.0.0.1 localhost" >"$STAGE/etc/hosts"
echo "hosts: files dns" >"$STAGE/etc/nsswitch.conf"
# The NAT's resolver (gx nat.h NAT_DNS): it forwards to the DNS servers of
# the console's network settings (nifm, runtime/host/nx.c) or the bench
# container's, so the file never needs rewriting (ADR 0011).
# single-request: glibc asks for A and AAAA together on one socket, and the
# NAT keeps one question per socket, so the second answer was dropped and
# every lookup of both families waited out the 5 s timeout. One after the
# other, both are answered.
printf 'nameserver 10.0.2.3\noptions single-request\n' >"$STAGE/etc/resolv.conf"
printf 'root:x:0:0:root:/mnt/data/home:/bin/false\n' >"$STAGE/etc/passwd"
printf 'root:x:0:\n' >"$STAGE/etc/group"
echo Toontown-Rewritten-NX >"$STAGE/etc/hostname"
# The console runs Phase 9's list (the login UI, then the game); Phase 6's
# (the fake API, the stub engine) is console-gui.txt and Phase 5's scripted
# flow console-flow.txt. The bench runs Phase 4's Python tests (bench.txt)
# and the rehearsal of the scripted flow with the console's C driver
# (bench-drive.txt).
cp "$ROOT/rootfs/lists/console.txt" "$STAGE/etc/console.txt"
cp "$ROOT/rootfs/lists/console.txt" "$STAGE/etc/console-play.txt"
cp "$ROOT/tests/gui/lists/console.txt" "$STAGE/etc/console-gui.txt"
cp "$ROOT/tests/adapter/lists/console.txt" "$STAGE/etc/console-flow.txt"
cp "$ROOT/rootfs/lists/console-jitlimit.txt" "$STAGE/etc/console-jitlimit.txt"
cp "$ROOT/tests/adapter/lists/bench-drive.txt" "$ROOT/tests/guest/python/lists/bench.txt" "$STAGE/etc/"
# No machine id: nothing in the guest reads one.
rm -f "$STAGE/etc/machine-id"

# ---------- bytecode ----------
step "bytecode (unchecked-hash: the image is read-only and never stale)"
# -S: no site, so no module being compiled is loaded in the compiler too
# (marshal writes an object it holds more than once differently).
in_root $PY -S -m compileall -q --invalidation-mode unchecked-hash \
	/opt/python/lib/python3.12 /opt/Toontown-Rewritten-NX >"$OUT/compileall.log" 2>&1 ||
	{ cat "$OUT/compileall.log" >&2; exit 1; }

# ---------- checks ----------
step "checks: every installed package is in the lock"
cp "$ROOT/rootfs/check_installed.py" "$ROOT/rootfs/requirements.lock" "$STAGE/tmp/"
in_root $PY -I -B /tmp/check_installed.py /tmp/requirements.lock >"$OUT/python-packages.txt" ||
	{ cat "$OUT/python-packages.txt" >&2; exit 1; }
rm -f "$STAGE/tmp/check_installed.py" "$STAGE/tmp/requirements.lock"
cp "$ROOT/rootfs/requirements.lock" "$OUT/requirements.lock"
if ! cmp -s "$OUT/debian-packages.lock" "$ROOT/rootfs/debian-packages.lock"; then
	if [ "${UPDATE_LOCK:-}" = 1 ]; then
		cp "$OUT/debian-packages.lock" "$ROOT/rootfs/debian-packages.lock"
		echo "rootfs: rootfs/debian-packages.lock updated"
	else
		echo "rootfs: the Debian packages differ from rootfs/debian-packages.lock:" >&2
		diff "$ROOT/rootfs/debian-packages.lock" "$OUT/debian-packages.lock" >&2 || true
		echo "rootfs: (UPDATE_LOCK=1 make rootfs to accept)" >&2
		exit 1
	fi
fi

# ---------- the image ----------
step "rootfs.ext4"
"$ROOT/tools/mkext4.sh" "$STAGE" "$OUT/rootfs.ext4" "$FS_LABEL" "$FS_UUID" "$FS_HASH_SEED" \
	"$SOURCE_DATE_EPOCH" "$OUT/files.txt"
size=$(stat -c %s "$OUT/rootfs.ext4")
used=$(du -sk --apparent-size "$STAGE" | cut -f1)
{
	echo "image: $size bytes ($((size >> 20)) MiB), files $((used >> 10)) MiB"
	for d in opt/python/lib/python3.12 opt/python/lib/python3.12/site-packages opt/python/bin usr/lib usr/share opt/Toontown-Rewritten-NX usr/bin/box64 usr/lib/box64-x86_64-linux-gnu opt/Toontown-Rewritten-NX/tests/x86_64; do
		printf '  %-42s %6s KiB\n' "/$d" "$(du -sk --apparent-size "$STAGE/$d" | cut -f1)"
	done
	echo "sha256: $(sha256sum "$OUT/rootfs.ext4" | cut -d' ' -f1)"
} | tee "$OUT/size.txt"
[ "$size" -lt $((300 << 20)) ] || { echo "rootfs: over the 300 MB budget" >&2; exit 1; }
rm -rf "$STAGE"
