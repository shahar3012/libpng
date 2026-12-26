/* Alternate two locally loaded, same-series libpng libraries in one process.
 * A hidden static copy of the parent decodes the source once outside timing.
 * GNU C / Linux only. Distributed under the libpng license, see png.h.
 */
#define _GNU_SOURCE
#include <png.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FUNCTIONS(X)                                                           \
   X(png_create_write_struct)                                                  \
   X(png_create_info_struct)                                                   \
   X(png_set_write_fn) X(png_set_longjmp_fn) X(png_error) X(png_set_IHDR)      \
       X(png_set_PLTE) X(png_set_tRNS) X(png_set_filter) X(png_set_bgr)        \
           X(png_set_compression_level) X(png_write_info) X(png_write_row)     \
               X(png_write_end) X(png_destroy_write_struct)                    \
                   X(png_image_begin_read_from_memory)                         \
                       X(png_image_finish_read) X(png_image_free)
#define FIELD(fn) __typeof__(&fn) fn;

struct writer
{
   FUNCTIONS(FIELD)
};
static struct writer writers[2];
static const char *file;
static unsigned char *output[2];
static size_t used, capacity;
static int selected, bgra, decoding;
static unsigned char *compressed;
static size_t compressed_size;

static void
check(int yes, const char *why)
{
   if (!yes)
   {
      fprintf(stderr, "%s: %s\n", file, why);
      exit(1);
   }
}

