
            /* A distance-one match repeats a single byte. All but the
             * last two new triples stay inside the match. After the first
             * three updates the rolling hash is at a fixed point, even
             * if its initial value was arbitrary. Each further insertion
             * links directly to the preceding position. Split at ring
             * wrap and leave both trailing triples to the original loop.
             */
            if (s->prev_length >= 20 && s->prev_match + 2 == s->strstart &&
                max_insert >= s->strstart + s->prev_length - 2) {
                unsigned j, left;
                for (j = 0; j < 3; ++j) {
                    ++s->strstart;
                    INSERT_STRING(s, s->strstart, hash_head);
                }
                left = s->prev_length - 5;
                while (left) {
                    unsigned k = (s->strstart + 1) & s->w_mask;
                    unsigned count = s->w_size - k;
                    Posf *out = s->prev + k;
                    if (count > left)
                        count = left;
                    for (j = 0; j < count; ++j)
                        out[j] = (Pos)(s->strstart + j);
                    s->strstart += count;
                    left -= count;
                }
                s->head[s->ins_h] = (Pos)s->strstart;
                s->prev_length = 2;
            }
