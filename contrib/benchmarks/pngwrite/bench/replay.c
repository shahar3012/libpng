/* Replay captured IDAT inputs, preserving row fragmentation, flush mode
 * and output buffer size. Test traces only. No PNG or libpng dependencies.
 * Distributed under the libpng license, see png.h.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>
#include <zlib.h>

typedef unsigned char byte;
static const char *file;
static const char *expected;
static const char *save_dir;

static void
require(int ok, const char *why)
{
   if (!ok)
   {
      fprintf(stderr, "%s: %s\n", file, why);
      exit(1);
   }
}

static uint64_t
now(void)
{
   struct timespec t;
   require(!clock_gettime(CLOCK_MONOTONIC, &t), "clock");
   return (uint64_t)t.tv_sec * 1000000000U + t.tv_nsec;
}

static unsigned
get32(const byte *p)
{
   return ((unsigned)p[0] << 24) + ((unsigned)p[1] << 16) +
          ((unsigned)p[2] << 8) + p[3];
}

static byte *
readfile(const char *root, const char *suffix, size_t *len)
{
   char path[4096];
   int n = snprintf(path, sizeof path, "%s/%s%s", root, file, suffix);
   FILE *f;
   long size;
   byte *p;
   require(n > 0 && (size_t)n < sizeof path, "path");
   f = fopen(path, "rb");
   require(f && !fseek(f, 0, SEEK_END) && (size = ftell(f)) > 0 &&
               size < 0x20000000L && !fseek(f, 0, SEEK_SET),
           "unsupported input length");
   *len = (size_t)size;
   p = malloc(*len);
   require(p && fread(p, 1, *len, f) == *len && !fclose(f), "readfile");
   return p;
}

struct trace
{
   const byte *data;
   int level, method, window, mem, strategy;
   unsigned buffer;
   size_t size, capacity;
   byte *out;
};

static size_t
compress_rows(const struct trace *s, unsigned *calls)
{
   size_t pos = 32;
   size_t used = 0;
   int ret = Z_OK;
   z_stream z;
   memset(&z, 0, sizeof z);
   *calls = 0;
   require(deflateInit2(&z, s->level, s->method, s->window, s->mem,
                        s->strategy) == Z_OK,
           "deflateInit2");
   while (pos < s->size)
   {
      unsigned length = get32(s->data + pos);
      int action = (int)get32(s->data + pos + 4);
      z.next_in = (Bytef *)(s->data + pos + 8);
      z.avail_in = length;
      pos += 8 + length;
      do
      {
         unsigned available;
         if (!z.avail_out)
         {
            require(used + s->buffer <= s->capacity, "output capacity");
            z.next_out = s->out + used;
            z.avail_out = s->buffer;
         }
         available = z.avail_out;
         ret = deflate(&z, action);
         ++*calls;
         used += available - z.avail_out;
         require(ret == Z_OK || (ret == Z_STREAM_END && pos == s->size),
                 "deflate");
      } while (z.avail_in ||
               (action != Z_NO_FLUSH && !z.avail_out && ret == Z_OK));
   }
   require(ret == Z_STREAM_END && deflateEnd(&z) == Z_OK, "finish");
   return used;
}

static void
check_idat(const byte *data, size_t len)
{
   size_t n, pos = 8, used = 0;
   byte *png = readfile(expected, "", &n);
   while (pos + 12 <= n)
   {
      unsigned count = get32(png + pos);
      require(count <= n - pos - 12, "chunk");
      if (!memcmp(png + pos + 4, "IDAT", 4))
      {
         size_t skip = used < 2 ? 2 - used : 0;
         if (skip > count)
            skip = count;
         /* libpng may rewrite only CMF and FLG after deflate. */
         require(count <= len - used &&
                     !memcmp(png + pos + 8 + skip, data + used + skip,
                             count - skip),
                 "unexpected compressed data");
         used += count;
      }
      pos += 12 + count;
   }
   require(used == len && pos == n, "unexpected IDAT length");
   free(png);
}

