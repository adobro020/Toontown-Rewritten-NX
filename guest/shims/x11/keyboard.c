// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the keyboard of the guest's libX11.so.6: a US
// keyboard as Xorg's evdev keymap numbers it (keysyms.h), two symbols per key
// (plain, with Shift), and spare keys (200-254) given on the fly to symbols
// no key types (text from the software keyboard: é, ü, ...). Lookups as Xlib
// does them: XLookupString (Latin-1), Xutf8LookupString, XwcLookupString.
// The input method is a placeholder that takes no events (no composing).
#include "x11int.h"
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MIN_KEY 8
#define MAX_KEY 255
#define SPARE_FIRST 200
#define SPARE_LAST 254

static KeySym keymap[MAX_KEY + 1][2];
static const char *keyname[MAX_KEY + 1];
static int spare_next = SPARE_FIRST;
static int ready;

void nx2x_keyboard_init(void)
{
	static const struct {
		const char *name;
		unsigned long sym, shifted;
		int code;
	} keys[] = {
#define NX2_KEY(n, sym, code, shifted) { n, sym, shifted, code },
#include "keysyms.h"
#undef NX2_KEY
	};

	LOCK();
	if (!ready) {
		for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
			keymap[keys[i].code][0] = keys[i].sym;
			keymap[keys[i].code][1] = keys[i].shifted ? keys[i].shifted : keys[i].sym;
			keyname[keys[i].code] = keys[i].name;
		}
		ready = 1;
	}
	UNLOCK();
}

KeyCode nx2x_keycode_for(KeySym sym, int *shift)
{
	KeyCode found = 0;

	*shift = 0;
	if (!sym)
		return 0;
	LOCK();
	for (int k = MIN_KEY; k <= MAX_KEY && !found; k++)
		if (keymap[k][0] == sym)
			found = (KeyCode)k;
	for (int k = MIN_KEY; k <= MAX_KEY && !found; k++)
		if (keymap[k][1] == sym) {
			found = (KeyCode)k;
			*shift = 1;
		}
	if (!found) {
		// A spare key for it, reused round when they run out.
		found = (KeyCode)spare_next;
		keymap[found][0] = keymap[found][1] = sym;
		keyname[found] = NULL;
		spare_next = spare_next == SPARE_LAST ? SPARE_FIRST : spare_next + 1;
	}
	UNLOCK();
	return found;
}

unsigned nx2x_modifier_of(KeyCode code)
{
	switch (keymap[code][0]) {
	case XK_Shift_L:
	case XK_Shift_R: return ShiftMask;
	case XK_Control_L:
	case XK_Control_R: return ControlMask;
	case XK_Alt_L:
	case XK_Alt_R: return Mod1Mask;
	case XK_Super_L:
	case XK_Super_R: return Mod4Mask;
	default: return 0;
	}
}

EXPORT int XDisplayKeycodes(Display *dpy, int *min, int *max)
{
	(void)dpy;
	*min = MIN_KEY;
	*max = MAX_KEY;
	return 1;
}

static KeySym keysym_at(KeyCode code, int index)
{
	nx2x_keyboard_init();
	return index == 0 || index == 1 ? keymap[code][index] : NoSymbol;
}

EXPORT KeySym XKeycodeToKeysym(Display *dpy, KeyCode code, int index)
{
	(void)dpy;
	return keysym_at(code, index);
}

EXPORT KeySym XkbKeycodeToKeysym(Display *dpy, KeyCode code, int group, int level)
{
	(void)dpy;
	nx2x_keyboard_init();
	return group == 0 && (level == 0 || level == 1) ? keymap[code][level] : NoSymbol;
}

EXPORT KeyCode XKeysymToKeycode(Display *dpy, KeySym sym)
{
	(void)dpy;
	nx2x_keyboard_init();
	for (int k = MIN_KEY; k <= MAX_KEY; k++)
		if (sym && (keymap[k][0] == sym || keymap[k][1] == sym))
			return (KeyCode)k;
	return 0;
}

EXPORT KeySym XLookupKeysym(XKeyEvent *ev, int index)
{
	return keysym_at((KeyCode)ev->keycode, index);
}

EXPORT int XRefreshKeyboardMapping(XMappingEvent *ev)
{
	(void)ev;
	return 1;
}

