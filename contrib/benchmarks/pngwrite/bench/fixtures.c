/* Distributed under the libpng license, see png.h. */
/* Explicitly synthetic, separate from the independent image corpus. */
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct sample
{
   const char *name;
   unsigned w, h;
   int depth, color, pattern;
};
static const struct sample samples[] = {
    {"tiny-gray", 1, 1, 1, 0, 0},         {"tiny-rgba", 1, 1, 8, 6, 3},
    {"tall-gray", 1, 8193, 8, 0, 3},      {"tall-rgb", 1, 8193, 8, 2, 3},
    {"narrow-rgb", 5, 4096, 8, 2, 3},     {"narrow-rgba", 4, 4096, 8, 6, 3},
    {"short-rgb", 22, 8192, 8, 2, 1},     {"short-rgba", 17, 8192, 8, 6, 3},
    {"single-row", 65536, 1, 8, 6, 3},    {"packed", 1025, 769, 2, 0, 3},
    {"ramp-gray16", 511, 513, 16, 0, 1},  {"ramp-rgb16", 1024, 513, 16, 2, 1},
    {"ramp-rgba16", 1024, 513, 16, 6, 1}, {"noise-rgb", 1023, 509, 8, 2, 3},
    {"noise-rgba", 1024, 512, 8, 6, 3},   {"edges-rgb", 2049, 1025, 8, 2, 4},
    {"zero-4k", 3840, 2160, 8, 6, 0},     {"repeat-4k", 3840, 2160, 8, 6, 2},
    {"ramp-4k", 3840, 2160, 8, 2, 1},     {"edges-4k", 3840, 2160, 8, 6, 4},
    {"pattern-4k", 3840, 2160, 8, 6, 5}};

static void
write_png(const struct sample *s)
{
   png_structp p =
       png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
   png_infop info;
   unsigned y, x, seed = 17,
                  channels = s->color == 0   ? 1
                             : s->color == 2 ? 3
                                             : 4;
   unsigned bpp = (channels * s->depth + 7) / 8,
            n = (s->w * channels * s->depth + 7) / 8;
   unsigned char *row = malloc(n);
   char file[64];
   FILE *f;
   snprintf(file, sizeof file, "%s.png", s->name);
   f = fopen(file, "wb");
   if (!f || !p || !row || !(info = png_create_info_struct(p)))
      abort();
   if (setjmp(png_jmpbuf(p)))
      abort();
   png_init_io(p, f);
   png_set_IHDR(p, info, s->w, s->h, s->depth, s->color, 0, 0, 0);
   png_set_compression_level(p, 1);
   png_set_filter(p, 0, PNG_FILTER_NONE);
   png_write_info(p, info);
   for (y = 0; y < s->h; ++y)
   {
      for (x = 0; x < n; ++x)
      {
         unsigned u = x / bpp;
         seed = seed * 1664525U + 1013904223U;
         switch (s->pattern)
         {
            case 0:
               row[x] = 0;
               break;
            case 1:
               row[x] = (png_byte)(u * 3 + y + 13 * (x % bpp));
               break;
            case 2:
               if (!y)
                  row[x] = (png_byte)(seed >> 24);
               break;
            case 3:
               row[x] = (png_byte)(seed >> 24);
               break;
            case 4:
               row[x] = ((u + y) & 1) ? 127 : 255;
               break;
            default:
               row[x] = (x % 4 == 3)                  ? 255
                        : (u % 173 < 7 || y % 47 < 3) ? 22
                        : (u % 31 + y % 23 < 7)       ? (png_byte)(x + y)
                                                      : 225;
         }
      }
      png_write_row(p, row);
   }
   png_write_end(p, info);
   png_destroy_write_struct(&p, &info);
   if (fclose(f))
      abort();
   free(row);
}

int
main(int argc, char **argv)
{
   static const struct sample narrow[] = {
       {"gray-1", 1, 16384, 8, 0, 3},   {"gray-2", 2, 16384, 8, 0, 3},
       {"gray-5", 5, 16384, 8, 0, 1},   {"gray-7", 7, 16384, 8, 0, 1},
       {"gray-10", 10, 16384, 8, 0, 3}, {"gray-11", 11, 16384, 8, 0, 3},
       {"rgb-1", 1, 16384, 8, 2, 3},    {"rgb-2", 2, 16384, 8, 2, 3},
       {"rgb-3", 3, 16384, 8, 2, 3},    {"rgba-1", 1, 16384, 8, 6, 3},
       {"rgba-2", 2, 16384, 8, 6, 3},   {"rgba-3", 3, 16384, 8, 6, 3},
       {"rgba-4", 4, 16384, 8, 6, 3},   {"wide-1", 65536, 1, 8, 6, 3}};
   size_t i;
   if (argc == 2 && !strcmp(argv[1], "--narrow"))
   {
      for (i = 0; i < sizeof narrow / sizeof narrow[0]; ++i)
         write_png(narrow + i);
      return 0;
   }
   if (argc != 1)
      return 2;
   for (i = 0; i < sizeof samples / sizeof samples[0]; ++i)
      write_png(samples + i);
   return 0;
}
