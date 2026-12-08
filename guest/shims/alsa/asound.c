// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - libasound.so.2 for the guest (Phase 8, ADR 0016):
// the sound card is the host's (the bridge's audio namespace). After Chromium
// NX gx/guest/asound.c at 8652bc7 (GPL-2.0; THIRD_PARTY.md), widened to what
// OpenAL Soft 1.19.1's ALSA backend loads (Alc/backends/alsa.c: every
// function it names must exist, or the backend is not used): hardware and
// software parameters, read-write interleaved access (memory-mapped access is
// refused, so OpenAL Soft writes with snd_pcm_writei), wait, delay, recover.
//
// One playback device, "default": 48 kHz (what the console's audio out runs
// at; a request for another rate gets 48 kHz back, as set_rate_near may, and
// OpenAL Soft mixes at it), stereo (mono is played on both sides), 16-bit or
// float samples, which are made 16-bit here before they reach the host. No
// capture, no mixer controls, no cards to list.
//
// The stream never reports an underrun (XRUN): when the guest falls behind,
// the host plays silence and counts it (host/bridge/audio.c).
#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <string.h>
#include <time.h>
#include "nx2host.h"

#define EXPORT __attribute__((visibility("default")))

// ALSA's numbers (alsa/pcm.h), stable across versions.
enum { FMT_S16_LE = 2, FMT_FLOAT_LE = 14 };
enum { ACCESS_MMAP_INTERLEAVED = 0, ACCESS_RW_INTERLEAVED = 3 };
enum { ST_OPEN = 0, ST_SETUP = 1, ST_PREPARED = 2, ST_RUNNING = 3 };
#define RATE NX2HOST_AUDIO_RATE

typedef long snd_pcm_sframes_t;
typedef unsigned long snd_pcm_uframes_t;

struct hw {
	int access, format;
	unsigned channels, rate;
	snd_pcm_uframes_t period, buffer;
};

struct sw {
	snd_pcm_uframes_t avail_min, stop_threshold;
};

struct pcm {
	int state, nonblock;
	struct hw hw;
	snd_pcm_uframes_t avail_min;
	uint32_t id;               // the host's stream (0: none)
	int16_t *scratch;          // frames made stereo int16
	size_t scratch_frames;
};

static void defaults(struct hw *h)
{
	h->access = ACCESS_RW_INTERLEAVED;
	h->format = FMT_S16_LE;
	h->channels = 2;
	h->rate = RATE;
	h->period = 1024;
	h->buffer = 3 * 1024;
}

static size_t frame_bytes(const struct pcm *p)
{
	return p->hw.channels * (p->hw.format == FMT_FLOAT_LE ? 4 : 2);
}

static long host_queued(struct pcm *p)
{
	long n;

	if (!p->id)
		return 0;
	n = nx2host_call(NX2HOST_AUDIO, NX2HOST_AUDIO_QUEUED, &p->id, sizeof(p->id), NULL, 0);
	return n < 0 ? 0 : n;
}

static void host_close(struct pcm *p)
{
	if (p->id)
		nx2host_call(NX2HOST_AUDIO, NX2HOST_AUDIO_CLOSE, &p->id, sizeof(p->id), NULL, 0);
	p->id = 0;
}

// ---------- the device ----------
EXPORT const char *snd_strerror(int err)
{
	return strerror(err < 0 ? -err : err);
}

EXPORT int snd_pcm_open(struct pcm **out, const char *name, int stream, int mode)
{
	struct pcm *p;

	(void)name;   // every name is the host's one output
	if (stream != 0)
		return -ENOENT;   // no capture
	p = calloc(1, sizeof(*p));
	if (!p)
		return -ENOMEM;
	defaults(&p->hw);
	p->nonblock = (mode & 1) != 0;   // SND_PCM_NONBLOCK
	p->state = ST_OPEN;
	*out = p;
	return 0;
}

EXPORT int snd_pcm_close(struct pcm *p)
{
	host_close(p);
	free(p->scratch);
	free(p);
	return 0;
}

EXPORT int snd_pcm_nonblock(struct pcm *p, int nonblock)
{
	p->nonblock = nonblock;
	return 0;
}

EXPORT snd_pcm_sframes_t snd_pcm_bytes_to_frames(struct pcm *p, ssize_t bytes)
{
	return (snd_pcm_sframes_t)((size_t)bytes / frame_bytes(p));
}

