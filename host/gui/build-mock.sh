#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds the login UI's Mac mock (and the CI copy of it) with the host
# compiler (ADR 0013):
#   build-mock.sh OUT          OUT/gui-scenario, the headless test runner
#   build-mock.sh OUT sdl      and OUT/Toontown-Rewritten-NX-gui, the window (SDL2)
# CC, SAN=1 (AddressSanitizer + UndefinedBehaviorSanitizer) from the
# environment. Same flags as the console's build where pixels are decided:
# -ffp-contract=off, so golden images compare across compilers.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
GUI=$ROOT/host/gui
OUT=${1:?usage: build-mock.sh OUT [sdl]}
WANT_SDL=${2:-}
CC=${CC:-cc}
mkdir -p "$OUT/obj"
FLAGS=(-std=c11 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -O2 -g -ffp-contract=off
	-I"$GUI" -I"$ROOT/host/platform")
OURS=(-Wall -Wextra -Werror -Wno-unused-parameter)
if [ "${SAN:-}" = 1 ]; then
	FLAGS+=("-fsanitize=address,undefined" -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi

python3 "$GUI/tools/embed.py" "$OUT/obj/font_data.c" \
	tk_font_regular="$GUI/assets/fonts/AtkinsonHyperlegible-Regular.ttf" \
	tk_font_bold="$GUI/assets/fonts/AtkinsonHyperlegible-Bold.ttf"

objs=()
cc_one() {   # cc_one <source> [flags...]
	local o
	o="$OUT/obj/$(basename "${1%.c}").o"
	"$CC" "${FLAGS[@]}" "${@:2}" -c "$1" -o "$o"
	objs+=("$o")
}
for f in gq.c json.c tk_canvas.c tk_text.c tk_widgets.c tk_qr.c tk_png.c ui.c ui_screens.c ui_art.c frametime.c; do
	cc_one "$GUI/$f" "${OURS[@]}"
done
cc_one "$ROOT/host/platform/log.c" "${OURS[@]}"
# Vendored code as upstream wrote it: its own warnings are not ours to fix.
cc_one "$GUI/tk_stb.c" -w -DTK_WITH_PNG
cc_one "$GUI/third_party/qrcodegen/qrcodegen.c" -w -std=c99
cc_one "$OUT/obj/font_data.c" -w
core=("${objs[@]}")

"$CC" "${FLAGS[@]}" "${OURS[@]}" -c "$GUI/mock/scenario.c" -o "$OUT/obj/scenario.o"
"$CC" "${FLAGS[@]}" -o "$OUT/gui-scenario" "${core[@]}" "$OUT/obj/scenario.o" -lm -lpthread
echo "build-mock: $OUT/gui-scenario"

if [ "$WANT_SDL" = sdl ]; then
	command -v sdl2-config >/dev/null || { echo "build-mock: no sdl2-config (brew install sdl2)" >&2; exit 1; }
	# shellcheck disable=SC2046
	"$CC" "${FLAGS[@]}" "${OURS[@]}" $(sdl2-config --cflags) -c "$GUI/mock/mac_sdl.c" -o "$OUT/obj/mac_sdl.o"
	# shellcheck disable=SC2046
	"$CC" "${FLAGS[@]}" -o "$OUT/Toontown-Rewritten-NX-gui" "${core[@]}" "$OUT/obj/mac_sdl.o" $(sdl2-config --libs) -lm -lpthread
	echo "build-mock: $OUT/Toontown-Rewritten-NX-gui"
fi
