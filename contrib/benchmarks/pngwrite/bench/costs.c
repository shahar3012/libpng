/* Reconstruct default writer decisions from captured input to deflate.
 * This is an offline work model for the two pinned libpng parents.
 * Use trusted captures from trace.py. Distributed under the libpng license.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char byte;
typedef unsigned long long count;
static const char *file;

static void
check(int ok, const char *why)
{
   if (!ok)
   {
      fprintf(stderr, "%s: %s\n", file, why);
      exit(1);
   }
}

static uint32_t
word(const byte *p)
{
   return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
          ((uint32_t)p[2] << 8) | p[3];
}

static int
predict(int k, int a, int b, int c)
{
   int p, da, db, dc;
   switch (k)
   {
      case 0:
         return 0;
      case 1:
         return a;
      case 2:
         return b;
      case 3:
         return (a + b) / 2;
      default:
         p = a + b - c;
         da = abs(p - a);
         db = abs(p - b);
         dc = abs(p - c);
         return da <= db && da <= dc ? a : db <= dc ? b : c;
   }
}

struct stats
{
   count rows, bytes, bypass, ties, perfect, repeated, first, unpruned;
   count visits[5];
};

static void
row(struct stats *s, byte *r, const byte *prev, size_t n, size_t bpp, int mask,
    int chosen, int first)
{
   size_t i;
   int k, best = 0, nties = 0;
   count min = UINT64_MAX;
   check(chosen <= 4, "filter");
   ++s->rows;
   s->bytes += n;
   if (mask == 1)
   {
      check(chosen == 0, "unexpected active filter");
      ++s->bypass;
      return;
   }
   for (i = 0; i < n; ++i)
      r[i] = (byte)(r[i] + predict(chosen, i >= bpp ? r[i - bpp] : 0, prev[i],
                                   i >= bpp ? prev[i - bpp] : 0));
   s->first += first;
   if (!first && !memcmp(r, prev, n))
      ++s->repeated;
   for (k = 0; k <= 4; k++)
   {
      count sum = 0;
      size_t stop = n;
      if (!(mask & (1 << k)))
         continue;
      s->unpruned += n;
      for (i = 0; i < n; ++i)
      {
         int p = predict(k, i >= bpp ? r[i - bpp] : 0, prev[i],
                         i >= bpp ? prev[i - bpp] : 0);
         unsigned int residual = (byte)(r[i] - p);
         sum += residual < 128 ? residual : 256 - residual;
         /* The parent tests '>' after the prefix. Up has no prefix.
          * Keep scoring after that point only to detect true ties.
          */
         if (sum > min && stop == n && (k == 2 || i >= bpp))
            stop = i + 1;
      }
      s->visits[k] += stop;
      if (sum < min)
      {
         best = k;
         min = sum;
         nties = 1;
      }
      else if (sum == min)
         ++nties;
   }
   check(best == chosen, "different best filter");
   if (nties > 1)
      ++s->ties;
   if (min == 0)
      ++s->perfect;
}

static void
inspect(const char *root, const char *path)
{
   static const unsigned channels[7] = {1, 0, 3, 1, 2, 0, 4};
   static const unsigned char pass[8][4] = {
       {0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
       {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}, {0, 0, 1, 1}};
   char name[4096];
   byte h[32], *r, *prev;
   struct stats s = {0};
   FILE *input = fopen(path, "rb");
   unsigned width, height, bits, bpp, step, end, depth, color;
   int mask = 31, chars;
   size_t full;
   file = strrchr(path, '/');
   file = file ? file + 1 : path;
   check(input && fread(h, 1, 29, input) == 29 && !fclose(input), "read IHDR");
   width = word(h + 16);
   height = word(h + 20);
   color = h[25];
   depth = h[24];
   check(width > 0 && height > 0 && width < 10000000 && height < 10000000 &&
             depth > 0 && depth <= 16 && color < 7 && channels[color],
         "bad input");
   bits = channels[color] * depth;
   bpp = (bits + 7) / 8;
   full = ((size_t)width * bits + 7) / 8;
   if (color == 3 || depth < 8)
      mask = 1;
   if (width == 1)
      mask &= 5;
   if (height == 1)
      mask &= 3;
   step = h[28] ? 0 : 7;
   end = h[28] ? 7 : 8;
   chars = snprintf(name, sizeof name, "%s/%s.rows", root, file);
   check(chars > 0 && (size_t)chars < sizeof name, "path");
   input = fopen(name, "rb");
   check(input && fread(h, 1, 32, input) == 32 && !memcmp(h, "PNGRW01\n", 8),
         "read capture");
   r = malloc(full);
   prev = malloc(full);
   check(r && prev, "memory");
   for (; step < end; step++)
   {
      unsigned x = pass[step][0], y = pass[step][1], dx = pass[step][2],
               dy = pass[step][3];
      size_t n;
      if (x >= width || y >= height)
         continue;
      n = (((size_t)(width - x + dx - 1) / dx) * bits + 7) / 8;
      memset(prev, 0, n);
      for (; y < height; y += dy)
      {
         byte *tmp = prev;
         check(fread(h, 1, 9, input) == 9 && word(h) == n + 1 && !word(h + 4) &&
                   fread(r, 1, n, input) == n,
               "bad row geometry");
         row(&s, r, prev, n, bpp, mask, h[8], y == pass[step][1]);
         prev = r;
         r = tmp;
      }
   }
   check(fread(h, 1, 8, input) == 8 && !word(h) && word(h + 4) == 4 &&
             fgetc(input) == EOF && !fclose(input),
         "missing finish");
   printf("%s,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu", file, s.rows,
          s.bytes, s.rows * full, s.bypass, s.ties, s.perfect, s.repeated,
          s.first, s.unpruned);
   for (step = 0; step < 5; step++)
      printf(",%llu", s.visits[step]);
   putchar('\n');
   free(prev);
   free(r);
}

int
main(int argc, char **argv)
{
   int i;
   if (argc < 3)
      return 2;
   puts("file,rows,payload_bytes,copy_bytes,bypass_rows,tie_rows,zero_score_"
        "rows,"
        "repeated_rows,first_adaptive_rows,unpruned,none,sub,up,average,paeth");
   for (i = 2; i < argc; i++)
      inspect(argv[1], argv[i]);
   return 0;
}
