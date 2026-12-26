/* Independent PNG stream and lossless native sample comparison for the
 * corpus benchmark. Requires only zlib. Retains hidden RGB, packed samples,
 * palette indices and low bytes of 16-bit values. It compares pass rows
 * directly because the benchmark preserves IHDR, including Adam7.
 * Distributed under the libpng license, see png.h.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <zlib.h>

typedef unsigned char byte;

struct png
{
   byte *data, *idat, *ihdr, *plte, *trns, *raw;
   size_t compressed, plte_size, trns_size, len;
   unsigned w, h, bits, interlace;
};

static const char *current;
static unsigned long long pixels, rawbytes, files, total;

static void
check(int good, const char *why)
{
   if (!good)
   {
      fprintf(stderr, "%s: %s\n", current, why);
      exit(1);
   }
}

static unsigned
be32(const byte *p)
{
   return ((unsigned)p[0] << 24) + ((unsigned)p[1] << 16) +
          ((unsigned)p[2] << 8) + p[3];
}

static unsigned
passsize(unsigned n, unsigned start, unsigned step)
{
   return n > start ? 1 + (n - start - 1) / step : 0;
}

static int
paeth(int a, int b, int c)
{
   int x = a + b - c;
   int da = abs(x - a), db = abs(x - b), dc = abs(x - c);
   if (da <= db && da <= dc)
      return a;
   return db <= dc ? b : c;
}

static size_t
passes(struct png *p, int decode)
{
   static const unsigned xstart[] = {0, 4, 0, 2, 0, 1, 0, 0};
   static const unsigned ystart[] = {0, 0, 4, 0, 2, 0, 1, 0};
   static const unsigned xstep[] = {8, 8, 4, 4, 2, 2, 1, 1};
   static const unsigned ystep[] = {8, 8, 8, 4, 4, 2, 2, 1};
   unsigned pass, end = p->interlace ? 7 : 8, bpp = (p->bits + 7) / 8;
   size_t pos = 0;
   for (pass = p->interlace ? 0 : 7; pass < end; ++pass)
   {
      unsigned w = passsize(p->w, xstart[pass], xstep[pass]);
      unsigned h = passsize(p->h, ystart[pass], ystep[pass]);
      size_t bytes = ((size_t)w * p->bits + 7) / 8;
      unsigned y;
      byte *prev = NULL;
      if (!w || !h)
         continue;
      check(h <= (UINT_MAX - pos) / (bytes + 1), "oversized image");
      if (!decode)
      {
         pos += h * (bytes + 1);
         continue;
      }
      for (y = 0; y < h; ++y)
      {
         size_t j;
         byte *row = p->raw + pos + 1;
         int f = p->raw[pos];
         check(f <= 4, "bad filter");
         p->raw[pos] = 0;
         if (f)
            for (j = 0; j < bytes; ++j)
            {
               int a = j >= bpp ? row[j - bpp] : 0;
               int b = prev ? prev[j] : 0;
               int c = (prev && j >= bpp) ? prev[j - bpp] : 0;
               int pred = f == 1   ? a
                          : f == 2 ? b
                          : f == 3 ? (a + b) / 2
                                   : paeth(a, b, c);
               row[j] = (byte)(row[j] + pred);
            }
         prev = row;
         pos += bytes + 1;
      }
      /* Unused low bits do participate in prediction on later rows. */
      if ((w * p->bits) % 8)
      {
         size_t j = pos - 1;
         byte mask = (byte)(255U << (8 - (w * p->bits) % 8));
         for (y = 0; y < h; ++y, j -= bytes + 1)
            p->raw[j] &= mask;
      }
   }
   return pos;
}

