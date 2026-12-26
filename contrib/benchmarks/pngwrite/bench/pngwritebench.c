/* POSIX single-core libpng writer benchmark. Build against the parent
 * headers for each series. No internal libpng headers are required.
 * Distributed under the libpng license, see png.h.
 */
#define _POSIX_C_SOURCE 200809L
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

static uint64_t
ns(void)
{
   struct timespec t;
   if (clock_gettime(CLOCK_MONOTONIC, &t))
      abort();
   return (uint64_t)t.tv_sec * 1000000000U + t.tv_nsec;
}

static uint64_t filter_ns, deflate_ns, callback_ns, first_idat_ns, start_ns;
static size_t allocated, peak, allocations, idats;
static unsigned char *dst;
static size_t used, capacity;
static FILE *oracle;
static int compare, profile, api, fast, flush, level = -2, filter = -1;
static const char *name, *directory;
static char filename[4096];
static FILE *output_file;
static int counting, growing, bgr;
static size_t paths[5], chosen[5], fused, repeated, zcalls[4], syncs;

#ifdef BENCH_PROFILE
static uint64_t filter_start;

void
bench_start(void)
{
   filter_start = ns();
}

void
bench_stop(unsigned int type)
{
   filter_ns += ns() - filter_start;
   ++chosen[type];
}

void
bench_path(unsigned int path, int score, int repeat)
{
   ++paths[path];
   fused += score;
   repeated += repeat;
}

#define TIMED(id, fn, args, call)                                              \
   int __real_##fn args;                                                       \
   int __wrap_##fn args                                                        \
   {                                                                           \
      uint64_t t = ns();                                                       \
      int r = __real_##fn call;                                                \
      deflate_ns += ns() - t;                                                  \
      ++zcalls[id];                                                            \
      return r;                                                                \
   }
TIMED(0, deflate, (z_streamp s, int action), (s, action))
TIMED(1, deflateReset, (z_streamp s), (s))
TIMED(2, deflateEnd, (z_streamp s), (s))
TIMED(3, deflateInit2_,
      (z_streamp s, int l, int m, int w, int n, int st, const char *v, int z),
      (s, l, m, w, n, st, v, z))
#endif

static void
fail(const char *s)
{
   fprintf(stderr, "%s: %s\n", name ? name : "benchmark", s);
   exit(1);
}

static void
check(const void *bytes, size_t count)
{
   if (compare)
   {
      unsigned char buffer[8192];
      const unsigned char *p = bytes;
      while (count)
      {
         size_t n = count < sizeof buffer ? count : sizeof buffer;
         if (fread(buffer, 1, n, oracle) != n || memcmp(p, buffer, n))
            fail("output or callback trace differs from baseline");
         count -= n;
         p += n;
      }
   }
   else if (fwrite(bytes, 1, count, oracle) != count)
      fail("record failed");
}

static void
event(unsigned int type, uint64_t a, uint64_t b)
{
   uint64_t fields[3] = {type, a, b};
   check(fields, sizeof fields);
}

static void PNGCBAPI
sink(png_structp pp, png_bytep data, size_t length)
{
   uint64_t t = profile ? ns() : 0;
   if (length > SIZE_MAX - used)
      png_error(pp, "sink overflow");
   if (growing && length + used > capacity)
   {
      unsigned char *mem;
      size_t cap = capacity ? capacity : 4096;
      while (cap < length + used)
      {
         if (cap > SIZE_MAX / 2)
            png_error(pp, "sink overflow");
         cap *= 2;
      }
      mem = realloc(dst, cap);
      if (!mem)
         png_error(pp, "out of memory");
      dst = mem;
      capacity = cap;
   }
   if (!directory && !counting && length > capacity - used)
      png_error(pp, "sink overflow");
   if (oracle)
   {
      event(1, length, used);
      check(data, length);
   }
   if (profile && length == 8 && !memcmp(data + 4, "IDAT", 4))
   {
      if (!idats++)
         first_idat_ns = t - start_ns;
   }
   if (directory)
   {
      if (fwrite(data, 1, length, output_file) != length)
         png_error(pp, "file output failed");
   }
   else if (!counting)
      memcpy(dst + used, data, length);
   used += length;
   if (profile)
      callback_ns += ns() - t;
}

