// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the implementations of the vendored single-file
// libraries, compiled apart with upstream's code as it is (warnings off for
// this unit only). stb_truetype: public domain / MIT (third_party/stb/LICENSE).
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb/stb_truetype.h"
#ifdef TK_WITH_PNG
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb/stb_image_write.h"
#endif
