// SPDX-License-Identifier: GPL-2.0-only
//
// Toontown-Rewritten-NX (unofficial) - x86-64 test: floating point. Results of double
// arithmetic, SSE/SSE2/SSSE3 vector operations and x87 (long double and
// its instructions directly) against known values. Box64's interpreter
// emulates every one of these on the host's FPU; x87's 80-bit format is
// emulated with doubles unless told otherwise, so the long double checks
// allow a double's precision.
#include <emmintrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <tmmintrin.h>
#include <xmmintrin.h>
#include "x64test.h"

static int close_to(double a, double b, double eps)
{
	return fabs(a - b) <= eps * (fabs(b) > 1 ? fabs(b) : 1);
}

static volatile double vd = 2.0;   /* not folded by the compiler */
static volatile float vf = 3.0f;

static double x87_fsin(double x)
{
	double r;
	__asm__("fldl %1\n\tfsin\n\tfstpl %0" : "=m"(r) : "m"(x));
	return r;
}

static double x87_fyl2x(double x, double y)   /* y * log2(x) */
{
	double r;
	__asm__("fldl %2\n\tfldl %1\n\tfyl2x\n\tfstpl %0" : "=m"(r) : "m"(x), "m"(y));
	return r;
}

static double x87_fsqrt_fpatan(double y, double x)
{
	double r;
	__asm__("fldl %1\n\tfldl %2\n\tfpatan\n\tfsqrt\n\tfstpl %0" : "=m"(r) : "m"(y), "m"(x));
	return r;
}

int main(void)
{
	/* scalar double, through the wrapped libm and inline SSE2 */
	CHECK(close_to(sqrt(vd), 1.4142135623730951, 1e-15), "sqrt(2) = %.17g", sqrt(vd));
	CHECK(close_to(sin(vd), 0.90929742682568171, 1e-15), "sin(2) = %.17g", sin(vd));
	CHECK(close_to(exp(vd), 7.3890560989306504, 1e-15), "exp(2) = %.17g", exp(vd));
	CHECK(close_to(pow(vd, 0.5), 1.4142135623730951, 1e-15), "pow(2, .5) = %.17g", pow(vd, 0.5));
	CHECK(close_to(atan2(1.0, vd), 0.46364760900080609, 1e-15), "atan2 = %.17g", atan2(1.0, vd));
	CHECK(vd / 3.0 == 0.66666666666666663, "2/3 = %.17g", vd / 3.0);
	CHECK((float)(vf / 7.0f) == 0.428571432828903198242f, "3f/7f = %.9g", vf / 7.0f);
	CHECK((long)(vd * 1e18) == 2000000000000000000L, "cvttsd2si");
	CHECK((int)-2.7 == -2 && (int)(vd + 0.7) == 2, "truncation");
	CHECK(isnan(vd - INFINITY + INFINITY), "inf - inf is NaN");
	CHECK(1.0 / (vd - 2.0) == INFINITY, "1/0 is +inf");

	/* SSE: 4 floats */
	__m128 a = _mm_set_ps(4.0f, 3.0f, 2.0f, 1.0f), b = _mm_set1_ps(0.5f);
	float f[4];
	_mm_storeu_ps(f, _mm_add_ps(_mm_mul_ps(a, b), _mm_sqrt_ps(a)));
	CHECK(f[0] == 1.5f && close_to(f[1], 1.0 + 1.41421354f, 1e-7) && close_to(f[3], 4.0, 1e-7),
	      "mul/add/sqrt ps: %g %g %g %g", f[0], f[1], f[2], f[3]);
	_mm_storeu_ps(f, _mm_max_ps(_mm_rcp_ps(a), b));
	CHECK(f[0] >= 0.99f && f[0] <= 1.01f && f[3] == 0.5f, "rcp/max ps: %g %g", f[0], f[3]);
	CHECK(_mm_movemask_ps(_mm_cmplt_ps(a, _mm_set1_ps(2.5f))) == 0x3, "cmplt/movemask");

	/* SSE2: doubles and integers */
	__m128d d = _mm_set_pd(9.0, 16.0);
	double dd[2];
	_mm_storeu_pd(dd, _mm_sqrt_pd(d));
	CHECK(dd[0] == 4.0 && dd[1] == 3.0, "sqrt pd: %g %g", dd[0], dd[1]);
	__m128i i1 = _mm_set_epi32(1, 2, 3, 4), i2 = _mm_set_epi32(10, 20, 30, 40);
	int32_t r[4];
	_mm_storeu_si128((__m128i *)r, _mm_add_epi32(i1, i2));
	CHECK(r[0] == 44 && r[3] == 11, "paddd: %d %d", r[0], r[3]);
	_mm_storeu_si128((__m128i *)r, _mm_mullo_epi16(i1, i2));
	CHECK(r[0] == 160 && r[3] == 10, "pmullw: %d %d", r[0], r[3]);
	__m128i sat = _mm_adds_epu8(_mm_set1_epi8((char)250), _mm_set1_epi8(10));
	CHECK((uint8_t)_mm_cvtsi128_si32(sat) == 255, "paddusb saturates");
	CHECK(_mm_cvtsd_si32(_mm_set_sd(2.5)) == 2 && _mm_cvtsd_si32(_mm_set_sd(3.5)) == 4,
	      "cvtsd2si rounds to even");

	/* SSSE3: pshufb, the byte shuffle */
	uint8_t bytes[16], out[16];
	for (int i = 0; i < 16; i++)
		bytes[i] = (uint8_t)(i * 3);
	__m128i mask = _mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, (char)0x80);
	_mm_storeu_si128((__m128i *)out, _mm_shuffle_epi8(_mm_loadu_si128((__m128i *)bytes), mask));
	CHECK(out[0] == 0 && out[1] == 42 && out[15] == 0, "pshufb: %u %u %u", out[0], out[1], out[15]);

	/* MXCSR: round toward zero, then back */
	volatile float m27 = -2.7f;
	unsigned csr = _mm_getcsr();
	_mm_setcsr((csr & ~0x6000u) | 0x6000u);
	int rz = _mm_cvtss_si32(_mm_set_ss(m27));
	_mm_setcsr(csr);
	int rn = _mm_cvtss_si32(_mm_set_ss(m27));
	CHECK(rz == -2, "cvtss2si with round-to-zero: %d", rz);
	CHECK(rn == -3, "cvtss2si with round-to-nearest: %d", rn);

	/* x87 */
	long double ld = 1.0L / 3.0L;
	CHECK(close_to((double)(ld * 3.0L), 1.0, 1e-15), "long double 1/3*3 = %.20Lg", ld * 3.0L);
	CHECK(close_to(x87_fsin(0.5), 0.47942553860420301, 1e-15), "fsin(0.5) = %.17g", x87_fsin(0.5));
	CHECK(close_to(x87_fyl2x(8.0, 3.0), 9.0, 1e-15), "fyl2x: 3*log2(8) = %.17g", x87_fyl2x(8.0, 3.0));
	CHECK(close_to(x87_fsqrt_fpatan(1.0, 1.0), 0.88622692545275801, 1e-15), "sqrt(atan(1)) = %.17g",
	      x87_fsqrt_fpatan(1.0, 1.0));
	CHECK(close_to((double)sqrtl(2.0L), 1.4142135623730951, 1e-15), "sqrtl");
	volatile long double big = 12345678.75L;
	CHECK((long long)big == 12345678LL && llrintl(big) == 12345679LL, "fistp/fisttp: %lld %lld",
	      (long long)big, llrintl(big));

	printf("fp: double, SSE, SSE2, SSSE3, MXCSR and x87 checked\n");
	return x64_done();
}
