// SPDX-License-Identifier: GPL-2.0-only
//
// TTR NX2 (unofficial) - the bench's live view (Phase 9, -V <port>): the
// engine's window, as JPEG frames, in a browser page on the Mac, and the
// browser's keyboard and mouse back into the host's input service.
//
// Why: the bench's display is a pbuffer without a screen (bench_av.c), which
// is right for tests but leaves the Phase 9 rehearsal (the real game on the
// bench, docs/hardware/phase-09-bench-run.md) blind: a person has to see the
// title screen, pick a toon and walk. This is a person's view only, not a
// test: nothing checks what it shows, and it costs the engine a frame read
// (glReadPixels of the window, in the GL service's own context, about ten
// times a second, and only while a page asks).
//
// The server listens on all addresses inside the container; the Makefile
// publishes the port on the Mac's 127.0.0.1 only. It serves:
//   GET /            the page (this file's PAGE)
//   GET /frame.jpg   the next frame (waits up to 0.5 s for one; the latest
//                    otherwise; 503 before the first)
//   GET /in?...      one input event: t=k&n=<keysym name>&d=0|1 (a key),
//                    t=m&x=&y= (the pointer, absolute, in window pixels),
//                    t=b&b=1..7&d=0|1 (a mouse button)
// The input goes in exactly as the -K script's "key", "motion" and "button"
// lines do: the same calls, the same service, so the engine sees what it
// would see from the console's keyboard, touch screen and mouse.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "av.h"
#include "bench_av.h"
#include "gx.h"
#include "log.h"

// bench_jpeg.c: stb_image_write's JPEG, compiled apart (upstream's code as it
// is, warnings off for that unit only). Rows from the bottom, RGBA.
int bench_jpeg(const void *rgba, uint32_t w, uint32_t h, unsigned char **out, size_t *len);

#define FRAME_EVERY_NS 100000000ULL   // at most ten frames a second
#define ASKED_WITHIN_NS 2000000000ULL // a page asked within 2 s: keep grabbing

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t fresh = PTHREAD_COND_INITIALIZER;
static unsigned char *px;
static size_t px_cap;
static uint32_t px_w, px_h;
static uint64_t seq, last_grab_ns, last_ask_ns, frames_served;

static uint64_t now_ns(void)
{
	return host_now_ns();
}

int bench_view_want(void)
{
	uint64_t t = now_ns();
	int want;

	pthread_mutex_lock(&lock);
	want = last_ask_ns && t - last_ask_ns < ASKED_WITHIN_NS && t - last_grab_ns >= FRAME_EVERY_NS;
	pthread_mutex_unlock(&lock);
	return want;
}

void bench_view_frame(const void *rgba, uint32_t w, uint32_t h)
{
	size_t n = (size_t)w * h * 4;

	pthread_mutex_lock(&lock);
	if (n > px_cap) {
		unsigned char *p = realloc(px, n);

		if (!p) {
			pthread_mutex_unlock(&lock);
			return;
		}
		px = p;
		px_cap = n;
	}
	memcpy(px, rgba, n);
	px_w = w;
	px_h = h;
	seq++;
	last_grab_ns = now_ns();
	pthread_cond_broadcast(&fresh);
	pthread_mutex_unlock(&lock);
}

