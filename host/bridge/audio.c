// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - the audio namespace of the bridge (Phase 8, ADR 0016):
// streams of int16 stereo frames at 48 kHz from the guest's libasound.so.2,
// added together for the device (the console's audio out, the bench's file
// sink), which asks for frames from its own thread (audio_service_mix).
//
// The guest's OpenAL Soft mixes its sources itself and opens one stream; the
// host's mixing only matters if a second program part opens another.
//
// Underruns: a running stream (written to and not dropped since) that has
// fewer frames than the device asks for runs dry: the missing frames are
// silence. When it is written to again, that was an underrun, an audible gap
// in the middle of the sound: counted, with the frames of silence. A stream
// that is dropped or closed while dry (the end of the sound) is not counted.
// The count goes to the log at each stream's close (the hardware criterion:
// five minutes of sound with none).
#include <stdlib.h>
#include <string.h>
#include "av.h"
#include "bridge.h"
#include "gx.h"
#include "log.h"

#define E_INVAL 22
#define E_NOMEM 12
#define E_FAULT 14
#define E_BUSY 16
#define MAX_STREAMS 8
#define MAX_BUFFER (NX2HOST_AUDIO_RATE / 2)   // half a second, at most

struct stream {
	int open, running, dry;
	int16_t *ring;        // cap frames of two samples
	uint32_t cap, head, count;
	uint64_t underruns, gap;
};

static struct host_lock *lock;
static struct stream streams[MAX_STREAMS];
static uint64_t played, underruns, silent;

static long audio_open(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_audio_open req;
	long id = -E_BUSY;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	if (req.rate != NX2HOST_AUDIO_RATE || req.channels != 2 || req.buffer < 256 || req.buffer > MAX_BUFFER)
		return -E_INVAL;
	host_lock_acquire(lock);
	for (int i = 0; i < MAX_STREAMS; i++)
		if (!streams[i].open) {
			int16_t *ring = calloc(req.buffer, 2 * sizeof(int16_t));

			if (!ring) {
				id = -E_NOMEM;
				break;
			}
			memset(&streams[i], 0, sizeof(streams[i]));
			streams[i].open = 1;
			streams[i].ring = ring;
			streams[i].cap = req.buffer;
			id = i + 1;
			break;
		}
	host_lock_release(lock);
	if (id > 0)
		log_printf("audio: stream %ld open, %u Hz stereo, %u frames\n", id, req.rate, req.buffer);
	return id;
}

static struct stream *stream_of(const void *in, size_t in_len)
{
	uint32_t id = 0;

	if (in_len < sizeof(id))
		return NULL;
	memcpy(&id, in, sizeof(id));
	return id >= 1 && id <= MAX_STREAMS && streams[id - 1].open ? &streams[id - 1] : NULL;
}

static long audio_write(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_audio_write req;
	struct stream *s;
	const int16_t *frames;
	uint32_t n;

	(void)out;
	(void)out_len;
	if (in_len < sizeof(req))
		return -E_INVAL;
	memcpy(&req, in, sizeof(req));
	frames = (const int16_t *)(uintptr_t)req.frames;
	if (!req.count)
		return 0;
	if (req.count > MAX_BUFFER || !bridge_guest_memory(frames, (size_t)req.count * 4, 0))
		return -E_FAULT;
	host_lock_acquire(lock);
	s = stream_of(&req.id, sizeof(req.id));
	if (!s) {
		host_lock_release(lock);
		return -E_INVAL;
	}
	n = s->cap - s->count;
	if (n > req.count)
		n = req.count;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t at = (s->head + s->count + i) % s->cap;

		s->ring[at * 2] = frames[i * 2];
		s->ring[at * 2 + 1] = frames[i * 2 + 1];
	}
	s->count += n;
	s->running = 1;
	if (s->dry && n) {
		s->dry = 0;
		s->underruns++;
		underruns++;
		silent += s->gap;
	}
	host_lock_release(lock);
	return n;
}

static long audio_queued(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct stream *s;
	long n;

	(void)out;
	(void)out_len;
	host_lock_acquire(lock);
	s = stream_of(in, in_len);
	n = s ? (long)s->count : -E_INVAL;
	host_lock_release(lock);
	return n;
}

