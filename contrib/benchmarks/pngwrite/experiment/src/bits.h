/* Private zlib benchmark experiment. See LICENSE.zlib. */
/* Experiment for the little-endian x86-64 benchmark only.
 * Accumulate up to 64 bits before emitting whole words. Lagging the
 * original word writer is safe for the overlaid symbol storage: no
 * pending write can reach further than the original at the same token.
 */
static void pack_symbols(deflate_state *s, const ct_data *ltree,
                         const ct_data *dtree) {
    uint64_t bits = s->bi_buf;
    unsigned used = (unsigned)s->bi_valid;
    Bytef *out = s->pending_buf + s->pending;
    const Bytef *in = s->sym_buf;
    const Bytef *end = in + s->sym_next;
    while (in < end) {
        unsigned dist = in[0] + ((unsigned)in[1] << 8);
        unsigned lc = in[2];
        in += 3;
        if (!dist) {
            bits |= (uint64_t)ltree[lc].Code << used;
            used += ltree[lc].Len;
        }
        else {
            unsigned len_code = _length_code[lc];
            const ct_data *len = ltree + len_code + LITERALS + 1;
            unsigned extras = (unsigned)extra_lbits[len_code];
            unsigned length = len->Len + extras;
            unsigned d = dist - 1;
            unsigned dc = d_code(d);
            unsigned de = (unsigned)extra_dbits[dc];
            uint64_t desc = len->Code;
            uint64_t distance = dtree[dc].Code;
            /* Up to 15+5+15+13 bits in one token. */
            if (used > 16) {
                uint16_t word = (uint16_t)bits;
                memcpy(out, &word, 2);
                out += 2;
                used -= 16;
                bits >>= 16;
            }
            if (extras)
                desc |= (uint64_t)(lc - base_length[len_code]) << len->Len;
            distance |= (uint64_t)(d - base_dist[dc]) << dtree[dc].Len;
            desc |= distance << length;
            bits |= desc << used;
            used += length + dtree[dc].Len + de;
        }
        if (used > 32) {
            uint32_t word = (uint32_t)bits;
            memcpy(out, &word, 4);
            out += 4;
            used -= 32;
            bits >>= 32;
        }
    }
    /* Leave one to sixteen bits for zlib's end-of-block code. */
    if (used > 16) {
        uint16_t word = (uint16_t)bits;
        memcpy(out, &word, 2);
        out += 2;
        used -= 16;
        bits >>= 16;
    }
    s->pending = (ulg)(out - s->pending_buf);
    s->bi_buf = (ush)bits;
    s->bi_valid = (int)used;
}