static void PNGCBAPI
sync_out(png_structp pp)
{
   ++syncs;
   if (directory && fflush(output_file))
      png_error(pp, "flush failed");
   if (oracle)
      event(2, used, 0);
}

static void PNGCBAPI
row_done(png_structp pp, png_uint_32 y, int pass)
{
   (void)pp;
   event(3, y, pass);
}

static void PNGCBAPI
warning(png_structp pp, png_const_charp text)
{
   (void)pp;
   if (oracle)
   {
      event(4, strlen(text), 0);
      check(text, strlen(text));
   }
   else
      fprintf(stderr, "%s: %s\n", name, text);
}

typedef union
{
   long double align;

   struct
   {
      size_t n, id;
   } item;

   void *pointer;
} header;

static png_voidp PNGCBAPI
allocate(png_structp pp, png_alloc_size_t n)
{
   header *h;
   (void)pp;
   if (n > SIZE_MAX - sizeof *h)
      return NULL;
   h = malloc(sizeof *h + n);
   if (!h)
      return NULL;
   h->item.n = n;
   allocated += n;
   if (allocated > peak)
      peak = allocated;
   h->item.id = ++allocations;
   if (oracle)
      event(5, n, allocations);
   return h + 1;
}

static void PNGCBAPI
release(png_structp pp, png_voidp data)
{
   (void)pp;
   if (data)
   {
      header *h = (header *)data - 1;
      allocated -= h->item.n;
      if (oracle)
         event(6, h->item.id, allocated);
      free(h);
   }
}

struct input
{
   png_uint_32 width, height;
   int depth, color, interlace;
   png_bytepp rows;
   png_colorp palette;
   int entries, transparent;
   png_bytep alpha, packed;
   png_color_16p key;
};

static void
write_once(const struct input *im)
{
   png_structp pp;
   png_infop info;
   png_uint_32 y;
   used = 0;
   if (directory && !(output_file = fopen(filename, "wb")))
      fail("open output");
   if (api == 2)
   {
      png_image image;
      size_t bytes = capacity;
      memset(&image, 0, sizeof image);
      image.version = PNG_IMAGE_VERSION;
      image.width = im->width;
      image.height = im->height;
      image.format =
          im->color == PNG_COLOR_TYPE_RGB ? PNG_FORMAT_RGB : PNG_FORMAT_RGBA;
      if (fast)
         image.flags |= PNG_IMAGE_FLAG_FAST;
      if (!png_image_write_to_memory(&image, dst, &bytes, 0, im->packed, 0,
                                     NULL))
         fail(image.message);
      if (oracle)
      {
         event(7, bytes, 0);
         check(dst, bytes);
      }
      used = bytes;
      return;
   }
   if (profile || oracle)
      pp = png_create_write_struct_2(PNG_LIBPNG_VER_STRING, NULL, NULL, warning,
                                     NULL, allocate, release);
   else
      pp = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, warning);
   if (!pp || !(info = png_create_info_struct(pp)))
      fail("create writer");
   if (setjmp(png_jmpbuf(pp)))
      fail("encode");
   png_set_write_fn(pp, NULL, sink, sync_out);
   if (oracle)
      png_set_write_status_fn(pp, row_done);
   if (level != -2)
      png_set_compression_level(pp, level);
   if (filter != -1)
      png_set_filter(pp, 0, filter);
   if (flush)
      png_set_flush(pp, flush);
   png_set_IHDR(pp, info, im->width, im->height, im->depth, im->color,
                im->interlace, 0, 0);
   if (im->entries > 0)
      png_set_PLTE(pp, info, im->palette, im->entries);
   if (im->key || im->transparent > 0)
      png_set_tRNS(pp, info, im->alpha, im->transparent, im->key);
   png_write_info(pp, info);
   if (bgr)
      png_set_bgr(pp);
   if (api == 1 || im->interlace)
      png_write_image(pp, im->rows);
   else
      for (y = 0; y < im->height; ++y)
         png_write_row(pp, im->rows[y]);
   png_write_end(pp, info);
   png_destroy_write_struct(&pp, &info);
   if (allocated)
      fail("leaked allocations");
   if (directory && fclose(output_file))
      fail("close output");
   if (growing)
   {
      free(dst);
      dst = NULL;
      capacity = 0;
   }
}