static long audio_drop(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct stream *s;

	(void)out;
	(void)out_len;
	host_lock_acquire(lock);
	s = stream_of(in, in_len);
	if (s) {
		s->count = 0;
		s->running = 0;
		s->dry = 0;
	}
	host_lock_release(lock);
	return s ? 0 : -E_INVAL;
}

static void close_stream(struct stream *s, int id)
{
	log_printf("audio: stream %d closed, %llu underruns\n", id, (unsigned long long)s->underruns);
	free(s->ring);
	memset(s, 0, sizeof(*s));
}

static long audio_close(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct stream *s;

	(void)out;
	(void)out_len;
	host_lock_acquire(lock);
	s = stream_of(in, in_len);
	if (s)
		close_stream(s, (int)(s - streams) + 1);
	host_lock_release(lock);
	return s ? 0 : -E_INVAL;
}

void audio_service_stats(struct nx2host_audio_stats *out)
{
	memset(out, 0, sizeof(*out));
	out->size = sizeof(*out);
	host_lock_acquire(lock);
	for (int i = 0; i < MAX_STREAMS; i++)
		out->streams += streams[i].open ? 1 : 0;
	out->played = played;
	out->underruns = underruns;
	out->silent = silent;
	host_lock_release(lock);
}

static long audio_stats(const void *in, size_t in_len, void *out, size_t out_len)
{
	struct nx2host_audio_stats st;

	(void)in;
	(void)in_len;
	audio_service_stats(&st);
	if (out_len > sizeof(st))
		out_len = sizeof(st);
	memcpy(out, &st, out_len);
	return 0;
}

static inline int16_t clip(int32_t v)
{
	return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
}

void audio_service_mix(int16_t *out, size_t frames)
{
	int32_t acc[2 * 256];

	host_lock_acquire(lock);
	for (size_t done = 0; done < frames;) {
		size_t n = frames - done > 256 ? 256 : frames - done;

		memset(acc, 0, sizeof(int32_t) * 2 * n);
		for (int i = 0; i < MAX_STREAMS; i++) {
			struct stream *s = &streams[i];
			size_t take;

			if (!s->open || !s->running)
				continue;
			take = s->count < n ? s->count : n;
			for (size_t f = 0; f < take; f++) {
				uint32_t at = (s->head + f) % s->cap;

				acc[f * 2] += s->ring[at * 2];
				acc[f * 2 + 1] += s->ring[at * 2 + 1];
			}
			s->head = (s->head + take) % s->cap;
			s->count -= take;
			if (take < n) {
				if (!s->dry)
					s->gap = 0;
				s->dry = 1;
				s->gap += n - take;
			}
		}
		for (size_t f = 0; f < 2 * n; f++)
			out[done * 2 + f] = clip(acc[f]);
		done += n;
	}
	played += frames;
	host_lock_release(lock);
}

static void audio_on_exec(void)
{
	host_lock_acquire(lock);
	for (int i = 0; i < MAX_STREAMS; i++)
		if (streams[i].open)
			close_stream(&streams[i], i + 1);
	host_lock_release(lock);
}

void audio_service_init(void)
{
	lock = host_lock_new();
	bridge_register(NX2HOST_AUDIO, NX2HOST_AUDIO_OPEN, 1, audio_open);
	bridge_register(NX2HOST_AUDIO, NX2HOST_AUDIO_WRITE, 1, audio_write);
	bridge_register(NX2HOST_AUDIO, NX2HOST_AUDIO_QUEUED, 1, audio_queued);
	bridge_register(NX2HOST_AUDIO, NX2HOST_AUDIO_DROP, 1, audio_drop);
	bridge_register(NX2HOST_AUDIO, NX2HOST_AUDIO_CLOSE, 1, audio_close);
	bridge_register(NX2HOST_AUDIO, NX2HOST_AUDIO_STATS, 1, audio_stats);
	bridge_on_exec_register(NX2HOST_AUDIO, audio_on_exec);
}