static const char PAGE[] =
	"<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>TTR NX2 (unofficial) - bench view</title>"
	"<style>body{margin:0;background:#202020;color:#ddd;font:13px sans-serif}"
	"#s{display:block;margin:0 auto;max-width:100vw;max-height:calc(100vh - 24px);cursor:crosshair}"
	"#b{height:24px;line-height:24px;text-align:center}"
	"#w{max-width:40em;margin:20vh auto 0;font-size:18px;line-height:1.5;text-align:center}</style></head><body>"
	"<div id=\"w\">Connecting to the bench...</div>"
	"<img id=\"s\" alt=\"\" tabindex=\"0\">"
	"<div id=\"b\">TTR NX2 (unofficial) bench view: click the picture, then keyboard and mouse go to the "
	"program. <span id=\"f\"></span></div><script>\n"
	"const s=document.getElementById('s'),f=document.getElementById('f'),w=document.getElementById('w');\n"
	"const waiting='No picture yet: this page shows the game once it opens its window. First log in in the "
	"window \u201cTTR NX2 (unofficial) - Mac mock\u201d (Cmd-Tab to ttr-nx2-gui if it is hidden); after the "
	"update the game takes about 2\u00bd minutes to show its first picture here.';\n"
	"const gone='The bench is not running: start it with make bench-play (this page reconnects by itself).';\n"
	"let q=Promise.resolve(),n=0,t0=Date.now();\n"
	"function send(a){q=q.then(()=>fetch('/in?'+a)).catch(()=>{});}\n"
	"async function frames(){let old=null;for(;;){try{const r=await fetch('/frame.jpg?'+Date.now());"
	"if(r.ok){const u=URL.createObjectURL(await r.blob());s.src=u;if(old)URL.revokeObjectURL(old);old=u;n++;"
	"w.style.display='none';}"
	"else{w.style.display='';w.textContent=waiting;await new Promise(k=>setTimeout(k,500));}}"
	"catch(e){w.style.display='';w.textContent=gone;await new Promise(k=>setTimeout(k,1000));}"
	"if(Date.now()-t0>2000){f.textContent=(n*1000/(Date.now()-t0)).toFixed(1)+' frames/s shown';n=0;t0=Date.now();}}}\n"
	"frames();\n"
	"const named={Escape:'Escape',Minus:'minus',Equal:'equal',Backspace:'BackSpace',Tab:'Tab',"
	"BracketLeft:'bracketleft',BracketRight:'bracketright',Enter:'Return',ControlLeft:'Control_L',"
	"ControlRight:'Control_R',Semicolon:'semicolon',Quote:'apostrophe',Backquote:'grave',ShiftLeft:'Shift_L',"
	"ShiftRight:'Shift_R',Backslash:'backslash',Comma:'comma',Period:'period',Slash:'slash',AltLeft:'Alt_L',"
	"AltRight:'Alt_R',Space:'space',CapsLock:'Caps_Lock',Home:'Home',End:'End',PageUp:'Prior',PageDown:'Next',"
	"Insert:'Insert',Delete:'Delete',ArrowUp:'Up',ArrowDown:'Down',ArrowLeft:'Left',ArrowRight:'Right',"
	"NumpadEnter:'KP_Enter'};\n"
	"function sym(c){if(named[c])return named[c];let m=c.match(/^Key([A-Z])$/);if(m)return m[1].toLowerCase();"
	"m=c.match(/^Digit([0-9])$/);if(m)return m[1];m=c.match(/^(F[0-9]+)$/);if(m)return m[1];"
	"m=c.match(/^Numpad([0-9])$/);if(m)return 'KP_'+m[1];return null;}\n"
	"function key(e,d){const k=sym(e.code);if(!k)return;e.preventDefault();if(d&&e.repeat)return;"
	"send('t=k&n='+encodeURIComponent(k)+'&d='+d);}\n"
	"document.addEventListener('keydown',e=>key(e,1));document.addEventListener('keyup',e=>key(e,0));\n"
	"function at(e){const r=s.getBoundingClientRect();return[Math.round((e.clientX-r.left)*s.naturalWidth/r.width),"
	"Math.round((e.clientY-r.top)*s.naturalHeight/r.height)];}\n"
	"let pend=null,busy=false;function move(){if(!pend||busy)return;const p=pend;pend=null;busy=true;"
	"q=q.then(()=>fetch('/in?t=m&x='+p[0]+'&y='+p[1])).catch(()=>{}).then(()=>{busy=false;move();});}\n"
	"s.addEventListener('mousemove',e=>{pend=at(e);move();});\n"
	"const btn=e=>e.button===0?1:e.button===1?2:3;\n"
	"s.addEventListener('mousedown',e=>{e.preventDefault();s.focus();const p=at(e);"
	"send('t=m&x='+p[0]+'&y='+p[1]);send('t=b&b='+btn(e)+'&d=1');});\n"
	"s.addEventListener('mouseup',e=>{e.preventDefault();send('t=b&b='+btn(e)+'&d=0');});\n"
	"s.addEventListener('contextmenu',e=>e.preventDefault());s.addEventListener('dragstart',e=>e.preventDefault());\n"
	"s.addEventListener('wheel',e=>{e.preventDefault();const b=e.deltaY<0?4:5;send('t=b&b='+b+'&d=1');"
	"send('t=b&b='+b+'&d=0');},{passive:false});\n"
	"</script></body></html>\n";

static void reply(int fd, const char *status, const char *type, const void *body, size_t len)
{
	char head[256];
	int n = snprintf(head, sizeof(head),
			 "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
			 "Connection: close\r\n\r\n",
			 status, type, len);
	const char *p = body;

	if (write(fd, head, (size_t)n) != n)
		return;
	while (len) {
		ssize_t w = write(fd, p, len);

		if (w <= 0)
			return;
		p += w;
		len -= (size_t)w;
	}
}

// A query value, as a string (no %-decoding: keysym names and numbers only).
static int arg(const char *query, const char *name, char *out, size_t cap)
{
	size_t nl = strlen(name);

	for (const char *p = query; p && *p; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL) {
		if (!strncmp(p, name, nl) && p[nl] == '=') {
			size_t n = strcspn(p + nl + 1, "& ");

			if (n >= cap)
				return -1;
			memcpy(out, p + nl + 1, n);
			out[n] = 0;
			return 0;
		}
	}
	return -1;
}

