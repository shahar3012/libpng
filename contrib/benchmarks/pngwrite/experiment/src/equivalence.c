/* Lockstep deflate and Adler-32 checks for the private zlib benchmark.
 * Compile against the stock headers and load the exact two library paths.
 * Distributed under the libpng license, see LICENSE.md.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

typedef struct {
   __typeof__(&deflateInit2_) init;
   __typeof__(&deflate) step;
   __typeof__(&deflateEnd) end;
   __typeof__(&deflateParams) params;
   __typeof__(&deflateTune) tune;
   __typeof__(&deflateSetDictionary) dictionary;
   __typeof__(&adler32_z) checksum;
   __typeof__(&zlibVersion) version;
} library;

static library z[2];
static unsigned char bytes[100000], out[2][257];
static unsigned long calls, produced, number;
static uint32_t seed = 20261226U;

static void verify(int ok, const char *expr, int line)
{
   if (!ok)
   {
      fprintf(stderr, "case %lu call %lu line %d failed %s\n", number,
              calls, line, expr);
      exit(1);
   }
}
#define CHECK(e) verify(!!(e),#e,__LINE__)

static uint32_t rnd(void)
{
   seed ^= seed << 13;
   seed ^= seed >> 17;
   seed ^= seed << 5;
   return seed;
}

static void load(library *api, const char *path)
{
   void *dso = dlopen(path, RTLD_LOCAL | RTLD_NOW);
   if (!dso)
   {
      fprintf(stderr, "%s\n", dlerror());
      exit(1);
   }
#define LOAD(field, name) do { \
   api->field = (__typeof__(api->field))dlsym(dso, #name); \
   CHECK(api->field != NULL); \
} while (0)
   LOAD(init, deflateInit2_);
   LOAD(step, deflate);
   LOAD(end, deflateEnd);
   LOAD(params, deflateParams);
   LOAD(tune, deflateTune);
   LOAD(dictionary, deflateSetDictionary);
   LOAD(checksum, adler32_z);
   LOAD(version, zlibVersion);
   CHECK(strcmp(api->version(), ZLIB_VERSION) == 0);
}

static void check_sums(void)
{
   unsigned i;
   for (i = 0; i < sizeof bytes; ++i)
      bytes[i] = (unsigned char)rnd();
   for (i = 0; i < 20000; ++i)
   {
      unsigned offset = rnd() & 63U;
      size_t n = i < 12000 ? i : rnd() % (sizeof bytes - 64);
      uLong start = rnd();
      if (i == 16000)
         memset(bytes, 0xff, sizeof bytes);
      CHECK(z[0].checksum(start, bytes + offset, n) ==
            z[1].checksum(start, bytes + offset, n));
   }
   puts("20000 Adler-32 cases matched");
}

static void compare_step(z_stream *stream, int *rc, int action, unsigned capacity)
{
   ++calls;
   CHECK(rc[0] == rc[1]);
   CHECK(rc[0] == Z_OK || rc[0] == Z_STREAM_END ||
         (rc[0] == Z_BUF_ERROR && !stream[0].avail_in &&
          action != Z_FINISH));
   CHECK(stream[0].avail_in == stream[1].avail_in);
   CHECK(stream[0].avail_out == stream[1].avail_out);
   CHECK(stream[0].adler == stream[1].adler);
   CHECK(stream[0].total_in == stream[1].total_in);
   CHECK(stream[0].total_out == stream[1].total_out);
   CHECK(stream[0].data_type == stream[1].data_type);
   CHECK(!memcmp(out[0], out[1], capacity - stream[0].avail_out));
   produced += capacity - stream[0].avail_out;
}

/* A parameter change can produce pending bytes and need several calls. */
static void change_parameters(z_stream *stream, int level, int strategy)
{
   int rc[2];
   unsigned i, retries = 0;
   do
   {
      unsigned capacity = 64 + rnd() % 194;
      for (i = 0; i < 2; ++i)
      {
         stream[i].next_out = out[i];
         stream[i].avail_out = capacity;
         rc[i] = z[i].params(stream+i, level, strategy);
      }
      compare_step(stream, rc, Z_BLOCK, capacity);
      CHECK(++retries < 10000);
   } while (rc[0] == Z_BUF_ERROR);
   CHECK(rc[0] == Z_OK);
}