static void
read_file(struct png *p, const char *path, int output)
{
   static const unsigned channels[] = {1, 0, 3, 1, 2, 0, 4};
   FILE *f;
   long size;
   size_t n, pos;
   z_stream z;
   int state = 0;
   current = path;
   memset(p, 0, sizeof *p);
   f = fopen(path, "rb");
   check(f != NULL, "open");
   check(!fseek(f, 0, SEEK_END) && (size = ftell(f)) >= 45, "size");
   n = (size_t)size;
   check(n <= UINT_MAX, "unexpectedly large test file");
   rewind(f);
   p->data = malloc(n);
   p->idat = malloc(n);
   check(p->data && p->idat && fread(p->data, 1, n, f) == n && !fclose(f),
         "read");
   check(!memcmp(p->data, "\211PNG\r\n\032\n", 8), "signature");
   for (pos = 8; pos + 12 <= n;)
   {
      byte *type = p->data + pos + 4, *d = type + 4;
      unsigned length = be32(type - 4);
      check(length <= n - pos - 12, "chunk size");
      check(crc32(0, type, length + 4) == be32(d + length), "CRC");
      if (!memcmp(type, "IHDR", 4))
      {
         check(!state && length == 13, "IHDR");
         p->ihdr = d;
         p->w = be32(d);
         p->h = be32(d + 4);
         check(p->w && p->h && p->w <= 1000000 && p->h <= 1000000 &&
                   d[9] <= 6 && channels[d[9]] && d[8] > 0 && d[8] <= 16 &&
                   !d[10] && !d[11] && d[12] <= 1,
               "geometry");
         p->bits = d[8] * channels[d[9]];
         p->interlace = d[12];
         state = 1;
      }
      else if (!memcmp(type, "PLTE", 4))
      {
         check(state == 1 && !p->plte && length <= 768 && length % 3 == 0,
               "PLTE");
         p->plte = d;
         p->plte_size = length;
      }
      else if (!memcmp(type, "tRNS", 4))
      {
         check(state == 1 && !p->trns, "tRNS");
         p->trns = d;
         p->trns_size = length;
      }
      else if (!memcmp(type, "IDAT", 4))
      {
         check(state == 1 || state == 2, "IDAT order");
         memcpy(p->idat + p->compressed, d, length);
         p->compressed += length;
         state = 2;
      }
      else if (!memcmp(type, "IEND", 4))
      {
         check((state == 2 || state == 3) && length == 0, "IEND");
         if (!output && pos + 12 < n)
         {
            fprintf(stderr, "%s: ignoring %zu source bytes after IEND\n", path,
                    n - pos - 12);
            n = pos + 12;
         }
         check(pos + 12 == n, "trailing output data");
         state = 4;
      }
      else
      {
         check(state >= 1 && (type[0] & 32) && !output, "unexpected chunk");
         if (state == 2)
            state = 3;
      }
      pos += length + 12;
   }
   check(state == 4 && pos == n && p->compressed, "incomplete image");
   p->len = passes(p, 0);
   check(p->len < UINT_MAX, "output size");
   p->raw = malloc(p->len + 1);
   check(p->raw != NULL, "buffer");
   memset(&z, 0, sizeof z);
   check(inflateInit(&z) == Z_OK, "init");
   z.next_in = p->idat;
   z.avail_in = (uInt)p->compressed;
   z.next_out = p->raw;
   z.avail_out = (uInt)p->len + 1;
   check(inflate(&z, Z_FINISH) == Z_STREAM_END && z.avail_in == 0 &&
             z.total_out == p->len && inflateEnd(&z) == Z_OK,
         "zlib stream");
   check(passes(p, 1) == p->len, "decoded length");
   if (output)
      total += n;
}

static void
release(struct png *p)
{
   free(p->idat);
   free(p->data);
   free(p->raw);
}

int
main(int argc, char **argv)
{
   int i;
   if (argc < 3)
      return 2;
   for (i = 2; i < argc; ++i)
   {
      struct png a, b;
      char path[4096];
      const char *name = strrchr(argv[i], '/');
      int len = snprintf(path, sizeof path, "%s/%s", argv[1],
                         name ? name + 1 : argv[i]);
      if (len < 0 || (size_t)len >= sizeof path)
         return 2;
      read_file(&a, argv[i], 0);
      read_file(&b, path, 1);
      check(!memcmp(a.ihdr, b.ihdr, 13), "IHDR changed");
      if (a.ihdr[9] == 3)
         check(a.plte && a.plte_size == b.plte_size &&
                   !memcmp(a.plte, b.plte, a.plte_size),
               "palette changed");
      check(a.trns_size == b.trns_size &&
                (!a.trns_size || !memcmp(a.trns, b.trns, a.trns_size)),
            "transparency changed");
      check(a.len == b.len && !memcmp(a.raw, b.raw, a.len), "sample changed");
      pixels += (uint64_t)a.w * a.h;
      rawbytes += a.len;
      ++files;
      release(&a);
      release(&b);
   }
   printf("Verified %llu PNGs, %llu pixels, %llu inflated bytes, %llu file "
          "bytes\n",
          files, pixels, rawbytes, total);
   return 0;
}