static void
run(const char *path)
{
   struct trace s;
   size_t pos, n = 0, used;
   uint64_t t;
   byte *input, *raw, *decoded;
   unsigned i, batch, calls, syncs = 0, rows = 0;
   uLongf expanded;
   uLong compressed;
   file = strrchr(path, '/');
   file = file ? file + 1 : path;
   input = readfile(getenv("PNG_CAPTURE_DIR"), ".rows", &s.size);
   s.data = input;
   require(s.size >= 40 && !memcmp(input, "PNGRW01\n", 8), "header");
   s.level = (int)get32(input + 8) - 1;
   s.method = (int)get32(input + 12);
   s.window = (int)get32(input + 16);
   s.mem = (int)get32(input + 20);
   s.strategy = (int)get32(input + 24);
   s.buffer = get32(input + 28);
   require(s.buffer >= 6 && s.buffer <= 0x1000000, "output buffer size");
   raw = malloc(s.size);
   decoded = malloc(s.size);
   require(raw && decoded, "trace storage");
   for (pos = 32; pos < s.size;)
   {
      unsigned count, action;
      require(s.size - pos >= 8, "short record");
      count = get32(input + pos);
      action = get32(input + pos + 4);
      pos += 8;
      require(count <= s.size - pos, "record length");
      if (action == Z_NO_FLUSH)
      {
         require(count >= 2 && input[pos] <= 4, "row");
         ++rows;
      }
      else if (action == Z_SYNC_FLUSH && !count)
         ++syncs;
      else
         require(action == Z_FINISH && !count && pos == s.size, "flush");
      memcpy(raw + n, input + pos, count);
      n += count;
      pos += count;
   }
   require(rows && s.size < (SIZE_MAX - s.buffer - 65536) / 3, "too large");
   s.capacity = 3 * s.size + s.buffer + 65536;
   s.out = malloc(s.capacity);
   require(s.out != NULL, "output");
   used = compress_rows(&s, &calls);
   expanded = (uLongf)s.size;
   compressed = (uLong)used;
   require(uncompress2(decoded, &expanded, s.out, &compressed) == Z_OK &&
               expanded == n && compressed == used && !memcmp(decoded, raw, n),
           "inflate check");
   if (expected)
      check_idat(s.out, used);
   if (save_dir)
   {
      char saved_path[4096];
      FILE *zout;
      int len =
          snprintf(saved_path, sizeof saved_path, "%s/%s.zlib", save_dir, file);
      require(len > 0 && (size_t)len < sizeof saved_path, "output path");
      zout = fopen(saved_path, "wb");
      require(zout && fwrite(s.out, 1, used, zout) == used && !fclose(zout),
              "save stream");
   }
   batch = n >= 65536 ? 1 : n < 2048 ? 32 : (unsigned)(65536 / n);
   t = now();
   for (i = 0; i < batch; ++i)
      require(compress_rows(&s, &calls) == used, "output length changed");
   t = now() - t;
   printf("%s,%zu,%zu,%u,%llu,%d,%d,%d,%d,%d,%u,%u,%u,%u\n", file, n, used,
          batch, (unsigned long long)(t / batch), s.level, s.method, s.window,
          s.mem, s.strategy, s.buffer, rows, syncs, calls);
   free(s.out);
   free(decoded);
   free(raw);
   free(input);
}

int
main(int argc, char **argv)
{
   int i = 1;
   file = "replay";
   fprintf(stderr, "replay zlib %s\n", zlibVersion());
   if (i < argc && !strncmp(argv[i], "--verify=", 9))
      expected = argv[i++] + 9;
   if (i < argc && !strncmp(argv[i], "--save=", 7))
      save_dir = argv[i++] + 7;
   require(i < argc && getenv("PNG_CAPTURE_DIR"),
           "set PNG_CAPTURE_DIR and specify files");
   puts("file,raw_bytes,output_bytes,batch,encode_ns,level,method,window,mem,"
        "strategy,buffer,rows,syncs,calls");
   for (; i < argc; ++i)
      run(argv[i]);
   return 0;
}