static void encode(unsigned level, int window, int mem, int strategy)
{
   static const int flushes[] = {
      Z_SYNC_FLUSH, Z_FULL_FLUSH, Z_BLOCK, Z_PARTIAL_FLUSH
   };
   z_stream stream[2] = {{0}, {0}};
   unsigned i, n = 258 + rnd() % (sizeof bytes - 258), offset = 0;
   unsigned changed = 0;
   unsigned pattern = rnd() % 8, distance = 2 + rnd() % 1024;
   for (i = 0; i < n; ++i)
   {
      unsigned char x = (unsigned char)rnd();
      switch (pattern)
      {
         case 0: x = 0; break;
         case 1: x = (unsigned char)(i / 1011); break;
         case 2: x = (unsigned char)(i % 7); break;
         case 3: x &= 3; break;
         case 4: if (x > 3) x = 255; break;
         case 5: if (i >= distance && x > 8) x = bytes[i-distance]; break;
         case 6: x = (unsigned char)(i / 16 ^ (i % 4)); break;
      }
      bytes[i] = x;
   }
   for (i = 0; i < 2; ++i)
   {
      CHECK(z[i].init(stream+i, (int)level, Z_DEFLATED, window, mem,
                      strategy, ZLIB_VERSION, sizeof(z_stream)) == Z_OK);
      if (window <= 15 && number % 4 == 1)
         CHECK(z[i].dictionary(stream+i, bytes, n / 2) == Z_OK);
   }
   if (number >= 1260)
   {
      static const int nice[] = {3, 4, 5, 6, 7, 8, 16, 128, 257, 258};
      int limit = nice[number % 10];
      int chain = number >= 6300 ? 128 : 4 + (int)(rnd() % 253);
      for (i = 0; i < 2; ++i)
         CHECK(z[i].tune(stream+i, 4, 128, limit, chain) == Z_OK);
   }
   while (offset < n)
   {
      unsigned length = 1 + rnd() % 12345;
      int action, rc[2];
      if (number >= 1260 && offset >= n/2 && !changed && number % 4 != 3)
      {
         int new_level = (int)(rnd() % 10);
         change_parameters(stream, new_level, strategy == Z_FILTERED ?
                           Z_DEFAULT_STRATEGY : Z_FILTERED);
         changed = 1;
      }
      if (length > n-offset)
         length = n-offset;
      action = length == n-offset ? Z_FINISH :
         (rnd() % 5 ? Z_NO_FLUSH : flushes[rnd() % 4]);
      for (i = 0; i < 2; ++i)
      {
         stream[i].next_in = bytes + offset;
         stream[i].avail_in = length;
      }
      offset += length;
      do
      {
         unsigned capacity = 8 + rnd() % 250;
         for (i = 0; i < 2; ++i)
         {
            stream[i].next_out = out[i];
            stream[i].avail_out = capacity;
            rc[i] = z[i].step(stream+i, action);
         }
         compare_step(stream, rc, action, capacity);
      } while (rc[0] != Z_STREAM_END &&
               (stream[0].avail_in || !stream[0].avail_out || action == Z_FINISH));
      CHECK((rc[0] == Z_STREAM_END) == (action == Z_FINISH));
   }
   for (i = 0; i < 2; ++i)
      CHECK(z[i].end(stream+i) == Z_OK);
}

int main(int argc, char **argv)
{
   CHECK(argc == 3 || (argc == 4 && !strcmp(argv[3], "--extended")));
   load(z, argv[1]);
   load(z+1, argv[2]);
   check_sums();
   for (number = 0; number < 1260; ++number)
   {
      int width = 9 + (int)(number / 10 % 7);
      int wrapper = (int)(number / 630);
      int window = wrapper ? (number & 1 ? -width : width+16) : width;
      int memory = 1 + (int)(number / 70 % 9);
      int strategy = number % 7 < 5 ? (int)(rnd() % 2) : (int)(rnd() % 5);
      encode((unsigned)(number % 10), window, memory, strategy);
   }
   if (argc == 4)
      for (; number < 6300; ++number)
      {
         unsigned level = 4 + rnd() % 6;
         int window = 9 + (int)(rnd() % 7);
         int memory = 1 + (int)(rnd() % 9);
         int strategy = number % 5 == 0 ? Z_DEFAULT_STRATEGY : Z_FILTERED;
         encode(level, window, memory, strategy);
      }
   if (argc == 4)
      for (; number < 8400; ++number)
      {
         int window = 9 + (int)(rnd() % 7);
         int memory = 1 + (int)(rnd() % 9);
         encode(6, window, memory, Z_FILTERED);
      }
   printf("%lu streams, %lu calls, %lu output bytes identical\n",
          number, calls, produced);
   return 0;
}