/* png_combine_row preserves unused bits in the last byte of a packed
 * destination. Start the reader with zeroed storage, so each process
 * supplies the same bytes to the writer even with allocator perturbation.
 * Encoding itself uses the original allocator and unmodified row bytes.
 */
static png_voidp PNGCBAPI
read_alloc(png_structp p, png_alloc_size_t size)
{
   (void)p;
   return calloc(1, size);
}

static void PNGCBAPI
read_free(png_structp p, png_voidp data)
{
   (void)p;
   free(data);
}

static void
run(void)
{
   struct input im;
   FILE *fp = fopen(name, "rb");
   png_structp rp = png_create_read_struct_2(PNG_LIBPNG_VER_STRING, NULL, NULL,
                                             NULL, NULL, read_alloc, read_free);
   png_infop info;
   size_t n, rowbytes;
   png_uint_32 y;
   uint64_t elapsed;
   int batch, i;

   if (!fp || !rp || !(info = png_create_info_struct(rp)))
      fail("open input");
   if (setjmp(png_jmpbuf(rp)))
      fail("decode");
   memset(&im, 0, sizeof im);
   png_init_io(rp, fp);
   png_read_png(rp, info, PNG_TRANSFORM_IDENTITY, NULL);
   png_get_IHDR(rp, info, &im.width, &im.height, &im.depth, &im.color,
                &im.interlace, NULL, NULL);
   im.rows = png_get_rows(rp, info);
   rowbytes = png_get_rowbytes(rp, info);
   if (!im.rows || !rowbytes || im.height > SIZE_MAX / rowbytes)
      fail("bad geometry");
   n = rowbytes * im.height;
   if (im.color == PNG_COLOR_TYPE_PALETTE)
      png_get_PLTE(rp, info, &im.palette, &im.entries);
   png_get_tRNS(rp, info, &im.alpha, &im.transparent, &im.key);
   if (api == 2)
   {
      if (im.depth != 8 ||
          (im.color != PNG_COLOR_TYPE_RGB &&
           im.color != PNG_COLOR_TYPE_RGB_ALPHA) ||
          im.interlace)
         fail("simplified benchmark expects noninterlaced RGB8 or RGBA8");
      if (!(im.packed = malloc(n)))
         fail("pack");
      for (y = 0; y < im.height; ++y)
         memcpy(im.packed + y * rowbytes, im.rows[y], rowbytes);
   }
   if (n > (SIZE_MAX - 65536) / 16)
      fail("input too large");
   if (directory)
   {
      const char *base = strrchr(name, '/');
      int len = snprintf(filename, sizeof filename, "%s/%s", directory,
                         base ? base + 1 : name);
      if (len < 0 || (size_t)len >= sizeof filename || !strcmp(filename, name))
         fail("output filename");
   }
   if (!growing && !counting && !directory)
   {
      capacity = 65536 + n * 16;
      dst = malloc(capacity);
      if (!dst)
         fail("allocate sink");
   }
   peak = allocations = idats = 0;
   filter_ns = deflate_ns = callback_ns = first_idat_ns = 0;
   memset(chosen, 0, sizeof chosen);
   memset(paths, 0, sizeof paths);
   memset(zcalls, 0, sizeof zcalls);
   fused = repeated = syncs = 0;
#ifdef BENCH_LONG_BATCH
   batch = profile || oracle || directory || n >= 1048576 ? 1
           : n < 1024                                     ? 1024
                                                          : (int)(1048576 / n);
#else
   batch = profile || oracle || directory || n >= 65536 ? 1
           : n < 2048                                   ? 32
                                                        : (int)(65536 / n);
#endif
   start_ns = ns();
   for (i = 0; i < batch; ++i)
      write_once(&im);
   elapsed = ns() - start_ns;
   if (oracle)
      event(0, used, 0);
   printf("%s,%u,%u,%d,%d,%d,%zu,%zu,%d,%llu",
          strrchr(name, '/') ? strrchr(name, '/') + 1 : name, im.width,
          im.height, im.depth, im.color, im.interlace, n, used, batch,
          (unsigned long long)(elapsed / batch));
   if (profile)
   {
      printf(",%llu,%llu,%llu,%llu,%zu,%zu,%zu", (unsigned long long)filter_ns,
             (unsigned long long)deflate_ns, (unsigned long long)callback_ns,
             (unsigned long long)first_idat_ns, idats, peak, allocations);
      if (paths[0] + paths[1] + paths[2] + paths[3] + paths[4] == 0)
         paths[0] = chosen[0] + chosen[1] + chosen[2] + chosen[3] + chosen[4];
      for (i = 0; i < 5; ++i)
         printf(",%zu", paths[i]);
      for (i = 0; i < 5; ++i)
         printf(",%zu", chosen[i]);
      for (i = 0; i < 4; ++i)
         printf(",%zu", zcalls[i]);
      printf(",%zu,%zu,%zu", fused, repeated, syncs);
   }
   putchar('\n');
   free(dst);
   free(im.packed);
   png_destroy_read_struct(&rp, &info, NULL);
   fclose(fp);
}