static void
load(int index, const char *so)
{
   Dl_info dl;
   void *library = dlopen(so, RTLD_LOCAL | RTLD_NOW);
   if (!library)
   {
      fprintf(stderr, "dlopen: %s\n", dlerror());
      exit(1);
   }
#define RESOLVE(fn)                                                            \
   writers[index].fn = (__typeof__(&fn))dlsym(library, #fn);                   \
   check(writers[index].fn != NULL, #fn);
   FUNCTIONS(RESOLVE)
   check(dladdr((void *)writers[index].png_write_row, &dl), "dladdr");
   fprintf(stderr, "library %d loaded %s\n", index, dl.dli_fname);
}

static uint64_t
ns(clockid_t clk)
{
   struct timespec t;
   check(!clock_gettime(clk, &t), "clock_gettime");
   return (uint64_t)t.tv_sec * 1000000000ULL + t.tv_nsec;
}

static void PNGCBAPI
sink(png_structp p, png_bytep data, size_t n)
{
   if (n > capacity - used)
      writers[selected].png_error(p, "output capacity");
   memcpy(output[selected] + used, data, n);
   used += n;
}

static void PNGCBAPI
flush(png_structp p)
{
   (void)p;
}

struct input
{
   png_uint_32 w, h;
   int depth, color, entries, alpha_count;
   png_colorp plte;
   png_color_16p key;
   png_bytepp rows;
   png_bytep alpha;
};

static void
encode(const struct input *im)
{
   struct writer *lib = writers + selected;
   png_structp p =
       lib->png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
   png_infop i;
   png_uint_32 y;
   used = 0;
   check(p && (i = lib->png_create_info_struct(p)) != NULL, "create");
   if (setjmp(*lib->png_set_longjmp_fn(p, longjmp, sizeof(jmp_buf))))
      exit(1);
   lib->png_set_write_fn(p, NULL, sink, flush);
   lib->png_set_IHDR(p, i, im->w, im->h, im->depth, im->color, 0, 0, 0);
   if (im->entries)
      lib->png_set_PLTE(p, i, im->plte, im->entries);
   if (im->alpha_count || im->key)
      lib->png_set_tRNS(p, i, im->alpha, im->alpha_count, im->key);
   if (bgra)
   {
      lib->png_set_filter(p, 0, PNG_FILTER_SUB);
      lib->png_set_compression_level(p, 1);
   }
   lib->png_write_info(p, i);
   if (bgra)
      lib->png_set_bgr(p);
   for (y = 0; y < im->h; ++y)
      lib->png_write_row(p, im->rows[y]);
   lib->png_write_end(p, i);
   lib->png_destroy_write_struct(&p, &i);
}

static void
read_memory(void)
{
   struct writer *lib = writers + selected;
   png_image image;
   memset(&image, 0, sizeof image);
   image.version = PNG_IMAGE_VERSION;
   check(lib->png_image_begin_read_from_memory(&image, compressed,
                                               compressed_size),
         image.message);
   image.format = PNG_FORMAT_RGBA;
   used = PNG_IMAGE_SIZE(image);
   check(used && used <= capacity, "decode capacity");
   check(lib->png_image_finish_read(&image, NULL, output[selected], 0, NULL),
         image.message);
   lib->png_image_free(&image);
}

static void
run(const char *path, unsigned int samples)
{
   png_structp p =
       png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
   png_infop i;
   FILE *in = fopen(path, "rb");
   struct input im = {0};
   size_t n, size = 0, batch, k;
   int interlace;
   unsigned int pass, order;
   const char *base = strrchr(path, '/');
   file = base ? base + 1 : path;
   check(p && in && (i = png_create_info_struct(p)) != NULL, "create reader");
   if (setjmp(png_jmpbuf(p)))
      exit(1);
   png_init_io(p, in);
   png_read_png(p, i, PNG_TRANSFORM_IDENTITY, NULL);
   png_get_IHDR(p, i, &im.w, &im.h, &im.depth, &im.color, &interlace, NULL,
                NULL);
   check(!interlace && (!bgra || (im.color == 6 && im.depth == 8)),
         "unsupported case");
   im.rows = png_get_rows(p, i);
   if (im.color == 3)
      png_get_PLTE(p, i, &im.plte, &im.entries);
   png_get_tRNS(p, i, &im.alpha, &im.alpha_count, &im.key);
   check(im.h <= SIZE_MAX / png_get_rowbytes(p, i), "geometry");
   n = im.h * png_get_rowbytes(p, i);
   check(n && n <= (SIZE_MAX - 65536) / 4, "length");
   capacity = 65536 + n * 4;
   if (decoding)
   {
      long end;
      check(im.depth == 8 && (im.color == 2 || im.color == 6), "decode format");
      check(!fseek(in, 0, SEEK_END) && (end = ftell(in)) > 0, "input size");
      compressed_size = (size_t)end;
      compressed = malloc(compressed_size);
      rewind(in);
      check(compressed &&
                fread(compressed, 1, compressed_size, in) == compressed_size,
            "load PNG");
   }
   batch = bgra ? ((262144 + n - 1) / n) : ((1048576 + n - 1) / n);
   if (batch > 256)
      batch = 256;
   for (selected = 0; selected < 2; ++selected)
   {
      output[selected] = malloc(capacity);
      check(output[selected] != NULL, "alloc");
      if (decoding)
         read_memory();
      else
         encode(&im);
      if (!selected)
         size = used;
      check(used == size, "length mismatch");
   }
   check(!memcmp(output[0], output[1], size), "byte mismatch");
   for (pass = 0; pass < samples; ++pass)
      for (order = 0; order < 2; ++order)
      {
         uint64_t w, c;
         selected = (int)((pass + order) % 2);
         w = ns(CLOCK_MONOTONIC);
         c = ns(CLOCK_THREAD_CPUTIME_ID);
         if (decoding)
         {
            for (k = 0; k < batch; ++k)
               read_memory();
         }
         else
         {
            for (k = 0; k < batch; ++k)
               encode(&im);
         }
         c = ns(CLOCK_THREAD_CPUTIME_ID) - c;
         w = ns(CLOCK_MONOTONIC) - w;
         check(used == size && !memcmp(output[0], output[1], size),
               "output changed");
         printf("%s,%u,%u,%d,%zu,%zu,%zu,%llu,%llu\n", file, pass + 1, order,
                selected, n, size, batch, (unsigned long long)(w / batch),
                (unsigned long long)(c / batch));
      }
   free(compressed);
   free(output[0]);
   free(output[1]);
   png_destroy_read_struct(&p, &i, NULL);
   fclose(in);
   fflush(stdout);
}

int
main(int argc, char **argv)
{
   unsigned int samples;
   int i;
   file = "same-process";
   check(argc >= 6, "before.so after.so [scans|bgra|decode] pairs input...");
   bgra = !strcmp(argv[3], "bgra");
   decoding = !strcmp(argv[3], "decode");
   check(bgra || decoding || !strcmp(argv[3], "scans"), "mode");
   samples = (unsigned)strtoul(argv[4], NULL, 10);
   check(samples && samples <= 1000, "pair count");
   load(0, argv[1]);
   load(1, argv[2]);
   check(writers[0].png_write_row != writers[1].png_write_row,
         "same library loaded twice");
   puts("file,pass,order,writer,raw_bytes,output_bytes,batch,wall_ns,cpu_ns");
   for (i = 5; i < argc; ++i)
      run(argv[i], samples);
   return 0;
}
