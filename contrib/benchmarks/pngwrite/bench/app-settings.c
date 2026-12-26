/* Record public encoder settings in the test process. Linux/glibc only.
 * This object is preloaded only by the untimed application probe.
 * Distributed under the libpng license, see png.h.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <png.h>
#include <zlib.h>

static void *
symbol(const char *name)
{
   void *fn = dlsym(RTLD_NEXT, name);
   if (!fn)
   {
      fprintf(stderr, "%s\n", dlerror());
      exit(1);
   }
   return fn;
}

#define NEXT(fn) ((__typeof__(&fn))symbol(#fn))

/* These test clients finish decoding before they start the writer. They
 * never use two write structures simultaneously. */
static png_structp writing;

png_structp
png_create_write_struct(png_const_charp v, png_voidp user, png_error_ptr error,
                        png_error_ptr warning)
{
   writing = NEXT(png_create_write_struct)(v, user, error, warning);
   fputs("probe write\n", stderr);
   return writing;
}

void
png_destroy_write_struct(png_structpp p, png_infopp i)
{
   NEXT(png_destroy_write_struct)(p, i);
   writing = NULL;
   fputs("probe end\n", stderr);
}

void
png_set_bgr(png_structrp p)
{
   if (p == writing)
      fputs("probe bgr\n", stderr);
   NEXT(png_set_bgr)(p);
}

void
png_set_filter(png_structrp p, int method, int filters)
{
   fprintf(stderr, "probe filter %d %d\n", method, filters);
   NEXT(png_set_filter)(p, method, filters);
}

void
png_set_compression_buffer_size(png_structrp p, size_t n)
{
   fprintf(stderr, "probe buffer %zu\n", n);
   NEXT(png_set_compression_buffer_size)(p, n);
}

#define INT_OPTION(option)                                                     \
   void png_set_compression_##option(png_structrp p, int value)                \
   {                                                                           \
      fprintf(stderr, "probe " #option " %d\n", value);                        \
      NEXT(png_set_compression_##option)(p, value);                            \
   }
INT_OPTION(level)
INT_OPTION(method)
INT_OPTION(window_bits)
INT_OPTION(mem_level)
INT_OPTION(strategy)

int
deflateInit2_(z_streamp stream, int level, int method, int window, int memory,
              int strategy, const char *version, int size)
{
   if (writing)
      fprintf(stderr, "probe init %d %d %d %d %d\n", level, method, window,
              memory, strategy);
   return NEXT(deflateInit2_)(stream, level, method, window, memory, strategy,
                              version, size);
}
