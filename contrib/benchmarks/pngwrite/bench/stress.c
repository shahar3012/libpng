/* Public API stress client for very wide rows, >4 GiB streams, and
 * concurrent encoders. Binary output is compared externally in lockstep.
 * Distributed under the libpng license, see png.h.
 */
#define _POSIX_C_SOURCE 200809L
#include <png.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t total;
static uint64_t calls;
static unsigned int rows;

static void PNGCBAPI
emit(png_structp pp, png_bytep data, size_t n)
{
   if (fwrite(data, 1, n, stdout) != n)
      png_error(pp, "short write");
   ++calls;
   total += n;
}

static void PNGCBAPI
flush_out(png_structp pp)
{
   if (fflush(stdout))
      png_error(pp, "flush");
}

static void PNGCBAPI
row_done(png_structp pp, png_uint_32 row, int pass)
{
   if (pass || row != ++rows)
      png_error(pp, "row order");
}

static void
stream(unsigned int width, unsigned int height, int wide)
{
   png_structp pp =
       png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
   png_infop ip;
   size_t n = (size_t)width * (wide ? 1 : 4);
   unsigned char *row = malloc(n);
   unsigned int i, y;
   if (!pp || !row || !(ip = png_create_info_struct(pp)))
      abort();
   if (setjmp(png_jmpbuf(pp)))
      abort();
   png_set_write_fn(pp, NULL, emit, flush_out);
   png_set_write_status_fn(pp, row_done);
   png_set_user_limits(pp, width, height);
   png_set_IHDR(pp, ip, width, height, 8,
                wide ? PNG_COLOR_TYPE_GRAY : PNG_COLOR_TYPE_RGBA,
                PNG_INTERLACE_NONE, 0, 0);
   png_set_filter(pp, 0,
                  wide ? PNG_ALL_FILTERS ^ PNG_FILTER_NONE : PNG_ALL_FILTERS);
   png_set_compression_level(pp, wide ? 1 : 0);
   png_write_info(pp, ip);
   for (i = 0; i < n; ++i)
      row[i] = wide ? 13 : (png_byte)(i * 31 + i / 17);
   for (y = 0; y < height; ++y)
   {
      if (!wide && (y & 255U) == 0)
         row[y % n] ^= 255;
      png_write_row(pp, row);
   }
   png_write_end(pp, ip);
   png_destroy_write_struct(&pp, &ip);
   free(row);
   if (rows != height || (!wide && total <= UINT32_MAX))
      abort();
   fprintf(stderr, "rowbytes=%zu rows=%u calls=%llu bytes=%llu size_t=%zu\n", n,
           rows, (unsigned long long)calls, (unsigned long long)total,
           sizeof(size_t));
}

#define THREADS 8
#define RUNS 64

struct result
{
   unsigned int id;
   png_alloc_size_t n;
   png_bytep data;
};
static struct result results[THREADS];
static pthread_barrier_t barrier;

static void *
worker(void *arg)
{
   struct result *r = arg;
   unsigned int t = r->id, i, w = 61 + 53 * t, h = 19 + t;
   unsigned int components = (t & 1) ? 3 : 4;
   size_t raw = w * h * components;
   png_bytep input = malloc(raw), out = malloc(raw * 2 + 4096);
   if (!input || !out || !(r->data = malloc(raw * 2 + 4096)))
      abort();
   for (i = 0; i < raw; ++i)
      input[i] = (png_byte)(t * 13 + i / (t + 1) + i * 123);
   pthread_barrier_wait(&barrier);
   for (i = 0; i < RUNS; ++i)
   {
      png_image im;
      png_alloc_size_t len = raw * 2 + 4096;
      memset(&im, 0, sizeof im);
      im.version = PNG_IMAGE_VERSION;
      im.width = w;
      im.height = h;
      im.format = components == 4 ? PNG_FORMAT_RGBA : PNG_FORMAT_RGB;
      if (!png_image_write_to_memory(&im, out, &len, 0, input, 0, NULL))
         abort();
      png_image_free(&im);
      if (!i)
      {
         r->n = len;
         memcpy(r->data, out, len);
      }
      if (len != r->n || memcmp(r->data, out, len))
         abort();
   }
   free(input);
   free(out);
   return NULL;
}

int
main(int argc, char **argv)
{
   if (argc == 2 && !strcmp(argv[1], "threads"))
   {
      pthread_t ids[THREADS];
      unsigned int i;
      if (pthread_barrier_init(&barrier, NULL, THREADS))
         abort();
      for (i = 0; i < THREADS; ++i)
      {
         results[i].id = i;
         if (pthread_create(&ids[i], NULL, worker, results + i))
            abort();
      }
      for (i = 0; i < THREADS; ++i)
      {
         if (pthread_join(ids[i], NULL))
            abort();
         if (fwrite(results[i].data, 1, results[i].n, stdout) != results[i].n)
            abort();
         free(results[i].data);
      }
      pthread_barrier_destroy(&barrier);
      fprintf(stderr, "threads=%d encodes=%d\n", THREADS, THREADS * RUNS);
   }
   else if (argc == 2 && !strcmp(argv[1], "long"))
      stream(32768, 32770, 0);
   else if (argc == 3 && !strcmp(argv[1], "wide"))
      stream((unsigned int)strtoul(argv[2], NULL, 10), 2, 1);
   else
   {
      fprintf(stderr, "usage: stress threads | long | wide BYTES\n");
      return 2;
   }
   return fflush(stdout) != 0;
}
