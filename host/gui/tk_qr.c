// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - QR codes for links (tk.h). There is no browser on
// the console: a link is shown as text and as a code a phone can read.
// Encoder: Nayuki's QR Code generator (MIT, host/gui/third_party/qrcodegen/).
#include "third_party/qrcodegen/qrcodegen.h"
#include "tk.h"

int tk_qr(tk_canvas *c, int x, int y, int size, const char *text)
{
    static uint8_t code[qrcodegen_BUFFER_LEN_MAX], tmp[qrcodegen_BUFFER_LEN_MAX];
    int n, quiet = 4, mod;

    if (!qrcodegen_encodeText(text, tmp, code, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return -1;
    n = qrcodegen_getSize(code);
    mod = size / (n + 2 * quiet);
    if (mod < 1)
        return -1;
    // Always dark on white, whatever the theme: what phone cameras read.
    int side = mod * (n + 2 * quiet);
    tk_fill(c, x, y, side, side, tk_rgb(255, 255, 255));
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++)
            if (qrcodegen_getModule(code, i, j))
                tk_fill(c, x + (quiet + i) * mod, y + (quiet + j) * mod, mod, mod, tk_rgb(0, 0, 0));
    return 0;
}