EXPORT XModifierKeymap *XGetModifierMapping(Display *dpy)
{
	// Shift, Lock, Control, Mod1 (Alt), Mod2 (Num Lock), Mod3, Mod4
	// (Super), Mod5: two keys each at most.
	static const KeyCode mods[8][2] = { { 50, 62 }, { 66, 0 }, { 37, 105 }, { 64, 108 },
					    { 77, 0 }, { 0, 0 }, { 133, 134 }, { 0, 0 } };
	XModifierKeymap *m = malloc(sizeof(*m));

	(void)dpy;
	if (!m)
		return NULL;
	m->max_keypermod = 2;
	m->modifiermap = malloc(16);
	if (!m->modifiermap) {
		free(m);
		return NULL;
	}
	memcpy(m->modifiermap, mods, 16);
	return m;
}

EXPORT int XFreeModifiermap(XModifierKeymap *m)
{
	if (m) {
		free(m->modifiermap);
		free(m);
	}
	return 1;
}

// ---- names ----
static const char *const latin1_names[0x7f - 0x20] = {
	"space", "exclam", "quotedbl", "numbersign", "dollar", "percent", "ampersand", "apostrophe",
	"parenleft", "parenright", "asterisk", "plus", "comma", "minus", "period", "slash",
	"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "colon", "semicolon", "less", "equal", "greater",
	"question", "at", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q",
	"R", "S", "T", "U", "V", "W", "X", "Y", "Z", "bracketleft", "backslash", "bracketright", "asciicircum",
	"underscore", "grave", "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o", "p",
	"q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "braceleft", "bar", "braceright", "asciitilde",
};

// Latin-1's upper half, 0xa0-0xff (X11/keysymdef.h).
static const char *const latin1_high[0x60] = {
	"nobreakspace", "exclamdown", "cent", "sterling", "currency", "yen", "brokenbar", "section",
	"diaeresis", "copyright", "ordfeminine", "guillemotleft", "notsign", "hyphen", "registered", "macron",
	"degree", "plusminus", "twosuperior", "threesuperior", "acute", "mu", "paragraph", "periodcentered",
	"cedilla", "onesuperior", "masculine", "guillemotright", "onequarter", "onehalf", "threequarters",
	"questiondown", "Agrave", "Aacute", "Acircumflex", "Atilde", "Adiaeresis", "Aring", "AE", "Ccedilla",
	"Egrave", "Eacute", "Ecircumflex", "Ediaeresis", "Igrave", "Iacute", "Icircumflex", "Idiaeresis",
	"ETH", "Ntilde", "Ograve", "Oacute", "Ocircumflex", "Otilde", "Odiaeresis", "multiply", "Oslash",
	"Ugrave", "Uacute", "Ucircumflex", "Udiaeresis", "Yacute", "THORN", "ssharp", "agrave", "aacute",
	"acircumflex", "atilde", "adiaeresis", "aring", "ae", "ccedilla", "egrave", "eacute", "ecircumflex",
	"ediaeresis", "igrave", "iacute", "icircumflex", "idiaeresis", "eth", "ntilde", "ograve", "oacute",
	"ocircumflex", "otilde", "odiaeresis", "division", "oslash", "ugrave", "uacute", "ucircumflex",
	"udiaeresis", "yacute", "thorn", "ydiaeresis",
};

EXPORT char *XKeysymToString(KeySym sym)
{
	static __thread char unicode[16];

	nx2x_keyboard_init();
	if (sym >= 0x20 && sym < 0x7f)
		return (char *)latin1_names[sym - 0x20];
	if (sym >= 0xa0 && sym <= 0xff)
		return (char *)latin1_high[sym - 0xa0];
	for (int k = MIN_KEY; k <= MAX_KEY; k++)
		if (keymap[k][0] == sym && keyname[k])
			return (char *)keyname[k];
	if ((sym & 0xff000000) == 0x01000000) {
		snprintf(unicode, sizeof(unicode), "U%04lX", sym & 0xffffff);
		return unicode;
	}
	return NULL;
}

