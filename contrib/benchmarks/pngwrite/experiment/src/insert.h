/* Private zlib benchmark experiment. See LICENSE.zlib. */
/* Keep rolling state in registers during an insertion run.
             * Any skipped positions beyond max_insert advance strstart
             * without changing the hash, as in the original loop.
             */
            {
                unsigned start = s->strstart;
                unsigned finish = start + s->prev_length;
                unsigned end = finish < max_insert ? finish : max_insert;
                unsigned h = s->ins_h;
                unsigned shift = s->hash_shift, hmask = s->hash_mask;
                unsigned wmask = s->w_mask;
                const Bytef *window = s->window;
                Posf *heads = s->head, *prev = s->prev;
                while (start < end) {
                    ++start;
                    h = ((h << shift) ^ window[start+2]) & hmask;
                    prev[start & wmask] = heads[h];
                    heads[h] = (Pos)start;
                }
                s->ins_h = h;
                s->strstart = finish;
                s->prev_length = 0;
            }
