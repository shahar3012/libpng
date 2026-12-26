/* Exact-boundary private filter test. See instrument.py --guard.
 * Distributed under the libpng license, see png.h.
 */
#define _GNU_SOURCE
#include "pngpriv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define CAP 65584
static png_byte *maps[4], expected[5][CAP];
static size_t span, rowbytes;
static unsigned int seed = 77, width, pixel, mode, mask, wanted;
static unsigned long calls;
static png_byte *out;

static void
fail(const char *why)
{
   fprintf(stderr, "%s, width=%u, bpp=%u, mode=%u, mask=%u, expected=%u\n", why,
           width, pixel, mode, mask, wanted);
   exit(1);
}

static void
init_guards(void)
{
   size_t page = (size_t)sysconf(_SC_PAGESIZE);
   int i;
   span = ((CAP + page - 1) / page) * page;
   for (i = 0; i < 4; ++i)
   {
      png_byte *p = mmap(NULL, span + 2 * page, PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (p == MAP_FAILED || mprotect(p + page, span, PROT_READ | PROT_WRITE))
         fail("guard allocation");
      maps[i] = p + page;
   }
}

void
observe_row(png_struct *pp, const png_byte *p, size_t n)
{
   (void)pp;
   if (n != rowbytes + 1 || p != out || *p != wanted ||
       memcmp(p + 1, expected[wanted], rowbytes))
      fail("filter result or buffer differs");
   ++calls;
}

static int
paeth(int a, int b, int c)
{
   int p = a + b - c, da = abs(p - a), db = abs(p - b), dc = abs(p - c);
   if (da <= db && da <= dc)
      return a;
   return db <= dc ? b : c;
}

static void
exercise(unsigned int w)
{
   png_struct pp;
   png_row_info ri;
   png_byte *row, *prev, *r0, *r1;
   size_t score[5] = {0};
   size_t i, n = w * pixel;
   unsigned int k;
   if (!w || n + 1 > CAP)
      return;
   width = w;
   rowbytes = n;
   memset(&pp, 0, sizeof pp);
   memset(&ri, 0, sizeof ri);
   row = maps[0] + ((mode & 1) ? span - n - 1 : 0);
   prev = maps[1] + ((mode & 1) ? span - n - 1 : 0);
   r0 = maps[2] + ((mode & 1) ? span - n - 1 : 0);
   r1 = maps[3] + ((mode & 1) ? span - n - 1 : 0);
   row[0] = prev[0] = 0;
   pp.row_number = mode < 2 ? 0 : 1;
   for (i = 0; i < n; ++i)
   {
      int a, b, c, v;
      int pred[5];
      seed = seed * 1664525U + 1013904223U;
      v = (int)(seed >> 24);
      b = pp.row_number ? (int)((seed >> 8) & 255) : 0;
      switch (mode / 2)
      {
         case 2:
            v = b;
            break;
         case 3:
            v = 0;
            break;
         case 4:
            v = (i % pixel) ? 255 : 128;
            b = (int)(i * 5 % 256);
            break;
         case 5:
            v = (int)((i / pixel) & 255);
            b = v ? v - 1 : 255;
            break;
         case 6:
            v = 128;
            b = 0;
            break;
      }
      row[i + 1] = (png_byte)v;
      prev[i + 1] = (png_byte)b;
      a = i < pixel ? 0 : row[i + 1 - pixel];
      c = i < pixel ? 0 : prev[i + 1 - pixel];
      pred[0] = 0;
      pred[1] = a;
      pred[2] = b;
      pred[3] = (a + b) / 2;
      pred[4] = paeth(a, b, c);
      for (k = 0; k < 5; ++k)
      {
         unsigned int diff = (png_byte)(v - pred[k]);
         expected[k][i] = (png_byte)diff;
         score[k] += diff < 128 ? diff : 256 - diff;
      }
   }
   ri.width = w;
   ri.rowbytes = n;
   ri.pixel_depth = (png_byte)(pixel * 8);
   for (mask = 1; mask < 32; ++mask)
   {
      unsigned int trial = mask & 30U;
      int fixed = (mask & (mask - 1U)) == 0;
      size_t minimum = PNG_SIZE_MAX - 256;
      png_byte *tryrow = trial ? r0 : NULL;
      png_byte *tstrow = (trial & (trial - 1U)) || mode >= 14 ? r1 : NULL;
      pp.row_buf = row;
      pp.prev_row = (mask & 28U) || mode >= 14 ? prev : NULL;
      pp.try_row = tryrow;
      pp.tst_row = tstrow;
      pp.do_filter = (png_byte)(mask * PNG_FILTER_NONE);
      out = NULL;
      for (k = 0; k < 5; ++k)
         if ((mask & (1U << k)) && score[k] < minimum)
         {
            minimum = score[k];
            wanted = k;
            out = k ? tryrow : row;
            if (k && !fixed && tstrow)
            {
               tryrow = tstrow;
               tstrow = out;
            }
         }
      png_write_find_filter(&pp, &ri);
      if (pp.try_row != tryrow || pp.tst_row != tstrow)
         fail("incorrect ownership after write");
   }
}

int
main(void)
{
   static const unsigned int edges[] = {16,   32,   64,    96,    128,
                                        192,  256,  512,   1024,  2048,
                                        4096, 8192, 16384, 32768, 65536};
   unsigned int i;
   int d;
   init_guards();
   for (pixel = 1; pixel <= 8; ++pixel)
   {
      if (pixel == 5 || pixel == 7)
         continue;
      for (mode = 0; mode < 16; ++mode)
      {
         for (i = 1; i <= 139; ++i)
            exercise(i);
         for (i = 0; i < sizeof edges / sizeof edges[0]; ++i)
            for (d = -2; d <= 2; ++d)
            {
               int w = (int)(edges[i] / pixel) + d;
               if (w > 0)
                  exercise((unsigned int)w);
            }
      }
   }
   printf("Verified %lu private filter calls at protected boundaries\n", calls);
   return 0;
}
