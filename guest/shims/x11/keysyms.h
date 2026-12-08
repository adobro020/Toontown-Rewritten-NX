// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the X key symbols this project knows by name, with
// the key (evdev code + 8, as Xorg's evdev keymap numbers them) of a US
// keyboard that types them, and the symbol with Shift. Shared by the X11 shim
// (XStringToKeysym, XKeysymToString, the keyboard map) and the host's input
// service (the controller profile names keys: ADR 0017). Values from the X
// Window System protocol's keysym encoding (X11/keysymdef.h).
//
// NX2_KEY(name, keysym, keycode, shifted keysym or 0)
#ifndef NX2_KEY
#error define NX2_KEY before including keysyms.h
#endif
NX2_KEY("Escape", 0xff1b, 9, 0)
NX2_KEY("1", 0x31, 10, 0x21) NX2_KEY("2", 0x32, 11, 0x40) NX2_KEY("3", 0x33, 12, 0x23)
NX2_KEY("4", 0x34, 13, 0x24) NX2_KEY("5", 0x35, 14, 0x25) NX2_KEY("6", 0x36, 15, 0x5e)
NX2_KEY("7", 0x37, 16, 0x26) NX2_KEY("8", 0x38, 17, 0x2a) NX2_KEY("9", 0x39, 18, 0x28)
NX2_KEY("0", 0x30, 19, 0x29) NX2_KEY("minus", 0x2d, 20, 0x5f) NX2_KEY("equal", 0x3d, 21, 0x2b)
NX2_KEY("BackSpace", 0xff08, 22, 0) NX2_KEY("Tab", 0xff09, 23, 0)
NX2_KEY("q", 0x71, 24, 0x51) NX2_KEY("w", 0x77, 25, 0x57) NX2_KEY("e", 0x65, 26, 0x45)
NX2_KEY("r", 0x72, 27, 0x52) NX2_KEY("t", 0x74, 28, 0x54) NX2_KEY("y", 0x79, 29, 0x59)
NX2_KEY("u", 0x75, 30, 0x55) NX2_KEY("i", 0x69, 31, 0x49) NX2_KEY("o", 0x6f, 32, 0x4f)
NX2_KEY("p", 0x70, 33, 0x50) NX2_KEY("bracketleft", 0x5b, 34, 0x7b) NX2_KEY("bracketright", 0x5d, 35, 0x7d)
NX2_KEY("Return", 0xff0d, 36, 0) NX2_KEY("Control_L", 0xffe3, 37, 0)
NX2_KEY("a", 0x61, 38, 0x41) NX2_KEY("s", 0x73, 39, 0x53) NX2_KEY("d", 0x64, 40, 0x44)
NX2_KEY("f", 0x66, 41, 0x46) NX2_KEY("g", 0x67, 42, 0x47) NX2_KEY("h", 0x68, 43, 0x48)
NX2_KEY("j", 0x6a, 44, 0x4a) NX2_KEY("k", 0x6b, 45, 0x4b) NX2_KEY("l", 0x6c, 46, 0x4c)
NX2_KEY("semicolon", 0x3b, 47, 0x3a) NX2_KEY("apostrophe", 0x27, 48, 0x22) NX2_KEY("grave", 0x60, 49, 0x7e)
NX2_KEY("Shift_L", 0xffe1, 50, 0) NX2_KEY("backslash", 0x5c, 51, 0x7c)
NX2_KEY("z", 0x7a, 52, 0x5a) NX2_KEY("x", 0x78, 53, 0x58) NX2_KEY("c", 0x63, 54, 0x43)
NX2_KEY("v", 0x76, 55, 0x56) NX2_KEY("b", 0x62, 56, 0x42) NX2_KEY("n", 0x6e, 57, 0x4e)
NX2_KEY("m", 0x6d, 58, 0x4d) NX2_KEY("comma", 0x2c, 59, 0x3c) NX2_KEY("period", 0x2e, 60, 0x3e)
NX2_KEY("slash", 0x2f, 61, 0x3f) NX2_KEY("Shift_R", 0xffe2, 62, 0) NX2_KEY("KP_Multiply", 0xffaa, 63, 0)
NX2_KEY("Alt_L", 0xffe9, 64, 0) NX2_KEY("space", 0x20, 65, 0) NX2_KEY("Caps_Lock", 0xffe5, 66, 0)
NX2_KEY("F1", 0xffbe, 67, 0) NX2_KEY("F2", 0xffbf, 68, 0) NX2_KEY("F3", 0xffc0, 69, 0)
NX2_KEY("F4", 0xffc1, 70, 0) NX2_KEY("F5", 0xffc2, 71, 0) NX2_KEY("F6", 0xffc3, 72, 0)
NX2_KEY("F7", 0xffc4, 73, 0) NX2_KEY("F8", 0xffc5, 74, 0) NX2_KEY("F9", 0xffc6, 75, 0)
NX2_KEY("F10", 0xffc7, 76, 0) NX2_KEY("Num_Lock", 0xff7f, 77, 0) NX2_KEY("Scroll_Lock", 0xff14, 78, 0)
NX2_KEY("KP_7", 0xffb7, 79, 0) NX2_KEY("KP_8", 0xffb8, 80, 0) NX2_KEY("KP_9", 0xffb9, 81, 0)
NX2_KEY("KP_Subtract", 0xffad, 82, 0) NX2_KEY("KP_4", 0xffb4, 83, 0) NX2_KEY("KP_5", 0xffb5, 84, 0)
NX2_KEY("KP_6", 0xffb6, 85, 0) NX2_KEY("KP_Add", 0xffab, 86, 0) NX2_KEY("KP_1", 0xffb1, 87, 0)
NX2_KEY("KP_2", 0xffb2, 88, 0) NX2_KEY("KP_3", 0xffb3, 89, 0) NX2_KEY("KP_0", 0xffb0, 90, 0)
NX2_KEY("KP_Decimal", 0xffae, 91, 0) NX2_KEY("F11", 0xffc8, 95, 0) NX2_KEY("F12", 0xffc9, 96, 0)
NX2_KEY("KP_Enter", 0xff8d, 104, 0) NX2_KEY("Control_R", 0xffe4, 105, 0) NX2_KEY("KP_Divide", 0xffaf, 106, 0)
NX2_KEY("Print", 0xff61, 107, 0) NX2_KEY("Alt_R", 0xffea, 108, 0) NX2_KEY("Home", 0xff50, 110, 0)
NX2_KEY("Up", 0xff52, 111, 0) NX2_KEY("Prior", 0xff55, 112, 0) NX2_KEY("Left", 0xff51, 113, 0)
NX2_KEY("Right", 0xff53, 114, 0) NX2_KEY("End", 0xff57, 115, 0) NX2_KEY("Down", 0xff54, 116, 0)
NX2_KEY("Next", 0xff56, 117, 0) NX2_KEY("Insert", 0xff63, 118, 0) NX2_KEY("Delete", 0xffff, 119, 0)
NX2_KEY("Pause", 0xff13, 127, 0) NX2_KEY("Super_L", 0xffeb, 133, 0) NX2_KEY("Super_R", 0xffec, 134, 0)
NX2_KEY("Menu", 0xff67, 135, 0)