EXPORT ssize_t snd_pcm_frames_to_bytes(struct pcm *p, snd_pcm_sframes_t frames)
{
	return (ssize_t)((size_t)frames * frame_bytes(p));
}

EXPORT int snd_config_update_free_global(void) { return 0; }

// ---------- hardware parameters ----------
EXPORT int snd_pcm_hw_params_malloc(struct hw **out)
{
	*out = calloc(1, sizeof(struct hw));
	return *out ? 0 : -ENOMEM;
}

EXPORT void snd_pcm_hw_params_free(struct hw *h) { free(h); }

EXPORT int snd_pcm_hw_params_any(struct pcm *p, struct hw *h)
{
	(void)p;
	defaults(h);
	return 0;
}

EXPORT int snd_pcm_hw_params_current(struct pcm *p, struct hw *h)
{
	*h = p->hw;
	return 0;
}

EXPORT int snd_pcm_hw_params_set_access(struct pcm *p, struct hw *h, int access)
{
	(void)p;
	if (access != ACCESS_RW_INTERLEAVED)
		return -EINVAL;   // no memory-mapped access: OpenAL Soft writes instead
	h->access = access;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_access(const struct hw *h, int *access)
{
	*access = h->access;
	return 0;
}

EXPORT int snd_pcm_hw_params_test_format(struct pcm *p, struct hw *h, int format)
{
	(void)p;
	(void)h;
	return format == FMT_S16_LE || format == FMT_FLOAT_LE ? 0 : -EINVAL;
}

EXPORT int snd_pcm_hw_params_set_format(struct pcm *p, struct hw *h, int format)
{
	if (snd_pcm_hw_params_test_format(p, h, format))
		return -EINVAL;
	h->format = format;
	return 0;
}

EXPORT int snd_pcm_hw_params_test_channels(struct pcm *p, struct hw *h, unsigned n)
{
	(void)p;
	(void)h;
	return n == 1 || n == 2 ? 0 : -EINVAL;
}

EXPORT int snd_pcm_hw_params_set_channels(struct pcm *p, struct hw *h, unsigned n)
{
	if (snd_pcm_hw_params_test_channels(p, h, n))
		return -EINVAL;
	h->channels = n;
	return 0;
}

EXPORT int snd_pcm_hw_params_set_rate_resample(struct pcm *p, struct hw *h, unsigned on)
{
	(void)p;
	(void)h;
	(void)on;
	return 0;
}

EXPORT int snd_pcm_hw_params_set_rate_near(struct pcm *p, struct hw *h, unsigned *rate, int *dir)
{
	(void)p;
	*rate = RATE;
	h->rate = RATE;
	if (dir)
		*dir = 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_set_rate(struct pcm *p, struct hw *h, unsigned rate, int dir)
{
	(void)p;
	(void)dir;
	if (rate != RATE)
		return -EINVAL;
	h->rate = rate;
	return 0;
}

static snd_pcm_uframes_t clamp_period(snd_pcm_uframes_t f)
{
	return f < 256 ? 256 : f > 4096 ? 4096 : f;
}

EXPORT int snd_pcm_hw_params_set_period_size_near(struct pcm *p, struct hw *h, snd_pcm_uframes_t *f, int *dir)
{
	(void)p;
	h->period = *f = clamp_period(*f);
	if (h->buffer < 2 * h->period)
		h->buffer = 2 * h->period;
	if (dir)
		*dir = 0;
	return 0;
}

// Times to frames, rounded (OpenAL Soft asks for 1,024 frames as 21,333 us).
static snd_pcm_uframes_t frames_of(unsigned us)
{
	return (snd_pcm_uframes_t)(((uint64_t)us * RATE + 500000) / 1000000);
}

EXPORT int snd_pcm_hw_params_set_period_time_near(struct pcm *p, struct hw *h, unsigned *us, int *dir)
{
	snd_pcm_uframes_t f = frames_of(*us);

	snd_pcm_hw_params_set_period_size_near(p, h, &f, dir);
	*us = (unsigned)((uint64_t)f * 1000000 / RATE);
	return 0;
}

EXPORT int snd_pcm_hw_params_set_buffer_size_near(struct pcm *p, struct hw *h, snd_pcm_uframes_t *f)
{
	(void)p;
	if (*f < 2 * h->period)
		*f = 2 * h->period;
	if (*f > 8 * h->period)
		*f = 8 * h->period;
	if (*f > RATE / 2)
		*f = RATE / 2;
	h->buffer = *f;
	return 0;
}

EXPORT int snd_pcm_hw_params_set_buffer_size_min(struct pcm *p, struct hw *h, snd_pcm_uframes_t *f)
{
	return snd_pcm_hw_params_set_buffer_size_near(p, h, f);
}

EXPORT int snd_pcm_hw_params_set_buffer_time_near(struct pcm *p, struct hw *h, unsigned *us, int *dir)
{
	snd_pcm_uframes_t f = frames_of(*us);

	if (dir)
		*dir = 0;
	snd_pcm_hw_params_set_buffer_size_near(p, h, &f);
	*us = (unsigned)((uint64_t)f * 1000000 / RATE);
	return 0;
}

EXPORT int snd_pcm_hw_params_set_periods_near(struct pcm *p, struct hw *h, unsigned *n, int *dir)
{
	snd_pcm_uframes_t f;

	if (*n < 2)
		*n = 2;
	if (*n > 8)
		*n = 8;
	f = h->period * *n;
	snd_pcm_hw_params_set_buffer_size_near(p, h, &f);
	*n = (unsigned)(h->buffer / h->period);
	if (dir)
		*dir = 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_buffer_size(const struct hw *h, snd_pcm_uframes_t *f)
{
	*f = h->buffer;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_period_size(const struct hw *h, snd_pcm_uframes_t *f, int *dir)
{
	*f = h->period;
	if (dir)
		*dir = 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_periods(const struct hw *h, unsigned *n, int *dir)
{
	*n = (unsigned)(h->buffer / h->period);
	if (dir)
		*dir = h->buffer % h->period ? 1 : 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_buffer_time_min(const struct hw *h, unsigned *us, int *dir)
{
	(void)h;
	*us = (unsigned)(512ULL * 1000000 / RATE);
	if (dir)
		*dir = 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_buffer_time_max(const struct hw *h, unsigned *us, int *dir)
{
	(void)h;
	*us = 500000;
	if (dir)
		*dir = 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_period_time_min(const struct hw *h, unsigned *us, int *dir)
{
	(void)h;
	*us = (unsigned)(256ULL * 1000000 / RATE);
	if (dir)
		*dir = 0;
	return 0;
}

EXPORT int snd_pcm_hw_params_get_period_time_max(const struct hw *h, unsigned *us, int *dir)
{
	(void)h;
	*us = (unsigned)(4096ULL * 1000000 / RATE);
	if (dir)
		*dir = 0;
	return 0;
}

// Installs the parameters: the host's stream is opened for them. The buffer
// is a whole number of periods, as a real device's is (OpenAL Soft takes a
// buffer larger than periods x period for an error and resets, forever).
EXPORT int snd_pcm_hw_params(struct pcm *p, struct hw *h)
{
	struct nx2host_audio_open req = { sizeof(req), RATE, 2, 0 };
	snd_pcm_uframes_t periods = (h->buffer + h->period / 2) / h->period;
	long id;

	if (periods < 2)
		periods = 2;
	while (periods > 2 && periods * h->period > RATE / 2)
		periods--;
	h->buffer = periods * h->period;
	req.buffer = (uint32_t)h->buffer;

	host_close(p);
	id = nx2host_call(NX2HOST_AUDIO, NX2HOST_AUDIO_OPEN, &req, sizeof(req), NULL, 0);
	if (id <= 0)
		return id < 0 ? (int)id : -EBUSY;
	p->id = (uint32_t)id;
	p->hw = *h;
	p->avail_min = h->period;
	free(p->scratch);
	p->scratch_frames = h->period * 2;
	p->scratch = malloc(p->scratch_frames * 2 * sizeof(int16_t));
	if (!p->scratch) {
		host_close(p);
		return -ENOMEM;
	}
	p->state = ST_PREPARED;
	return 0;
}

// ---------- software parameters ----------
EXPORT int snd_pcm_sw_params_malloc(struct sw **out)
{
	*out = calloc(1, sizeof(struct sw));
	return *out ? 0 : -ENOMEM;
}

EXPORT void snd_pcm_sw_params_free(struct sw *s) { free(s); }

EXPORT int snd_pcm_sw_params_current(struct pcm *p, struct sw *s)
{
	s->avail_min = p->avail_min;
	s->stop_threshold = p->hw.buffer;
	return 0;
}

EXPORT int snd_pcm_sw_params_set_avail_min(struct pcm *p, struct sw *s, snd_pcm_uframes_t f)
{
	(void)p;
	s->avail_min = f ? f : 1;
	return 0;
}

EXPORT int snd_pcm_sw_params_set_stop_threshold(struct pcm *p, struct sw *s, snd_pcm_uframes_t f)
{
	(void)p;
	s->stop_threshold = f;
	return 0;
}

EXPORT int snd_pcm_sw_params(struct pcm *p, struct sw *s)
{
	p->avail_min = s->avail_min;
	return 0;
}

// ---------- running ----------
EXPORT int snd_pcm_state(struct pcm *p) { return p->state; }

EXPORT int snd_pcm_prepare(struct pcm *p)
{
	if (p->state == ST_OPEN)
		return -EBADFD;
	p->state = ST_PREPARED;
	return 0;
}

EXPORT int snd_pcm_start(struct pcm *p)
{
	if (p->state != ST_PREPARED && p->state != ST_RUNNING)
		return -EBADFD;
	p->state = ST_RUNNING;
	return 0;
}

EXPORT int snd_pcm_drop(struct pcm *p)
{
	if (p->id)
		nx2host_call(NX2HOST_AUDIO, NX2HOST_AUDIO_DROP, &p->id, sizeof(p->id), NULL, 0);
	p->state = ST_SETUP;
	return 0;
}

EXPORT int snd_pcm_reset(struct pcm *p)
{
	if (p->id)
		nx2host_call(NX2HOST_AUDIO, NX2HOST_AUDIO_DROP, &p->id, sizeof(p->id), NULL, 0);
	return 0;
}

static void sleep_frames(long frames)
{
	long ns = frames * (1000000000L / RATE);
	struct timespec ts;

	if (ns < 1000000)
		ns = 1000000;
	if (ns > 50000000)
		ns = 50000000;
	ts.tv_sec = 0;
	ts.tv_nsec = ns;
	nanosleep(&ts, NULL);
}

EXPORT int snd_pcm_drain(struct pcm *p)
{
	// Until the host has played what was queued (two seconds at most).
	for (int i = 0; i < 200 && host_queued(p) > 0; i++)
		sleep_frames(RATE / 100);
	return snd_pcm_drop(p);
}

EXPORT int snd_pcm_resume(struct pcm *p) { (void)p; return 0; }

EXPORT int snd_pcm_recover(struct pcm *p, int err, int silent)
{
	(void)silent;
	if (err == -EPIPE || err == -ESTRPIPE || err == -EINTR)
		return snd_pcm_prepare(p);
	return err;
}

EXPORT snd_pcm_sframes_t snd_pcm_avail_update(struct pcm *p)
{
	long room;

	if (!p->id)
		return -EBADFD;
	room = (long)p->hw.buffer - host_queued(p);
	return room < 0 ? 0 : room;
}

EXPORT snd_pcm_sframes_t snd_pcm_avail(struct pcm *p) { return snd_pcm_avail_update(p); }

EXPORT int snd_pcm_delay(struct pcm *p, snd_pcm_sframes_t *delay)
{
	*delay = host_queued(p);
	return 0;
}

// 1 when there is room for avail_min frames, 0 at the timeout (ms; < 0:
// none).
EXPORT int snd_pcm_wait(struct pcm *p, int timeout)
{
	struct timespec start, now;

	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		long room = snd_pcm_avail_update(p);

		if (room < 0)
			return (int)room;
		if ((snd_pcm_uframes_t)room >= p->avail_min)
			return 1;
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (timeout >= 0 &&
		    (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000 >= timeout)
			return 0;
		sleep_frames((long)p->avail_min - room);
	}
}

static inline int16_t from_float(float f)
{
	if (!(f > -1.0f))   // also NaN
		return -32768;
	if (f >= 1.0f)
		return 32767;
	return (int16_t)(f * 32767.0f);
}

EXPORT snd_pcm_sframes_t snd_pcm_writei(struct pcm *p, const void *buf, snd_pcm_uframes_t count)
{
	snd_pcm_uframes_t done = 0;

	if (!p->id || p->state == ST_OPEN || p->state == ST_SETUP)
		return -EBADFD;
	while (done < count) {
		snd_pcm_uframes_t n = count - done;
		struct nx2host_audio_write req = { sizeof(req), p->id, 0, 0, 0 };
		long taken;

		if (n > p->scratch_frames)
			n = p->scratch_frames;
		for (snd_pcm_uframes_t i = 0; i < n; i++) {
			snd_pcm_uframes_t f = done + i;
			int16_t l, r;

			if (p->hw.format == FMT_FLOAT_LE) {
				const float *in = (const float *)buf + f * p->hw.channels;

				l = from_float(in[0]);
				r = p->hw.channels > 1 ? from_float(in[1]) : l;
			} else {
				const int16_t *in = (const int16_t *)buf + f * p->hw.channels;

				l = in[0];
				r = p->hw.channels > 1 ? in[1] : l;
			}
			p->scratch[i * 2] = l;
			p->scratch[i * 2 + 1] = r;
		}
		req.frames = (uint64_t)(uintptr_t)p->scratch;
		req.count = (uint32_t)n;
		taken = nx2host_call(NX2HOST_AUDIO, NX2HOST_AUDIO_WRITE, &req, sizeof(req), NULL, 0);
		if (taken < 0)
			return done ? (snd_pcm_sframes_t)done : taken;
		done += (snd_pcm_uframes_t)taken;
		if ((snd_pcm_uframes_t)taken < n) {
			// The host's buffer is full.
			if (p->nonblock)
				break;
			snd_pcm_wait(p, -1);
		}
	}
	if (done)
		p->state = ST_RUNNING;
	return done ? (snd_pcm_sframes_t)done : -EAGAIN;
}

EXPORT snd_pcm_sframes_t snd_pcm_readi(struct pcm *p, void *buf, snd_pcm_uframes_t count)
{
	(void)p;
	(void)buf;
	(void)count;
	return -EBADFD;   // playback only
}

// Memory-mapped access is refused at set_access: these are never reached.
EXPORT int snd_pcm_areas_silence(const void *areas, snd_pcm_uframes_t off, unsigned ch, snd_pcm_uframes_t n, int fmt)
{
	(void)areas;
	(void)off;
	(void)ch;
	(void)n;
	(void)fmt;
	return -EINVAL;
}

EXPORT int snd_pcm_mmap_begin(struct pcm *p, const void **areas, snd_pcm_uframes_t *off, snd_pcm_uframes_t *n)
{
	(void)p;
	(void)areas;
	(void)off;
	(void)n;
	return -EINVAL;
}

EXPORT snd_pcm_sframes_t snd_pcm_mmap_commit(struct pcm *p, snd_pcm_uframes_t off, snd_pcm_uframes_t n)
{
	(void)p;
	(void)off;
	(void)n;
	return -EINVAL;
}

// ---------- cards and controls: none to list ----------
struct info {
	int unused;
};

EXPORT int snd_card_next(int *card)
{
	*card = -1;
	return 0;
}

EXPORT int snd_pcm_info_malloc(struct info **out)
{
	*out = calloc(1, sizeof(struct info));
	return *out ? 0 : -ENOMEM;
}

EXPORT void snd_pcm_info_free(struct info *i) { free(i); }
EXPORT void snd_pcm_info_set_device(struct info *i, unsigned v) { (void)i; (void)v; }
EXPORT void snd_pcm_info_set_subdevice(struct info *i, unsigned v) { (void)i; (void)v; }
EXPORT void snd_pcm_info_set_stream(struct info *i, int v) { (void)i; (void)v; }
EXPORT const char *snd_pcm_info_get_name(const struct info *i) { (void)i; return "Toontown-Rewritten-NX host"; }

EXPORT int snd_ctl_open(void **ctl, const char *name, int mode)
{
	(void)name;
	(void)mode;
	*ctl = NULL;
	return -ENODEV;
}

EXPORT int snd_ctl_close(void *ctl) { (void)ctl; return 0; }
EXPORT int snd_ctl_card_info_malloc(struct info **out) { return snd_pcm_info_malloc(out); }
EXPORT void snd_ctl_card_info_free(struct info *i) { free(i); }
EXPORT int snd_ctl_card_info(void *ctl, struct info *i) { (void)ctl; (void)i; return -ENODEV; }
EXPORT const char *snd_ctl_card_info_get_name(const struct info *i) { (void)i; return "Toontown-Rewritten-NX host"; }
EXPORT const char *snd_ctl_card_info_get_id(const struct info *i) { (void)i; return "host"; }
EXPORT int snd_ctl_pcm_next_device(void *ctl, int *dev) { (void)ctl; *dev = -1; return 0; }
EXPORT int snd_ctl_pcm_info(void *ctl, struct info *i) { (void)ctl; (void)i; return -ENODEV; }
EXPORT const char *snd_asoundlib_version(void) { return "1.2.8"; }

// ---------- for libsndio.so.7 (OpenAL Soft's other dependency) ----------
// Debian's libsndio7.0 links against libasound.so.2 with immediate binding
// (BIND_NOW): every ALSA function it names must exist for OpenAL Soft to load
// at all. sndio is not used (/etc/openal/alsoft.conf: drivers = alsa); these
// answer as a device that cannot do what is asked.
EXPORT int snd_output_stdio_attach(void **out, void *fp, int close)
{
	(void)fp;
	(void)close;
	*out = NULL;
	return -ENOSYS;
}
EXPORT int snd_pcm_dump(struct pcm *p, void *out) { (void)p; (void)out; return -ENOSYS; }
EXPORT int snd_pcm_hw_free(struct pcm *p) { host_close(p); p->state = ST_OPEN; return 0; }
EXPORT int snd_pcm_hw_params_set_channels_near(struct pcm *p, struct hw *h, unsigned *n)
{
	*n = *n >= 2 ? 2 : 1;
	return snd_pcm_hw_params_set_channels(p, h, *n);
}
EXPORT int snd_pcm_hw_params_set_period_size_integer(struct pcm *p, struct hw *h) { (void)p; (void)h; return 0; }
EXPORT int snd_pcm_hw_params_set_periods_integer(struct pcm *p, struct hw *h) { (void)p; (void)h; return 0; }
EXPORT int snd_pcm_hw_params_set_periods_min(struct pcm *p, struct hw *h, unsigned *n, int *dir)
{
	return snd_pcm_hw_params_set_periods_near(p, h, n, dir);
}
EXPORT size_t snd_pcm_hw_params_sizeof(void) { return sizeof(struct hw); }
EXPORT size_t snd_pcm_sw_params_sizeof(void) { return sizeof(struct sw); }
EXPORT int snd_pcm_hw_params_test_rate(struct pcm *p, struct hw *h, unsigned rate, int dir)
{
	(void)p;
	(void)h;
	(void)dir;
	return rate == RATE ? 0 : -EINVAL;
}
EXPORT int snd_pcm_link(struct pcm *a, struct pcm *b) { (void)a; (void)b; return -ENOSYS; }
EXPORT int snd_pcm_unlink(struct pcm *p) { (void)p; return -ENOSYS; }
EXPORT int snd_pcm_poll_descriptors(struct pcm *p, void *fds, unsigned n) { (void)p; (void)fds; (void)n; return 0; }
EXPORT int snd_pcm_poll_descriptors_count(struct pcm *p) { (void)p; return 0; }
EXPORT int snd_pcm_poll_descriptors_revents(struct pcm *p, void *fds, unsigned n, unsigned short *rev)
{
	(void)p;
	(void)fds;
	(void)n;
	*rev = 0;
	return 0;
}
EXPORT int snd_pcm_sw_params_set_period_event(struct pcm *p, struct sw *s, int v) { (void)p; (void)s; (void)v; return 0; }
EXPORT int snd_pcm_sw_params_set_start_threshold(struct pcm *p, struct sw *s, snd_pcm_uframes_t f)
{
	(void)p;
	(void)s;
	(void)f;
	return 0;
}
EXPORT int snd_rawmidi_open(void **in, void **out, const char *name, int mode)
{
	(void)name;
	(void)mode;
	if (in)
		*in = NULL;
	if (out)
		*out = NULL;
	return -ENODEV;
}
EXPORT int snd_rawmidi_close(void *m) { (void)m; return 0; }
EXPORT int snd_rawmidi_drain(void *m) { (void)m; return 0; }
EXPORT int snd_rawmidi_poll_descriptors(void *m, void *fds, unsigned n) { (void)m; (void)fds; (void)n; return 0; }
EXPORT int snd_rawmidi_poll_descriptors_count(void *m) { (void)m; return 0; }
EXPORT int snd_rawmidi_poll_descriptors_revents(void *m, void *fds, unsigned n, unsigned short *rev)
{
	(void)m;
	(void)fds;
	(void)n;
	*rev = 0;
	return 0;
}
EXPORT ssize_t snd_rawmidi_read(void *m, void *buf, size_t n) { (void)m; (void)buf; (void)n; return -ENODEV; }
EXPORT ssize_t snd_rawmidi_write(void *m, const void *buf, size_t n) { (void)m; (void)buf; (void)n; return -ENODEV; }
