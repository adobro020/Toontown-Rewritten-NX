// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 audio tests (Phase 8), through OpenAL as the
// engine uses it (its 26 imports: buffers, sources, queued streaming): Box64
// wraps libopenal.so.1 to the guest's OpenAL Soft, which plays through our
// libasound.so.2 to the host (ADR 0016).
//
//   audio tone                 one second of 440 Hz, a static buffer at 48 kHz
//   audio stream [seconds]     a stream of 0.1 s buffers at 44.1 kHz (OpenAL
//                              Soft resamples), queued and unqueued as they
//                              play: 300, 600, 900 Hz for a second each, round
//                              and round for the seconds given (3 by default;
//                              the console's five-minute run: 300)
//
// The bench reads what the host played from its file sink and checks the
// tone's frequency and length, and the stream's order and gaps
// (tests/bench/lib/audio_check.py); the host counts underruns.
#include <AL/al.h>
#include <AL/alc.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../x64test.h"

static void nap(int ms)
{
	struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };

	nanosleep(&ts, NULL);
}

static ALCdevice *dev;
static ALCcontext *ctx;

static int open_al(void)
{
	const ALCchar *name;

	dev = alcOpenDevice(NULL);
	CHECK(dev != NULL, "alcOpenDevice");
	if (!dev)
		return -1;
	ctx = alcCreateContext(dev, NULL);
	CHECK(ctx && alcMakeContextCurrent(ctx), "context");
	name = alcGetString(dev, ALC_DEVICE_SPECIFIER);
	printf("OpenAL: %s, %s, device \"%s\"\n", alGetString(AL_VENDOR), alGetString(AL_VERSION), name ? name : "?");
	CHECK(alcIsExtensionPresent(dev, "ALC_ENUMERATION_EXT") == ALC_TRUE, "ALC_ENUMERATION_EXT");
	alListenerfv(AL_POSITION, (ALfloat[]){ 0, 0, 0 });
	alSpeedOfSound(343.3f);
	alDopplerFactor(1.0f);
	CHECK(alGetError() == AL_NO_ERROR, "set-up");
	fflush(stdout);
	return 0;
}

static void close_al(void)
{
	CHECK(alcGetError(dev) == ALC_NO_ERROR, "alcGetError");
	alcMakeContextCurrent(NULL);
	alcDestroyContext(ctx);
	CHECK(alcCloseDevice(dev), "alcCloseDevice");
}

static void wait_stopped(ALuint src, int max_ms)
{
	ALint state = AL_PLAYING;

	for (int t = 0; t < max_ms && state == AL_PLAYING; t += 10) {
		nap(10);
		alGetSourcei(src, AL_SOURCE_STATE, &state);
	}
	CHECK(state == AL_STOPPED, "the source did not stop (state 0x%x)", state);
}

static int tone(void)
{
	enum { RATE = 48000, N = RATE };
	static int16_t pcm[N];
	ALuint buf, src;

	for (int i = 0; i < N; i++)
		pcm[i] = (int16_t)(0.5 * 32767 * sin(2 * M_PI * 440.0 * i / RATE));
	alGenBuffers(1, &buf);
	alBufferData(buf, AL_FORMAT_MONO16, pcm, sizeof(pcm), RATE);
	alGenSources(1, &src);
	alSourcei(src, AL_BUFFER, (ALint)buf);
	alSourcef(src, AL_GAIN, 1.0f);
	alSourcefv(src, AL_POSITION, (ALfloat[]){ 0, 0, 0 });
	alSourcei(src, AL_SOURCE_RELATIVE, AL_TRUE);
	CHECK(alGetError() == AL_NO_ERROR, "source");
	printf("tone: 440 Hz for 1 s\n");
	fflush(stdout);
	alSourcePlay(src);
	wait_stopped(src, 5000);
	// "Stopped" means mixed: the device still holds up to its buffer
	// (three periods, about 64 ms). Closing now would cut that off, as ALSA
	// drops what is queued at close.
	nap(200);
	alSourceStop(src);
	alDeleteSources(1, &src);
	alDeleteBuffers(1, &buf);
	return 0;
}

static long made, total;
static double phase;

static void fill(ALuint b, int rate, int16_t *pcm, int n)
{
	static const double freqs[3] = { 300, 600, 900 };

	for (int i = 0; i < n; i++) {
		double f = freqs[((made + i) / rate) % 3];

		pcm[i] = (int16_t)(0.4 * 32767 * sin(phase));
		phase += 2 * M_PI * f / rate;
		if (phase > 2 * M_PI)
			phase -= 2 * M_PI;
	}
	made += n;
	alBufferData(b, AL_FORMAT_MONO16, pcm, n * (int)sizeof(int16_t), rate);
}

static int stream(double seconds)
{
	enum { RATE = 44100, PIECE = RATE / 10, BUFFERS = 4 };
	static int16_t pcm[PIECE];
	ALuint bufs[BUFFERS], src;
	int starved = 0;

	total = (long)(seconds * RATE);
	alGenBuffers(BUFFERS, bufs);
	alGenSources(1, &src);
	alSourcei(src, AL_SOURCE_RELATIVE, AL_TRUE);
	printf("stream: %.0f s of 300/600/900 Hz, 0.1 s buffers at 44.1 kHz\n", seconds);
	fflush(stdout);
	for (int i = 0; i < BUFFERS && made < total; i++) {
		fill(bufs[i], RATE, pcm, PIECE);
		alSourceQueueBuffers(src, 1, &bufs[i]);
	}
	alSourcePlay(src);
	for (;;) {
		ALint processed = 0, queued = 0, state = 0;

		alGetSourcei(src, AL_BUFFERS_PROCESSED, &processed);
		while (processed-- > 0) {
			ALuint b;

			alSourceUnqueueBuffers(src, 1, &b);
			if (made < total) {
				fill(b, RATE, pcm, PIECE);
				alSourceQueueBuffers(src, 1, &b);
			}
		}
		alGetSourcei(src, AL_SOURCE_STATE, &state);
		alGetSourcei(src, AL_BUFFERS_QUEUED, &queued);
		if (state != AL_PLAYING) {
			if (!queued)
				break;   // everything played
			starved++;   // stopped with sound still queued: it ran dry
			alSourcePlay(src);
		}
		nap(10);
	}
	CHECK(alGetError() == AL_NO_ERROR, "stream");
	printf("stream: %ld frames made, the source ran dry %d times\n", made, starved);
	CHECK(starved == 0, "the source ran dry %d times", starved);
	nap(200);   // what the device still holds (tone(), above)
	alSourceStop(src);
	alDeleteSources(1, &src);
	alDeleteBuffers(BUFFERS, bufs);
	return 0;
}

int main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "tone";

	if (open_al())
		return x64_done();
	if (!strcmp(what, "tone"))
		tone();
	else
		stream(argc > 2 ? atof(argv[2]) : 3.0);
	close_al();
	return x64_done();
}