int
main(int argc, char **argv)
{
   int i;
   fprintf(stderr, "libpng %s, zlib %s\n", png_get_libpng_ver(NULL),
           zlibVersion());
   for (i = 1; i < argc && argv[i][0] == '-'; ++i)
   {
      const char *a = argv[i];
      if (!strcmp(a, "--profile"))
         profile = 1;
      else if (!strcmp(a, "--count"))
         counting = 1;
      else if (!strcmp(a, "--grow"))
         growing = 1;
      else if (!strncmp(a, "--dir=", 6))
         directory = a + 6;
      else if (!strcmp(a, "--bgr"))
         bgr = 1;
      else if (!strcmp(a, "--image"))
         api = 1;
      else if (!strcmp(a, "--simple"))
         api = 2;
      else if (!strcmp(a, "--fast"))
         fast = 1;
      else if (!strncmp(a, "--level=", 8))
         level = atoi(a + 8);
      else if (!strncmp(a, "--filter=", 9))
         filter = atoi(a + 9);
      else if (!strncmp(a, "--flush=", 8))
         flush = atoi(a + 8);
      else if (!strncmp(a, "--compare=", 10) || !strncmp(a, "--record=", 9))
      {
         compare = a[2] == 'c';
         oracle = fopen(a + (compare ? 10 : 9), compare ? "rb" : "wb");
         if (!oracle)
            fail("open reference");
      }
      else
         fail(a);
   }
   if (i == argc)
      fail("specify input files");
   if (counting + growing + (directory != NULL) > 1 ||
       (api == 2 && (counting || growing || directory || profile || bgr ||
                     level != -2 || filter != -1 || flush)) ||
       (fast && api != 2))
      fail("incompatible options");
#ifndef BENCH_PROFILE
   if (profile)
      fail("use instrument.py --profile to build the profiling executable");
#endif
   printf("file,width,height,depth,color,interlace,raw_bytes,output_bytes,"
          "batch,encode_ns");
   if (profile)
      printf(
          ",filter_ns,deflate_ns,callback_ns,first_idat_ns,idats,peak_bytes,"
          "allocations,scalar_or_bypass,sse2,avx2,avx512,neon,none,sub,up,"
          "average,paeth,deflate_calls,reset_calls,end_calls,init_calls,fused,"
          "repeated,flushes");
   putchar('\n');
   for (; i < argc; ++i)
   {
      name = argv[i];
      run();
   }
   if (oracle &&
       ((compare && fgetc(oracle) != EOF) || ferror(oracle) || fclose(oracle)))
      fail("reference length or I/O error");
   return 0;
}
