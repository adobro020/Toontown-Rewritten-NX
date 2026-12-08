#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Box64 for gx (Phase 7, recompiler since Phase 10): the pinned tag plus
# box64/patches/, generic ARM64, the recompiler on staged JIT regions,
# position independent, built in docker/bench-arm64
# (make box64-gx). Output under box64/build/ (git-ignored):
#
#   box64/build/src/      the patched tree (box64/series.sh apply)
#   box64/build/gx/       the CMake build; box64/build/gx/box64 is the program
#   box64/build/stage/    `cmake --install` into a staging root: the x86-64
#                         libraries Box64 ships (libstdc++, libgcc_s, ...) and
#                         its rc file, which rootfs/build.sh copies into the image
#
# Options and why (docs/box64-notes.md §1):
#   ARM64=ON          generic ARMv8 target: the console's cores (Cortex-A78C)
#                     need nothing a board profile adds, and no CPU tuning
#                     flags that the bench's Apple cores would run differently
#   ARM_DYNAREC=ON    the ARM64 recompiler (Phase 10); BOX64_DYNAREC=0 at run
#                     time is the interpreter profile, the same binary
#   NX2JIT=ON         its code in the host's staged JIT regions, never in
#                     memory Box64 maps itself (C2; patches 0004-0010,
#                     docs/jit-design.md)
#   NOLOADADDR=ON     no fixed -Ttext-segment: Debian's GCC then links a PIE
#                     (ET_DYN), the only kind gx's loader accepts, and gx
#                     chooses where it goes (its image window)
#   STATICBUILD       not used: marked "not working" upstream, and Box64 must
#                     dlopen the native libraries it wraps through glibc's ld.so
#   RelWithDebInfo    -O2 with symbols: the bench's backtraces name functions
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/build/src
BLD=$HERE/build/gx
STAGE=$HERE/build/stage
STAMP=$HERE/build/SERIES

# The patched tree is a git repository owned by the Mac's user; in the
# container git calls that "dubious ownership" unless told otherwise, and
# same_series would then always say no and export the tree again.
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0='*'

# Rebuild the source tree when the series changes.
shopt -s nullglob
# hash-object needs no repository, but git still looks for one from the
# current folder and stops at a worktree's .git file whose target is not
# mounted in the container ("not a git repository"): run it from /.
want=$(cat "$HERE"/build.sh "$HERE"/series.sh "$HERE"/patches/*.patch | (cd / && git hash-object --stdin))
shopt -u nullglob
same_series() {   # the tree in $SRC is the series (it was just exported from it)
	local tmp base rc=1
	[ -d "$SRC/.git" ] || return 1
	tmp=$(mktemp -d)
	base=$(git -C "$SRC" rev-list --max-parents=0 HEAD)
	# --abbrev=7, as in box64/patches/: by default git sizes the blob ids in
	# the index lines by the repository's object count, which differs
	# between a fresh export and a tree that has been built from.
	git -C "$SRC" format-patch -q --no-signature --zero-commit --no-numbered --abbrev=7 -o "$tmp" "$base"..HEAD
	diff -rq "$tmp" "$HERE/patches" >/dev/null && git -C "$SRC" diff --quiet HEAD && rc=0
	rm -rf "$tmp"
	return $rc
}
if [ "$(cat "$STAMP" 2>/dev/null)" != "$want" ]; then
	if ! same_series; then
		"$HERE"/series.sh apply "$SRC"
	fi
	rm -rf "$BLD"   # the options may have changed too
	echo "$want" >"$STAMP"
fi

# Same source, same bytes (CLAUDE.md rule 9). Box64's CMake asks git for the
# commit in its banner, from the build folder: GIT_DIR points it at the
# patched tree, whose commits have fixed authors and dates, so the banner
# shows the series' head (not this repository's commit, which changes with
# every unrelated edit). Its banner also prints __DATE__/__TIME__, which GCC
# takes from SOURCE_DATE_EPOCH: the pinned tag's commit time.
export GIT_DIR=$SRC/.git
export SOURCE_DATE_EPOCH=1785663119   # v0.4.4 (git log -1 --format=%ct)
if [ ! -f "$BLD/build.ninja" ]; then
	cmake -S "$SRC" -B "$BLD" -G Ninja \
		-D ARM64=ON -D ARM_DYNAREC=ON -D NX2JIT=ON -D NOLOADADDR=ON \
		-D CMAKE_BUILD_TYPE=RelWithDebInfo
fi
cmake --build "$BLD" -j"$(nproc)"
rm -rf "$STAGE"
DESTDIR=$STAGE cmake --install "$BLD" >/dev/null
type=$(readelf -h "$BLD/box64" | sed -n 's/^ *Type: *\([A-Z]*\).*/\1/p')
[ "$type" = DYN ] || { echo "box64/build.sh: box64 is $type, gx loads only DYN (PIE)" >&2; exit 1; }
"$BLD/box64" --version
echo "box64/build.sh: $BLD/box64 (PIE, recompiler on staged JIT regions; BOX64_DYNAREC=0 for the interpreter) and $STAGE ready"
