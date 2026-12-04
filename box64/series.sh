#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Box64 as this project builds it: the pinned submodule (third_party/box64,
# v0.4.4) plus the patch series in box64/patches/ (CLAUDE.md: changes to
# upstream code are a patch series with a reason each).
#
#   box64/series.sh apply  <dir>   fresh copy of the pinned tree in <dir> with
#                                  every patch applied, as a git repository
#                                  with one commit per patch
#   box64/series.sh export <dir>   writes the commits after "upstream" in
#                                  <dir> back to box64/patches/
#   box64/series.sh check          applies the series to a scratch copy of the
#                                  pinned tag and fails if a patch does not
#                                  apply cleanly or lacks its Why/Upstream lines
#
# Each patch's message has a "Why:" paragraph and an "Upstream:" line saying
# whether it could be offered to ptitSeb/box64 as it is.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
UPSTREAM="$ROOT/third_party/box64"
PATCHES="$HERE/patches"
PIN=2f130fab1d6e1a4ee8a71dc60cfdfcc839ad192a # v0.4.4, docs/upstream-notes.md

git_q() { git -C "$1" -c user.name=series -c user.email=series@invalid "${@:2}"; }

apply() {
	local dir=$1
	rm -rf "$dir"
	mkdir -p "$dir"
	# The tree at the pin, not the checkout: a build in the submodule leaves
	# ignored files (git_head.h) that must not reach the copy.
	git -c safe.directory='*' -C "$UPSTREAM" archive "$PIN" | tar -x -C "$dir"
	git -C "$dir" init -q
	git_q "$dir" add -A
	git_q "$dir" commit -q -m upstream --date=@0
	shopt -s nullglob
	for p in "$PATCHES"/*.patch; do
		grep -q '^Why:' "$p" || { echo "series: $(basename "$p") has no Why: paragraph" >&2; exit 1; }
		grep -q '^Upstream:' "$p" || { echo "series: $(basename "$p") has no Upstream: line" >&2; exit 1; }
		# --keep-cr: some upstream files have CRLF line ends (dynarec_arm64_0f.c)
		git_q "$dir" am -q --keep-cr --committer-date-is-author-date "$p" ||
			{ echo "series: $(basename "$p") does not apply" >&2; git -C "$dir" am --abort || true; exit 1; }
	done
	git -C "$dir" log --oneline | sed 's/^/series: /'
}

case ${1:-} in
apply) apply "${2:?dir}" ;;
export)
	dir=${2:?dir}
	base=$(git -C "$dir" rev-list --max-parents=0 HEAD)
	rm -f "$PATCHES"/*.patch
	mkdir -p "$PATCHES"
	git -C "$dir" format-patch -q --no-signature --zero-commit --no-numbered \
		-o "$PATCHES" "$base"..HEAD
	ls "$PATCHES"
	;;
check)
	tmp=$(mktemp -d)
	trap 'rm -rf "$tmp"' EXIT
	apply "$tmp/src" >/dev/null
	echo "series: $(find "$PATCHES" -name '*.patch' | wc -l | tr -d ' ') patches apply cleanly to v0.4.4"
	;;
*) echo "usage: box64/series.sh apply <dir> | export <dir> | check" >&2; exit 2 ;;
esac
