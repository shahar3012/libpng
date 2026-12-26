/* Decode benchmark inputs and the external comparison files with the
 * parent libpng. No gamma correction, compositing or color management.
 * Distributed under the libpng license, see LICENSE.md.
 */
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void
read_file(const char *name, const char *folder)
{
   char path[4096];
   const char *base = strrchr(name, '/');
   int n =
       snprintf(path, sizeof path, "%s/%s.raw", folder, base ? base + 1 : name);
   FILE *in = fopen(name, "rb");
   FILE *out;
   png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, 0, 0, 0);
   png_infop info;
   png_uint_32 w, h, i;
   int c;
   png_bytepp rows;
   if (n <= 0 || (size_t)n >= sizeof path || !p || !in ||
       !(info = png_create_info_struct(p)))
      exit(1);
   if (setjmp(png_jmpbuf(p)))
      exit(1);
   png_init_io(p, in);
   png_read_png(p, info, PNG_TRANSFORM_EXPAND | PNG_TRANSFORM_GRAY_TO_RGB, 0);
   w = png_get_image_width(p, info);
   h = png_get_image_height(p, info);
   rows = png_get_rows(p, info);
   c = png_get_channels(p, info);
   if (png_get_bit_depth(p, info) != 8 || (c != 3 && c != 4) || !rows ||
       !(out = fopen(path, "wb")))
      exit(1);
   fprintf(out, "%u %u %d\n", (unsigned)w, (unsigned)h, c);
   for (i = 0; i < h; i++)
      if (fwrite(rows[i], c, w, out) != w)
         exit(1);
   png_destroy_read_struct(&p, &info, NULL);
   if (fclose(out) || fclose(in))
      exit(1);
}

int
main(int argc, char **argv)
{
   int i;
   if (argc < 3)
      return 1;
   for (i = 2; i < argc; i++)
      read_file(argv[i], argv[1]);
   return 0;
}
