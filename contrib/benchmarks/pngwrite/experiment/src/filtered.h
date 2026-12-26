/* Additional private zlib 1.4 experiment. See LICENSE.zlib.
 *
 * deflate_slow discards matches of length 5 or shorter for Z_FILTERED.
 * If nice_match is at least 6, none of these short matches terminates
 * the search. They cannot change the chain budget either, since zlib
 * computes that from the previous length before traversing the chain.
 * Use 5 as the minimum score and test the first and last four required
 * bytes. All successful matches still need a full byte comparison.
 */
static inline uint32_t read_four_bytes(const Bytef *p) {
    uint32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

static inline uInt filtered_match(deflate_state *s, IPos pos) {
    const Bytef *scan = s->window + s->strstart;
    const uint32_t first = read_four_bytes(scan);
    const Posf *previous = s->prev;
    const uInt mask = s->w_mask;
    const IPos limit = s->strstart > MAX_DIST(s) ?
                       s->strstart - MAX_DIST(s) : NIL;
    int best = s->prev_length < 5 ? 5 : (int)s->prev_length;
    uint32_t last = read_four_bytes(scan + best - 3);
    unsigned budget = s->max_chain_length;

    if (s->prev_length >= s->good_match)
        budget >>= 2;
    do {
        const Bytef *p = s->window + pos;
        int n;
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
    return best == 5 ? MIN_MATCH - 1 : (uInt)best;
}
