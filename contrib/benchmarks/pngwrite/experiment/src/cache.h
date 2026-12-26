/* Private zlib benchmark experiment. See LICENSE.zlib. */
/* Cache only complete 128-entry chains. The cache is private to a single
 * invocation of deflate_slow and discarded on any window refill. A nonzero
 * absolute position identifies the same chain as long as it is in range.
 */
#define SLOT_BITS 5
#define SLOTS (1U << SLOT_BITS)
#define REFRESH 16
typedef struct {
    Pos start[SLOTS];
    Pos entries[SLOTS][128];
} cached_chains;

static inline uInt cached_match(deflate_state *s, IPos pos, cached_chains *cache) {
    const Bytef *scan = s->window + s->strstart;
    const uint32_t first = read_four_bytes(scan);
    const Posf *previous = s->prev;
    const uInt mask = s->w_mask;
    const IPos limit = s->strstart > MAX_DIST(s) ?
                       s->strstart - MAX_DIST(s) : NIL;
    int best = s->prev_length < 5 ? 5 : (int)s->prev_length;
    uint32_t last = read_four_bytes(scan + best - 3);
    unsigned budget = s->max_chain_length;
    unsigned slot = (s->ins_h * 2654435769U) >> (32 - SLOT_BITS);
    IPos old = cache->start[slot];
    Pos fresh[128];
    unsigned count = 0;
    if (s->prev_length >= s->good_match)
        budget >>= 2;
    do {
        const Bytef *p;
        int n;
        if (pos == old) {
            Pos *block = cache->entries[slot];
            unsigned initial_budget = budget;
            if (count >= REFRESH && budget + count == 128) {
                memmove(block + count, block, budget * sizeof(Pos));
                memcpy(block, fresh, count * sizeof(Pos));
                cache->start[slot] = fresh[0];
                block += count;
            }
            old = 0;
            /* Each original chain is descending, so a block whose
             * last position is in range can be checked together. Any
             * improvement must match the last four bytes of the old
             * best length plus one. Recheck the current best for each
             * survivor, visiting lanes from newest to oldest.
             */
            while (budget >= 16 && block[15] > limit) {
                __m256i u = _mm256_loadu_si256((const __m256i_u *)block);
                __m512i loc = _mm512_cvtepu16_epi32(u);
                __m512i v = _mm512_i32gather_epi32(loc,
                                  s->window + (best - 3), 1);
                unsigned candidates = _mm512_cmpeq_epi32_mask(v,
                                          _mm512_set1_epi32((int)last));
                while (candidates) {
                    IPos here = block[__builtin_ctz(candidates)];
                    p = s->window + here;
                    candidates &= candidates - 1;
                    if ((read_four_bytes(p + best - 3) ^ last) |
                        (read_four_bytes(p) ^ first))
                        continue;
                    n = match_from_2(scan, p);
                    if (n > best) {
                        s->match_start = here;
                        best = n;
                        if (n >= s->nice_match)
                            return (uInt)best;
                        last = read_four_bytes(scan + best - 3);
                    }
                }
                budget -= 16;
                if (!budget)
                    return best == 5 ? MIN_MATCH - 1 : (uInt)best;
                block += 16;
            }
            pos = *block;
            if (pos <= limit && (count != 0 || initial_budget != budget))
                break;
        }
        fresh[count++] = (Pos)pos;
        p = s->window + pos;
        if ((read_four_bytes(p + best - 3) ^ last) |
            (read_four_bytes(p) ^ first))
            continue;
        n = match_from_2(scan, p);
        if (n > best) {
            s->match_start = pos;
            best = n;
            if (n >= s->nice_match)
                break;
            last = read_four_bytes(scan + best - 3);
        }
    } while ((pos = previous[pos & mask]) > limit && --budget != 0);
    /* Partial searches cannot establish a full chain. */
    if (count == 128) {
        memcpy(cache->entries[slot], fresh, sizeof fresh);
        cache->start[slot] = fresh[0];
    }
    return best == 5 ? MIN_MATCH - 1 : (uInt)best;
}