EXPORT KeySym XStringToKeysym(const char *s)
{
	nx2x_keyboard_init();
	if (!s)
		return NoSymbol;
	for (int i = 0; i < 0x7f - 0x20; i++)
		if (!strcmp(latin1_names[i], s))
			return (KeySym)(0x20 + i);
	for (int i = 0; i < 0x60; i++)
		if (!strcmp(latin1_high[i], s))
			return (KeySym)(0xa0 + i);
	for (int k = MIN_KEY; k <= MAX_KEY; k++)
		if (keyname[k] && !strcmp(keyname[k], s))
			return keymap[k][0];
	if (s[0] == 'U' && s[1]) {
		char *end;
		unsigned long cp = strtoul(s + 1, &end, 16);

		if (!*end && cp)
			return cp < 0x100 ? cp : 0x01000000 | cp;
	}
	return NoSymbol;
}

// ---- lookups ----
static KeySym sym_of(XKeyEvent *ev)
{
	return keysym_at((KeyCode)ev->keycode, (ev->state & ShiftMask) ? 1 : 0);
}

// The Unicode code point a keysym types, or 0.
static unsigned long code_point(KeySym sym, unsigned state)
{
	if (sym >= 0x20 && sym <= 0xff && sym != 0x7f) {
		if ((state & ControlMask) && sym >= '@' && sym <= '~')
			return sym & 0x1f;   // Ctrl+letter, as X types it
		return sym;
	}
	if ((sym & 0xff000000) == 0x01000000)
		return sym & 0xffffff;
	switch (sym) {
	case XK_Return:
	case XK_KP_Enter: return '\r';
	case XK_BackSpace: return '\b';
	case XK_Tab: return '\t';
	case XK_Escape: return 0x1b;
	case XK_Delete: return 0x7f;
	default:
		if (sym >= XK_KP_0 && sym <= XK_KP_9)
			return '0' + (sym - XK_KP_0);
		return 0;
	}
}

