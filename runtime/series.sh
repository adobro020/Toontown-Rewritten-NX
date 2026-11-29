#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The gx core as this project builds it: Chromium NX's files at the pinned
# submodule commit, plus the patch series in runtime/patches/ (ADR 0008).
#
#   runtime/series.sh apply  <dir>   fresh copy of the upstream files in <dir>
#                                    with every patch applied, as a git
#                                    repository with one commit per patch
#   runtime/series.sh export <dir>   writes the commits after "upstream" in
#                                    <dir> back to runtime/patches/
#   runtime/series.sh check          applies the series to a scratch copy and
#                                    fails if any patch does not apply cleanly
#
# Edit in <dir>, commit one change per patch (subject + a "Why:" paragraph),
# then export. The upstream files are listed in runtime/upstream-files.txt;
# only those are copied, so the browser (Wayland, overlay, CDP, video,
# launcher, updater) never enters the build.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
UPSTREAM="$ROOT/third_party/chromium-nx"
PATCHES="$HERE/patches"

copy_upstream() {
	local dir=$1
	rm -rf "$dir"
	mkdir -p "$dir"
	while read -r f; do
		case $f in '' | '#'*) continue ;; esac
		mkdir -p "$dir/$(dirname "$f")"
		cp "$UPSTREAM/$f" "$dir/$f"
	done <"$HERE/upstream-files.txt"
}

git_q() { git -C "$1" -c user.name=series -c user.email=series@invalid "${@:2}"; }

apply() {
	local dir=$1
	copy_upstream "$dir"
	git -C "$dir" init -q
	git_q "$dir" add -A
	git_q "$dir" commit -q -m upstream --date=@0
	shopt -s nullglob
	for p in "$PATCHES"/*.patch; do
		git_q "$dir" am -q --committer-date-is-author-date "$p" ||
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
	echo "series: $(find "$PATCHES" -name '*.patch' | wc -l | tr -d ' ') patches apply cleanly"
	;;
*) echo "usage: runtime/series.sh apply <dir> | export <dir> | check" >&2; exit 2 ;;
esac
