/* Exact zlib 1.4 experiment, only in a private x86-64 benchmark build.
 * See LICENSE.zlib. Requires AVX-512F and AVX-512BW.
 *
 * Preserve zlib's search order, search limits, strict comparisons and tie
 * selection. Use this path only with at least MAX_MATCH bytes of real input
 * remaining, so no padding or speculative reads are needed.
 */
#include <immintrin.h>
#include <stdint.h>
#include <string.h>

static inline uint16_t read_two_bytes(const Bytef *p) {
    uint16_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

static inline int match_from_2(const Bytef *x, const Bytef *y) {
    unsigned i;
    /* The first two bytes already matched. Test the remaining 256. */
    for (i = 2; i < 258; i += 64) {
        __m512i a = _mm512_loadu_si512(x + i);
        __m512i b = _mm512_loadu_si512(y + i);
        uint64_t mismatch = _mm512_cmpneq_epi8_mask(a, b);
        if (mismatch != 0)
            return (int)i + __builtin_ctzll(mismatch);
    }
    return MAX_MATCH;
}

static inline uInt exact_full_match(deflate_state *s, IPos pos) {
    const Bytef *scan = s->window + s->strstart;
    const uint16_t start_pair = read_two_bytes(scan);
    const Posf *previous = s->prev;
    const uInt mask = s->w_mask;
    const IPos limit = s->strstart > MAX_DIST(s) ?
                       s->strstart - MAX_DIST(s) : NIL;
    int best = (int)s->prev_length;
    uint16_t end_pair = read_two_bytes(scan + best - 1);
    unsigned budget = s->max_chain_length;
    if (s->prev_length >= s->good_match)
        budget >>= 2;
    do {
        const Bytef *p = s->window + pos;
        int n;
        if ((read_two_bytes(p + best - 1) ^ end_pair) |
            (read_two_bytes(p) ^ start_pair))
            continue;
        n = match_from_2(scan, p);
        if (n > best) {
            s->match_start = pos;
            best = n;
            if (n >= s->nice_match)
                break;
            end_pair = read_two_bytes(scan + best - 1);
        }
    } while ((pos = previous[pos & mask]) > limit && --budget != 0);
    return (uInt)best;
}