static int utf8(unsigned long cp, char *out)
{
	if (cp < 0x80) {
		out[0] = (char)cp;
		return 1;
	}
	if (cp < 0x800) {
		out[0] = (char)(0xc0 | (cp >> 6));
		out[1] = (char)(0x80 | (cp & 0x3f));
		return 2;
	}
	if (cp < 0x10000) {
		out[0] = (char)(0xe0 | (cp >> 12));
		out[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
		out[2] = (char)(0x80 | (cp & 0x3f));
		return 3;
	}
	out[0] = (char)(0xf0 | (cp >> 18));
	out[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
	out[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
	out[3] = (char)(0x80 | (cp & 0x3f));
	return 4;
}

EXPORT int XLookupString(XKeyEvent *ev, char *buf, int len, KeySym *sym_out, XComposeStatus *status)
{
	KeySym sym = sym_of(ev);
	unsigned long cp = code_point(sym, ev->state);

	(void)status;
	if (sym_out)
		*sym_out = sym;
	// Latin-1 only, as XLookupString does.
	if (!cp || cp > 0xff || len < 1)
		return 0;
	buf[0] = (char)cp;
	return 1;
}

EXPORT int Xutf8LookupString(XIC ic, XKeyPressedEvent *ev, char *buf, int len, KeySym *sym_out, Status *status)
{
	KeySym sym = sym_of(ev);
	unsigned long cp = ev->type == KeyPress ? code_point(sym, ev->state) : 0;
	char tmp[4];
	int n = cp ? utf8(cp, tmp) : 0;

	(void)ic;
	if (sym_out)
		*sym_out = sym;
	if (n > len) {
		if (status)
			*status = XBufferOverflow;
		return n;
	}
	memcpy(buf, tmp, (size_t)n);
	if (status)
		*status = n ? (sym ? XLookupBoth : XLookupChars) : (sym ? XLookupKeySym : XLookupNone);
	return n;
}

EXPORT int XwcLookupString(XIC ic, XKeyPressedEvent *ev, wchar_t *buf, int len, KeySym *sym_out, Status *status)
{
	KeySym sym = sym_of(ev);
	unsigned long cp = ev->type == KeyPress ? code_point(sym, ev->state) : 0;

	(void)ic;
	if (sym_out)
		*sym_out = sym;
	if (cp && len < 1) {
		if (status)
			*status = XBufferOverflow;
		return 1;
	}
	if (cp)
		buf[0] = (wchar_t)cp;
	if (status)
		*status = cp ? (sym ? XLookupBoth : XLookupChars) : (sym ? XLookupKeySym : XLookupNone);
	return cp ? 1 : 0;
}

EXPORT Bool XkbTranslateKeySym(Display *dpy, KeySym *sym, unsigned mods, char *buf, int len, int *extra)
{
	unsigned long cp = code_point(*sym, mods);
	char tmp[4];
	int n = cp ? utf8(cp, tmp) : 0;

	(void)dpy;
	if (extra)
		*extra = 0;
	if (n > len)
		n = 0;
	memcpy(buf, tmp, (size_t)n);
	if (n < len)
		buf[n] = 0;
	return n > 0;
}

// ---- the input method: present, composes nothing ----
struct _XIM {
	int unused;
};
struct _XIC {
	XIM im;
};

EXPORT XIM XOpenIM(Display *dpy, struct _XrmHashBucketRec *db, char *name, char *cls)
{
	(void)dpy;
	(void)db;
	(void)name;
	(void)cls;
	return calloc(1, sizeof(struct _XIM));
}

EXPORT Status XCloseIM(XIM im)
{
	free(im);
	return 1;
}

// name, value pairs until NULL: XNQueryInputStyle gets one style, "nothing".
EXPORT char *XGetIMValues(XIM im, ...)
{
	va_list ap;
	const char *name;

	(void)im;
	va_start(ap, im);
	while ((name = va_arg(ap, const char *))) {
		void *where = va_arg(ap, void *);

		if (!strcmp(name, XNQueryInputStyle)) {
			XIMStyles *s = malloc(sizeof(*s) + sizeof(XIMStyle));

			if (s) {
				s->count_styles = 1;
				s->supported_styles = (XIMStyle *)(s + 1);
				s->supported_styles[0] = XIMPreeditNothing | XIMStatusNothing;
			}
			*(XIMStyles **)where = s;
		} else {
			va_end(ap);
			return (char *)name;   // the first not understood
		}
	}
	va_end(ap);
	return NULL;
}

EXPORT char *XSetIMValues(XIM im, ...)
{
	(void)im;
	return NULL;
}

EXPORT XIC XCreateIC(XIM im, ...)
{
	struct _XIC *ic = calloc(1, sizeof(*ic));

	if (ic)
		ic->im = im;
	return ic;
}

EXPORT void XDestroyIC(XIC ic)
{
	free(ic);
}

EXPORT char *XGetICValues(XIC ic, ...)
{
	va_list ap;
	const char *name;

	(void)ic;
	va_start(ap, ic);
	while ((name = va_arg(ap, const char *))) {
		void *where = va_arg(ap, void *);

		if (!strcmp(name, XNFilterEvents)) {
			*(unsigned long *)where = 0;
		} else {
			va_end(ap);
			return (char *)name;
		}
	}
	va_end(ap);
	return NULL;
}

EXPORT char *XSetICValues(XIC ic, ...)
{
	(void)ic;
	return NULL;
}

EXPORT void XSetICFocus(XIC ic) { (void)ic; }
EXPORT void XUnsetICFocus(XIC ic) { (void)ic; }

EXPORT XVaNestedList XVaCreateNestedList(int unused, ...)
{
	(void)unused;
	// Only ever handed back to XCreateIC/XSetICValues, which ignore it.
	return calloc(1, sizeof(void *) * 2);
}

EXPORT Bool XRegisterIMInstantiateCallback(Display *dpy, struct _XrmHashBucketRec *db, char *name, char *cls,
					   XIDProc cb, XPointer data)
{
	(void)dpy;
	(void)db;
	(void)name;
	(void)cls;
	(void)cb;
	(void)data;
	return True;   // XOpenIM always works here: never called
}

EXPORT Bool XUnregisterIMInstantiateCallback(Display *dpy, struct _XrmHashBucketRec *db, char *name, char *cls,
					     XIDProc cb, XPointer data)
{
	(void)dpy;
	(void)db;
	(void)name;
	(void)cls;
	(void)cb;
	(void)data;
	return True;
}

EXPORT Bool XSupportsLocale(void) { return True; }
EXPORT char *XSetLocaleModifiers(const char *mods) { (void)mods; return ""; }