static void serve_frame(int fd)
{
	unsigned char *copy = NULL, *jpg = NULL;
	uint32_t w, h;
	size_t len = 0;
	struct timespec until;
	uint64_t was;

	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_nsec += 500000000;
	if (until.tv_nsec >= 1000000000) {
		until.tv_nsec -= 1000000000;
		until.tv_sec++;
	}
	pthread_mutex_lock(&lock);
	last_ask_ns = now_ns();
	was = seq;
	while (seq == was && pthread_cond_timedwait(&fresh, &lock, &until) != ETIMEDOUT)
		;
	w = px_w;
	h = px_h;
	if (seq && (copy = malloc((size_t)w * h * 4)))
		memcpy(copy, px, (size_t)w * h * 4);
	pthread_mutex_unlock(&lock);
	if (!copy) {
		reply(fd, "503 Service Unavailable", "text/plain", "no frame yet\n", 13);
		return;
	}
	if (bench_jpeg(copy, w, h, &jpg, &len) == 0) {
		reply(fd, "200 OK", "image/jpeg", jpg, len);
		frames_served++;
	} else {
		reply(fd, "500 Internal Server Error", "text/plain", "jpeg failed\n", 12);
	}
	free(jpg);
	free(copy);
}

static void serve_input(int fd, const char *query)
{
	char t[4], a[64], b[16], d[4];

	if (arg(query, "t", t, sizeof(t)))
		goto bad;
	if (t[0] == 'k' && !arg(query, "n", a, sizeof(a)) && !arg(query, "d", d, sizeof(d))) {
		struct nx2host_input_event e = { NX2_EV_KEY, (uint16_t)(d[0] == '1'), input_keysym(a), 0, 0, 0 };

		if (!e.code)
			goto bad;
		input_service_push(&e);
	} else if (t[0] == 'm' && !arg(query, "x", a, sizeof(a)) && !arg(query, "y", b, sizeof(b))) {
		struct nx2host_input_event e = { NX2_EV_MOTION, 0, 0, atoi(a), atoi(b), 0 };

		input_service_push(&e);
	} else if (t[0] == 'b' && !arg(query, "b", a, sizeof(a)) && !arg(query, "d", d, sizeof(d)) &&
		   atoi(a) >= 1 && atoi(a) <= 7) {
		struct nx2host_input_event e = { NX2_EV_BUTTON, (uint16_t)(d[0] == '1'), (uint32_t)atoi(a), 0, 0, 0 };

		input_service_push(&e);
	} else {
		goto bad;
	}
	reply(fd, "204 No Content", "text/plain", "", 0);
	return;
bad:
	reply(fd, "400 Bad Request", "text/plain", "bad input\n", 10);
}

static void *connection(void *p)
{
	int fd = (int)(intptr_t)p;
	char req[2048], *path, *query;
	size_t n = 0;

	// The request line is all that is read: every request is a GET.
	while (n + 1 < sizeof(req)) {
		ssize_t r = read(fd, req + n, sizeof(req) - 1 - n);

		if (r <= 0)
			break;
		n += (size_t)r;
		req[n] = 0;
		if (strstr(req, "\r\n\r\n"))
			break;
	}
	req[n] = 0;
	if (strncmp(req, "GET ", 4)) {
		reply(fd, "405 Method Not Allowed", "text/plain", "GET only\n", 9);
		goto out;
	}
	path = req + 4;
	path[strcspn(path, " \r\n")] = 0;
	query = strchr(path, '?');
	if (query)
		*query++ = 0;
	if (!strcmp(path, "/"))
		reply(fd, "200 OK", "text/html; charset=utf-8", PAGE, sizeof(PAGE) - 1);
	else if (!strcmp(path, "/frame.jpg"))
		serve_frame(fd);
	else if (!strcmp(path, "/in"))
		serve_input(fd, query ? query : "");
	else
		reply(fd, "404 Not Found", "text/plain", "not found\n", 10);
out:
	close(fd);
	return NULL;
}

static void listener(void *arg)
{
	int s = (int)(intptr_t)arg;

	for (;;) {
		int fd = accept(s, NULL, NULL);
		pthread_attr_t attr;
		pthread_t t;

		if (fd < 0) {
			if (errno == EINTR || errno == ECONNABORTED)
				continue;
			log_printf("view: accept: %s; the live view stops\n", strerror(errno));
			return;
		}
		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, 256 << 10);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		if (pthread_create(&t, &attr, connection, (void *)(intptr_t)fd))
			close(fd);
		pthread_attr_destroy(&attr);
	}
}

int bench_view_start(int port)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
	int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;

	a.sin_addr.s_addr = htonl(INADDR_ANY);
	if (s < 0 || setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) ||
	    bind(s, (struct sockaddr *)&a, sizeof(a)) || listen(s, 16)) {
		log_printf("view: cannot listen on port %d: %s\n", port, strerror(errno));
		if (s >= 0)
			close(s);
		return -1;
	}
	if (host_thread_start(listener, (void *)(intptr_t)s)) {
		close(s);
		return -1;
	}
	log_printf("view: the live view listens on port %d\n", port);
	return 0;
}

void bench_view_report(void)
{
	pthread_mutex_lock(&lock);
	if (seq)
		log_printf("view: %llu frames read, %llu sent\n", (unsigned long long)seq,
			   (unsigned long long)frames_served);
	pthread_mutex_unlock(&lock);
}
