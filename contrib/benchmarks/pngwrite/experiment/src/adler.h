/* AVX-512 VNNI experiment for an isolated zlib 1.4 build. See LICENSE.zlib.
 * For each group of 64 input bytes, the second Adler sum increases by
 * 64 times the first sum on entry plus a weighted dot product of the
 * bytes with 64,63,...,1. Accumulate no more than 5504 bytes per reduction.
 */
#include <immintrin.h>
static inline void update_adler_vectors(unsigned long *s1, unsigned long *s2,
                                        const Bytef *p, unsigned blocks) {
    static const unsigned char multipliers[64] = {
        64,63,62,61,60,59,58,57,56,55,54,53,52,51,50,49,
        48,47,46,45,44,43,42,41,40,39,38,37,36,35,34,33,
        32,31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,
        16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1
    };
    __m512i weights = _mm512_loadu_si512(multipliers);
    __m512i ones = _mm512_set1_epi8(1);
    __m512i sums = _mm512_setzero_si512();
    __m512i dots = _mm512_setzero_si512();
    __m512i prefixes = _mm512_setzero_si512();
    unsigned i;
    for (i = 0; i < blocks; i++, p += 64) {
        __m512i data = _mm512_loadu_si512(p);
        prefixes = _mm512_add_epi32(prefixes, sums);
        dots = _mm512_dpbusd_epi32(dots, data, weights);
        sums = _mm512_dpbusd_epi32(sums, data, ones);
    }
    /* Horizontally reduce positive values before multiplying by 64. */
    *s2 += (*s1 * blocks + (unsigned)_mm512_reduce_add_epi32(prefixes)) * 64
           + (unsigned)_mm512_reduce_add_epi32(dots);
    *s1 += (unsigned)_mm512_reduce_add_epi32(sums);
    MOD(*s1);
    MOD(*s2);
}
