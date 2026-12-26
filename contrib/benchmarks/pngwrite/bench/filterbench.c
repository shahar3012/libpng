/* Isolated encoder filter benchmark. Build with instrument.py --kernel.
 * Prevent dead store elimination via an opaque final row consumer, keeping
 * the same set of raw row pairs in L1/L2 for all implementations.
 * Distributed under the libpng license, see png.h.
 */
#define _POSIX_C_SOURCE 200809L
#include "pngpriv.h"
#include <time.h>
#include <stdint.h>

static uint64_t
ns(void)
{
   struct timespec t;
   if (clock_gettime(CLOCK_MONOTONIC, &t))
      abort();
   return (uint64_t)t.tv_sec * 1000000000U + t.tv_nsec;
}

static unsigned long checksum;

void
observe_row(png_struct *pp, const png_byte *p, size_t n)
{
   (void)pp;
   checksum += p[0] + p[1] + p[n / 2] + p[n - 1];
}

static unsigned int seed;

static unsigned char
random_byte(void)
{
   seed = seed * 1664525U + 1013904223U;
   return (unsigned char)(seed >> 24);
}

static unsigned char *photo;
static unsigned int width, height;

static void
read_photo(const char *name)
{
   png_image im;
   memset(&im, 0, sizeof im);
   im.version = PNG_IMAGE_VERSION;
   if (!png_image_begin_read_from_file(&im, name))
      abort();
   im.format = PNG_FORMAT_RGBA;
   width = im.width;
   height = im.height;
   photo = malloc(PNG_IMAGE_SIZE(im));
   if (!photo || !png_image_finish_read(&im, NULL, photo, 0, NULL))
      abort();
   png_image_free(&im);
}

static const char *patterns[] = {"zero",  "repeated", "noise", "edges",
                                 "photo", "ramp",     "sparse"};

static void
sample(int pattern, unsigned int bpp, unsigned int n, int mask,
       unsigned int budget)
{
   png_struct pp;
   png_row_info ri;
   unsigned int k, i, step = n + 1, count = 16, turns = budget / n + 1;
   unsigned char *rows = malloc((count + 1) * step);
   uint64_t start, elapsed;
   if (!rows)
      abort();
   seed = 5555;
   memset(&pp, 0, sizeof pp);
   memset(&ri, 0, sizeof ri);
   ri.pixel_depth = (png_byte)(bpp * 8);
   ri.rowbytes = n;
   ri.width = n / bpp;
   pp.do_filter = (png_byte)mask;
   pp.row_number = 1;
   pp.tst_row = malloc(step);
   pp.try_row = malloc(step);
   if (!pp.tst_row || !pp.try_row)
      abort();
   for (k = 0; k <= count; ++k)
   {
      unsigned char *r = rows + k * step;
      r[0] = 0;
      for (i = 0; i < n; ++i)
      {
         switch (pattern)
         {
            case 0:
               r[1 + i] = 0;
               break;
            case 1:
               r[1 + i] = k ? rows[1 + i] : random_byte();
               break;
            case 2:
               r[1 + i] = random_byte();
               break;
            case 3:
               r[1 + i] = (i / bpp + k) % 2 ? 127 : 255;
               break;
            case 4:
               r[1 + i] = photo[4 * (width * ((height / 2 + k) % height) +
                                     (i / bpp + width / 4) % width) +
                                i % bpp % 4];
               break;
            case 5:
               r[1 + i] = (png_byte)(i / bpp + 2 * k);
               break;
            case 6:
               r[1 + i] = (i / bpp) % 211 < 8 ? random_byte() : 195;
               break;
         }
      }
   }
   checksum = 0;
   for (i = 0; i < 16; ++i)
   {
      pp.prev_row = rows + i * step;
      pp.row_buf = pp.prev_row + step;
      png_write_find_filter(&pp, &ri);
   }
   start = ns();
   for (i = 0; i < turns; ++i)
   {
      pp.prev_row = rows + (i & 15U) * step;
      pp.row_buf = pp.prev_row + step;
      png_write_find_filter(&pp, &ri);
   }
   elapsed = ns() - start;
   printf("%s,%u,%u,%u,%u,%llu,%lu\n", patterns[pattern], bpp, n, mask, turns,
          (unsigned long long)elapsed, checksum);
   free(pp.try_row);
   free(pp.tst_row);
   free(rows);
}

int
main(int argc, char **argv)
{
   static const unsigned int sizes[] = {
       3,    8,    12,   16,   19,    20,    23,    24,   31,  32,   35,
       36,   39,   40,   48,   60,    64,    67,    68,   72,  81,   96,
       124,  128,  132,  192,  256,   384,   512,   576,  768, 1024, 1536,
       2048, 3000, 4096, 8192, 12000, 16384, 32768, 65536};
   unsigned int i, bpp, budget = 262144;
   int pattern, mask = PNG_ALL_FILTERS;
   if (argc < 2)
      return 2;
   read_photo(argv[1]);
   if (argc >= 3)
      budget = atoi(argv[2]);
   if (argc >= 4)
      mask = atoi(argv[3]);
   puts("pattern,bpp,bytes,mask,turns,elapsed_ns,checksum");
   for (bpp = 1; bpp <= 8; ++bpp)
   {
      if (argc < 5 && bpp != 3 && bpp != 4)
         continue;
      if (bpp == 5 || bpp == 7)
         continue;
      for (i = 0; i < sizeof sizes / sizeof sizes[0]; ++i)
      {
         unsigned int bytes = sizes[i] - sizes[i] % bpp;
         if (bytes <= bpp || (i && bytes == sizes[i - 1] - sizes[i - 1] % bpp))
            continue;
         for (pattern = 0; pattern < 7; ++pattern)
            sample(pattern, bpp, bytes, mask, budget);
      }
   }
   free(photo);
   return 0;
}
