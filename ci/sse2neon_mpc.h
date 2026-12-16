/* x86 SIMD on 64-bit ARM for plugin builds: the maintained sse2neon (MIT, github.com/DLTcollab/sse2neon)
 * plus the few MMX intrinsics it lacks that module packs use. */
#pragma once
#include "sse2neon.h"

static inline __m64 _mm_and_si64(__m64 a, __m64 b) { return vand_s64(a, b); }
static inline __m64 _mm_andnot_si64(__m64 a, __m64 b) { return vbic_s64(b, a); }  /* (~a) & b */
static inline __m64 _mm_or_si64(__m64 a, __m64 b) { return vorr_s64(a, b); }
static inline __m64 _mm_xor_si64(__m64 a, __m64 b) { return veor_s64(a, b); }
static inline __m64 _mm_set1_pi16(short w) { return vreinterpret_s64_s16(vdup_n_s16(w)); }
