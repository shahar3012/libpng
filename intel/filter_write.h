/* Private write filter primitives. Included once for each x86 vector width.
 * Distributed under the libpng license, see png.h.
 */
#if PNG_W_BYTES == 64
#  define PNG_W_VECTOR __m512i
#  define PNG_W_OP(op) _mm512_##op
#  define PNG_W_ZERO() _mm512_setzero_si512()
#  define PNG_W_AND(a,b) _mm512_and_si512(a,b)
#  define PNG_W_XOR(a,b) _mm512_xor_si512(a,b)
#elif PNG_W_BYTES == 32
#  define PNG_W_VECTOR __m256i
#  define PNG_W_OP(op) _mm256_##op
#  define PNG_W_ZERO() _mm256_setzero_si256()
#  define PNG_W_AND(a,b) _mm256_and_si256(a,b)
#  define PNG_W_XOR(a,b) _mm256_xor_si256(a,b)
#else
#  define PNG_W_VECTOR __m128i
#  define PNG_W_OP(op) _mm_##op
#  define PNG_W_ZERO() _mm_setzero_si128()
#  define PNG_W_AND(a,b) _mm_and_si128(a,b)
#  define PNG_W_XOR(a,b) _mm_xor_si128(a,b)
#endif

#define PNG_W_SUB(a,b) PNG_W_OP(sub_epi8)(a,b)
#define PNG_W_ACC PNG_W_VECTOR

/* Fixed-size copies become unaligned vector instructions without
 * casting a byte pointer to a more strictly aligned pointer type.
 */
static PNG_W_INLINE PNG_W_VECTOR
PNG_W_NAME(png_wload)(const png_byte *p)
{
   PNG_W_VECTOR v;
   memcpy(&v, p, sizeof v);
   return v;
}

static PNG_W_INLINE void
PNG_W_NAME(png_wstore)(png_byte *p, PNG_W_VECTOR v)
{
   memcpy(p, &v, sizeof v);
}

#define PNG_W_LOAD(p) PNG_W_NAME(png_wload)(p)
#define PNG_W_STORE(p,v) PNG_W_NAME(png_wstore)(p,v)

static PNG_W_INLINE PNG_W_VECTOR
PNG_W_NAME(png_wavg)(PNG_W_VECTOR a, PNG_W_VECTOR b)
{
   /* PAVGB rounds up. Subtract one for odd sums. */
   return PNG_W_SUB(PNG_W_OP(avg_epu8)(a, b),
       PNG_W_AND(PNG_W_XOR(a, b), PNG_W_OP(set1_epi8)(1)));
}

/* Let lo = min(a,b), hi = max(a,b), x = max(c-lo,0), y = max(hi-c,0).
 * Outside [lo,hi] Paeth picks the opposite endpoint. Inside, the distances
 * for hi, lo and c are x, y and |x-y|. Thus hi wins if 2*x <= y, lo wins
 * if 2*y <= x, and c wins otherwise. Equality must favor the endpoint.
 * Since x+y <= 255, saturating a double cannot create a false tie.
 */
static PNG_W_INLINE PNG_W_VECTOR
PNG_W_NAME(png_wpaeth)(PNG_W_VECTOR a, PNG_W_VECTOR b, PNG_W_VECTOR c)
{
   PNG_W_VECTOR lo = PNG_W_OP(min_epu8)(a, b);
   PNG_W_VECTOR hi = PNG_W_OP(max_epu8)(a, b);
   PNG_W_VECTOR x = PNG_W_OP(subs_epu8)(c, lo);
   PNG_W_VECTOR y = PNG_W_OP(subs_epu8)(hi, c);
   PNG_W_VECTOR xx = PNG_W_OP(adds_epu8)(x, x);
   PNG_W_VECTOR yy = PNG_W_OP(adds_epu8)(y, y);

#if PNG_W_BYTES == 64
   PNG_W_VECTOR v = _mm512_mask_mov_epi8(c,
       _mm512_cmple_epu8_mask(xx, y), hi);
   return _mm512_mask_mov_epi8(v, _mm512_cmple_epu8_mask(yy, x), lo);
#else
   /* Move from c to the selected endpoint by +y or -x. */
   PNG_W_VECTOR to_hi = PNG_W_OP(cmpeq_epi8)(PNG_W_OP(min_epu8)(xx, y), xx);
   PNG_W_VECTOR to_lo = PNG_W_OP(cmpeq_epi8)(PNG_W_OP(min_epu8)(yy, x), yy);
   return PNG_W_SUB(PNG_W_OP(add_epi8)(c, PNG_W_AND(to_hi, y)),
       PNG_W_AND(to_lo, x));
#endif
}

static PNG_W_INLINE PNG_W_ACC
PNG_W_NAME(png_wadd)(PNG_W_ACC sum, PNG_W_VECTOR v)
{
   PNG_W_VECTOR z = PNG_W_ZERO();
   /* Treat the result as unsigned, in particular abs(0x80) == 128. */
#if PNG_W_BYTES == 16
   v = _mm_min_epu8(v, _mm_sub_epi8(z, v));
#else
   v = PNG_W_OP(abs_epi8)(v);
#endif
   return PNG_W_OP(add_epi64)(sum, PNG_W_OP(sad_epu8)(v, z));
}

static PNG_W_INLINE unsigned int
PNG_W_NAME(png_wsum)(PNG_W_ACC sum)
{
   /* The reduced sum of at most 129 vectors fits in 32 bits. */
#if PNG_W_BYTES == 64
   return (unsigned int)_mm512_reduce_add_epi64(sum);
#else
#  if PNG_W_BYTES == 32
   __m128i v = _mm_add_epi64(_mm256_castsi256_si128(sum),
       _mm256_extracti128_si256(sum, 1));
#  else
   __m128i v = sum;
#  endif
   return (unsigned int)_mm_cvtsi128_si32(_mm_add_epi64(v,
       _mm_srli_si128(v, 8)));
#endif
}

#include "../pngwfilter.h"

#undef PNG_W_OP
#undef PNG_W_XOR
