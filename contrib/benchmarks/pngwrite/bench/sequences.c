/* Deterministic, public API differential writer client. Build once with
 * each branch's old headers, then load each same-series shared library.
 * All sample bytes, callback boundaries, warnings, errors and allocation
 * lifetimes go into the trace. Compare the two binary files with cmp.
 * Distributed under the libpng license, see png.h.
 */
#include <png.h>
#include <zlib.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

#define COUNT(a) ((unsigned int)(sizeof(a) / sizeof((a)[0])))
#define MAX_ROW 65552
#define ROWS 19
#define MAX_ALLOCS 1024

static FILE *trace;
static unsigned char samples[ROWS][MAX_ROW], icc[65536];
static size_t icclen;
static png_bytep rowptrs[ROWS];
static png_structp pp;
static png_infop ip;
static uint32_t seed, case_no;
static unsigned int frames_lost, frames_bytes, warnings, errors, flushes;
static unsigned int fail_alloc, fail_write, writes, allocs, nlive, runs;
static unsigned int failed_writes, failed_allocs, simple_runs, transforms;
static size_t total_bytes;
static void *blocks[MAX_ALLOCS];
static size_t sizes[MAX_ALLOCS];
static int ended;
static int has_apng, flush_probe;
static unsigned int flush_probe_errors;

static void
die(const char *what)
{
   fprintf(stderr, "case %u, fail_alloc %u, fail_write %u: %s\n", case_no,
           fail_alloc, fail_write, what);
   exit(1);
}

static unsigned int
rnd(void)
{
   seed = seed * 1664525U + 1013904223U;
   return seed;
}

static void
event(unsigned int kind, uint64_t x, uint64_t y)
{
   uint64_t v[3] = {kind, x, y};
   if (fwrite(v, 1, sizeof v, trace) != sizeof v)
      die("trace event");
}

static void
payload(const void *data, size_t len)
{
   if (len && fwrite(data, 1, len, trace) != len)
      die("trace payload");
}

static png_voidp PNGCBAPI
getmem(png_structp p, png_alloc_size_t n)
{
   unsigned int id = ++allocs;
   (void)p;
   if (id >= MAX_ALLOCS)
      die("alloc count");
   event(1, id, n);
   if (id == fail_alloc)
      return NULL;
   if (!(blocks[id] = malloc(n)))
      die("system allocation failed");
   sizes[id] = n;
   ++nlive;
   return blocks[id];
}

static void PNGCBAPI
putmem(png_structp p, png_voidp mem)
{
   unsigned int id;
   (void)p;
   if (!mem)
      return;
   for (id = 1; id <= allocs; ++id)
      if (mem == blocks[id])
      {
         event(2, id, sizes[id]);
         blocks[id] = NULL;
         free(mem);
         --nlive;
         return;
      }
   die("invalid free");
}

static void PNGCBAPI
output(png_structp p, png_bytep data, size_t n)
{
   if (ended)
      die("output after error");
   event(3, ++writes, n);
   payload(data, n);
   if (writes == fail_write)
      png_error(p, "test failed write");
   total_bytes += n;
}

static void PNGCBAPI
sync_out(png_structp p)
{
   (void)p;
   ++flushes;
   event(4, writes, 0);
}

static void PNGCBAPI
progress(png_structp p, png_uint_32 y, int pass)
{
   (void)p;
   event(5, y, pass);
}

static void PNGCBAPI
warn_fn(png_structp p, png_const_charp s)
{
   (void)p;
   event(6, strlen(s), 0);
   payload(s, strlen(s));
   ++warnings;
}

static void PNGCBAPI
error_fn(png_structp p, png_const_charp s)
{
   size_t n = strlen(s);
   event(7, n, 0);
   payload(s, n);
   ++errors;
   ended = 1;
   if (flush_probe)
      ++flush_probe_errors;
   if (!fail_alloc && !fail_write && !flush_probe)
      fprintf(stderr, "case %u unexpected error: %s\n", case_no, s);
   png_longjmp(p, 1);
}

static void PNGCBAPI
change_row(png_structp p, png_row_infop ri, png_bytep data)
{
   event(8, png_get_current_row_number(p), png_get_current_pass_number(p));
   event(9, ri->rowbytes, ri->pixel_depth);
   data[0] ^= (png_byte)(ri->width * 17U);
   ++transforms;
}

static const struct fmt
{
   int color, depth;
} formats[] = {{0, 1}, {0, 2}, {0, 4}, {0, 8}, {0, 16}, {2, 8}, {2, 16}, {3, 1},
               {3, 2}, {3, 4}, {3, 8}, {4, 8}, {4, 16}, {6, 8}, {6, 16}};

static const unsigned int widths[] = {
    1,    2,    3,    4,    5,    7,    8,    9,    12,  15,  16,   17,   18,
    19,   20,   21,   22,   23,   24,   25,   31,   32,  33,  34,   35,   36,
    37,   39,   40,   41,   42,   43,   44,   47,   48,  49,  60,   63,   64,
    65,   66,   67,   68,   69,   70,   71,   72,   73,  79,  80,   81,   83,
    84,   85,   86,   87,   95,   96,   97,   127,  128, 129, 170,  171,  172,
    191,  192,  193,  255,  256,  257,  258,  511,  512, 513, 1023, 1024, 1025,
    2047, 2048, 2049, 4095, 4096, 4097, 8191, 8192, 8193};

static void
metadata(int color, int depth, unsigned int mode)
{
   png_color palette[256];
   png_byte alpha[256];
   png_color_16 key;
   png_color_8 sig;
   unsigned int i;
   int n = 1 << depth;
   png_text text;
   png_unknown_chunk chunk;
   static png_byte chunk_data[6] = {0, 1, 2, 128, 254, 255};
   memset(&key, 0, sizeof key);
   key.gray = key.red = key.green = key.blue = 1;
   key.index = 1;
   if (color == 3)
   {
      for (i = 0; i < (unsigned int)n; ++i)
      {
         palette[i].red = (png_byte)i;
         palette[i].green = (png_byte)(255 - i);
         palette[i].blue = (png_byte)(i * 41);
         alpha[i] = (png_byte)(37 * i);
      }
      png_set_PLTE(pp, ip, palette, n);
      png_set_tRNS(pp, ip, alpha, n, NULL);
   }
   else if ((color == 0 || color == 2) && (mode & 1))
      png_set_tRNS(pp, ip, NULL, 0, &key);
   if (!(mode & 2))
      return;
   memset(&sig, 0, sizeof sig);
   sig.red = sig.green = sig.blue = sig.alpha = sig.gray =
       (png_byte)(color == 3 ? 8 : depth);
   png_set_sBIT(pp, ip, &sig);
   png_set_bKGD(pp, ip, &key);
   if (icclen && (color == 2 || color == 6) && (mode & 4))
      png_set_iCCP(pp, ip, "test RGB", 0, icc, (png_uint_32)icclen);
   else
      png_set_sRGB_gAMA_and_cHRM(pp, ip, PNG_sRGB_INTENT_PERCEPTUAL);
   png_set_pHYs(pp, ip, 2835, 2835, PNG_RESOLUTION_METER);
   memset(&chunk, 0, sizeof chunk);
   memcpy(chunk.name, "vpAg", 5);
   chunk.size = sizeof chunk_data;
   chunk.data = chunk_data;
   chunk.location = PNG_HAVE_IHDR;
   png_set_keep_unknown_chunks(pp, PNG_HANDLE_CHUNK_ALWAYS, NULL, 0);
   png_set_unknown_chunks(pp, ip, &chunk, 1);
   png_set_unknown_chunk_location(pp, ip, 0, PNG_HAVE_IHDR);
   memset(&text, 0, sizeof text);
   text.compression = PNG_TEXT_COMPRESSION_zTXt;
   text.key = "Before";
   text.text = "compressed text before IDAT";
   png_set_text(pp, ip, &text, 1);
}

static void
finish_metadata(void)
{
   png_text text;
   memset(&text, 0, sizeof text);
   text.compression = PNG_ITXT_COMPRESSION_zTXt;
   text.key = "After";
   text.lang = "en";
   text.lang_key = "After";
   text.text = "compressed text after IDAT";
   png_set_text(pp, ip, &text, 1);
}

static void
start(void)
{
   event(100, case_no, ((uint64_t)fail_write << 32) + fail_alloc);
   ++runs;
   allocs = writes = nlive = 0;
   pp = NULL;
   ip = NULL;
   ended = 0;
   pp = png_create_write_struct_2(PNG_LIBPNG_VER_STRING, NULL, error_fn,
                                  warn_fn, NULL, getmem, putmem);
}

static void
cleanup(int animation)
{
   unsigned int i;
   if (pp)
      png_destroy_write_struct(&pp, &ip);
   if (pp || ip)
      die("destroy left live handles");
   if (!animation && nlive)
      die("live blocks after destruction");
   /* Record unreleased allocations even when running against a parent
    * with a frame-reset leak. Release them in the harness after tracing. */
   for (i = 1; i <= allocs; ++i)
      if (blocks[i])
      {
         event(10, i, sizes[i]);
         ++frames_lost;
         frames_bytes += (unsigned int)sizes[i];
         free(blocks[i]);
         blocks[i] = NULL;
      }
   if (ended && !fail_alloc && !fail_write && !flush_probe)
      die("ordinary encode failed");
   if (fail_write && !ended)
      die("output failure not observed");
   event(101, ended, nlive);
}

static void
classic(unsigned int num, unsigned int count)
{
   volatile unsigned int w, h, mode;
   unsigned int y, x, format;
   volatile int inter, mask, level, change, image;
   int passes, pass, channels, raw, color, depth;
   volatile int pack, filler;
   case_no = num;
   seed = 0x8170f101U + 937 * case_no;
   format = num % COUNT(formats);
   w = widths[(num * 47 + num / COUNT(formats)) % COUNT(widths)];
   h = 1 + (rnd() >> 16) % ROWS;
   if (w > 1025)
      h = 3 + (h % 4);
   mode = rnd() >> 10;
   inter = (int)(mode % 3 == 0);
   change = (mode & 8) != 0;
   image = (mode & 16) != 0;
   level = (int)((rnd() >> 24) % 11) - 1;
   mask = change ? PNG_ALL_FILTERS
                 : (int)(1 + (rnd() >> 24) % 31) * PNG_FILTER_NONE;
   if (num < 6)
   {
      mask = (int)num % 5;
      change = image = inter = 0;
      format = 13;
      w = 257;
      h = 9;
   }
   if (num >= 6 && num < 37)
   {
      mask = (int)(num - 5) * PNG_FILTER_NONE;
      change = image = 0;
      format = 5;
      w = 171;
      h = 9;
   }
   if (num == count)
   {
      /* Representative case used for exhaustive failures. */
      format = 13;
      w = 513;
      h = 9;
      mode = 2 | 8 | 32;
      inter = 0;
      image = 0;
      change = 1;
      level = 3;
      mask = PNG_ALL_FILTERS;
   }
   color = formats[format].color;
   depth = formats[format].depth;
   pack = depth < 8 && (mode & 32);
   filler = color == 2 && depth == 8 && (mode & 64);
   channels = (color == 2 ? 3 : color == 4 ? 2 : color == 6 ? 4 : 1) + filler;
   raw = (int)((w * channels * (pack ? 8 : depth) + 7) / 8);
   if (raw > MAX_ROW)
      die("row too wide");
   for (y = 0; y < h; ++y)
   {
      rowptrs[y] = samples[y];
      for (x = 0; x < (unsigned int)raw; ++x)
      {
         png_byte v = (png_byte)(rnd() >> 24);
         if (y % 7 == 1)
            v = 0;
         else if (y % 7 == 3)
            v = samples[y - 1][x];
         else if (y % 7 == 4)
            v = 128;
         else if (y % 7 == 5)
            v = (png_byte)(x / 13 + y);
         samples[y][x] = pack ? (png_byte)(v & ((1 << depth) - 1)) : v;
      }
   }

   start();
   if (!pp)
   {
      if (!fail_alloc)
         die("create");
      goto end;
   }
   if (setjmp(png_jmpbuf(pp)))
      goto end;
   ip = png_create_info_struct(pp);
   if (!ip)
   {
      if (!fail_alloc)
         die("info");
      goto end;
   }
   png_set_write_fn(pp, NULL, output, sync_out);
   png_set_write_status_fn(pp, progress);
   png_set_filter(pp, PNG_FILTER_TYPE_BASE, mask);
   png_set_compression_level(pp, level);
   if (mode & 128)
      png_set_compression_strategy(pp, Z_RLE);
   if (mode & 256)
      png_set_compression_mem_level(pp, 5);
   if (mode & 512)
      png_set_compression_window_bits(pp, 12);
   if (mode & 32)
      png_set_compression_buffer_size(pp, 257);
   if ((!inter || flush_probe) && (mode & 1024))
      png_set_flush(pp, 2);
   png_set_IHDR(pp, ip, w, h, depth, color, inter, 0, 0);
   metadata(color, depth, mode);
   png_write_info(pp, ip);
   if (depth == 16 && (mode & 16))
      png_set_swap(pp);
   if (pack)
      png_set_packing(pp);
   else if (depth < 8 && (mode & 64))
      png_set_packswap(pp);
   if (filler)
      png_set_filler(pp, 0, PNG_FILLER_AFTER);
   if ((color == 2 || color == 6) && (mode & 2048))
      png_set_bgr(pp);
   if (color == 4 || color == 6)
   {
      if (mode & 4)
         png_set_invert_alpha(pp);
      if (mode & 64)
         png_set_swap_alpha(pp);
   }
   if (color != 3 && depth >= 8 && (mode & 4096))
      png_set_write_user_transform_fn(pp, change_row);
   if (image)
      png_write_image(pp, rowptrs);
   else
   {
      passes = inter ? png_set_interlace_handling(pp) : 1;
      for (pass = 0; pass < passes; ++pass)
         for (y = 0; y < h; ++y)
         {
            if (change && y)
            {
               int m = (int)((rnd() >> 16) % 36);
               png_set_filter(pp, 0, m < 5 ? m : (m - 4) * PNG_FILTER_NONE);
            }
#ifdef PNG_TARGET_SPECIFIC_CODE
            if (mode & 8192)
            {
               int old =
                   png_set_option(pp, PNG_TARGET_SPECIFIC_CODE, y % 3 != 1);
               event(11, y, old);
            }
#endif
            png_write_row(pp, samples[y]);
            if (!inter && y == 1 && h > 2 && (mode & 32) &&
                (flush_probe || !(mode & 1024)))
               png_write_flush(pp);
         }
   }
   if (mode & 2)
      finish_metadata();
   png_write_end(pp, ip);
end:
   cleanup(0);
}

static void
animation(void)
{
#ifdef PNG_WRITE_APNG_SUPPORTED
   unsigned frame, y, x;
   case_no = 900000;
   ++has_apng;
   seed = 89023;
   start();
   if (!pp)
      die("animation allocation");
   if (setjmp(png_jmpbuf(pp)))
      goto end;
   ip = png_create_info_struct(pp);
   if (!ip)
      die("APNG info");
   png_set_write_fn(pp, NULL, output, sync_out);
   png_set_write_status_fn(pp, progress);
   png_set_IHDR(pp, ip, 513, 10, 8, 6, 0, 0, 0);
   png_set_filter(pp, 0, PNG_ALL_FILTERS);
   png_set_acTL(pp, ip, 3, 1);
   png_write_info(pp, ip);
   for (frame = 0; frame < 3; ++frame)
   {
      png_uint_32 w = 513 - 129 * frame, h = 10 - frame;
      for (y = 0; y < h; ++y)
      {
         rowptrs[y] = samples[y];
         for (x = 0; x < w * 4; ++x)
            samples[y][x] = (png_byte)(rnd() >> 24);
      }
      png_write_frame_head(pp, ip, rowptrs, w, h, frame, 0, 1, 25, 0, 0);
      png_write_image(pp, rowptrs);
      png_write_frame_tail(pp, ip);
   }
   png_write_end(pp, ip);
end:
   cleanup(1);
#endif
}

static void
simple(void)
{
   static const png_uint_32 formats_simple[] = {
       PNG_FORMAT_GRAY,       PNG_FORMAT_GA,
       PNG_FORMAT_RGB,        PNG_FORMAT_RGBA,
       PNG_FORMAT_BGRA,       PNG_FORMAT_ARGB,
       PNG_FORMAT_LINEAR_RGB, PNG_FORMAT_LINEAR_RGB_ALPHA,
       PNG_FORMAT_LINEAR_Y,   PNG_FORMAT_RGBA_COLORMAP};
   unsigned int f, negative, fast;
   for (f = 0; f < COUNT(formats_simple); ++f)
      for (negative = 0; negative < 2; ++negative)
         for (fast = 0; fast < 2; ++fast)
         {
            png_image image;
            png_int_32 stride;
            png_alloc_size_t size, avail, maximum;
            unsigned char *input, *buffer, *expected;
            unsigned char palette[4 * 256];
            unsigned int i, variant;
            int convert = (f >= 6 && f <= 8 && fast);
            memset(&image, 0, sizeof image);
            image.version = PNG_IMAGE_VERSION;
            image.width = 259;
            image.height = 17;
            image.format = formats_simple[f];
            if (fast)
               image.flags |= PNG_IMAGE_FLAG_FAST;
            if ((image.format & PNG_FORMAT_FLAG_COLORMAP) != 0)
               image.colormap_entries = 256;
            stride = (png_int_32)PNG_IMAGE_ROW_STRIDE(image) + 7;
            size = PNG_IMAGE_BUFFER_SIZE(image, stride);
            if (negative)
               stride = -stride;
            case_no = 800000 + 4 * f + 2 * negative + fast;
            seed = 119 + case_no;
            input = malloc(size);
            if (!input)
               die("simple image");
            for (i = 0; i < size; ++i)
               input[i] = (unsigned char)(rnd() >> 24);
            if (image.format == PNG_FORMAT_LINEAR_RGB_ALPHA)
            {
               unsigned int y, x;
               for (y = 0; y < image.height; ++y)
               {
                  png_uint_16 *r = (png_uint_16 *)input + y * abs(stride);
                  for (x = 0; x < image.width * 4; x += 4)
                     r[x + 3] = 65535;
               }
            }
            for (i = 0; i < sizeof palette; ++i)
               palette[i] = (unsigned char)(rnd() >> 24);
            size = 0;
            if (!png_image_write_to_memory(&image, NULL, &size, convert, input,
                                           stride, palette))
               die(image.message);
            maximum = PNG_IMAGE_PNG_SIZE_MAX(image);
            if (!size || size > maximum)
               die("simple maximum");
            event(20, case_no, size);
            expected = malloc(size);
            buffer = malloc(maximum + 1);
            if (!expected || !buffer)
               die("output memory");
            for (variant = 0; variant < 3; ++variant)
            {
               int result;
               size_t cap = variant == 0   ? size
                            : variant == 1 ? size - 1
                                           : maximum;
               memset(buffer, 0x58, maximum + 1);
               avail = cap;
               result = png_image_write_to_memory(
                   &image, buffer, &avail, convert, input, stride, palette);
               event(21, result, avail);
               event(22, image.warning_or_error, strlen(image.message));
               payload(image.message, strlen(image.message));
               if (buffer[cap] != 0x58 || (!!result) != (variant != 1))
                  die("simple bounds");
               if (result && avail != size)
                  die("simple size changed");
               if (variant == 0)
                  memcpy(expected, buffer, size);
               if (variant == 2 && memcmp(buffer, expected, size))
                  die("simple repeat");
               payload(buffer, cap);
               ++simple_runs;
            }
            png_image_free(&image);
            free(buffer);
            free(expected);
            free(input);
         }
}

int
main(int argc, char **argv)
{
   unsigned i, num_alloc, num_write, count;
   FILE *in;
   if (argc < 3)
   {
      fprintf(stderr, "usage: sequences TRACE RGB.icc [CASES]\n");
      return 2;
   }
   trace = fopen(argv[1], "wb");
   if (!trace)
      die("trace file");
   if (strcmp(argv[2], "-"))
   {
      in = fopen(argv[2], "rb");
      if (!in)
         die("open profile");
      icclen = fread(icc, 1, sizeof icc, in);
      if (!feof(in) || !icclen || fclose(in))
         die("profile length");
   }
   count = argc >= 4 ? (unsigned int)strtoul(argv[3], NULL, 10) : 2048;
   for (i = 0; i < count; ++i)
      classic(i, count);
   classic(count, count);
   num_alloc = allocs;
   num_write = writes;
   for (i = 1; i <= num_alloc; ++i)
   {
      fail_alloc = i;
      classic(count, count);
      ++failed_allocs;
   }
   fail_alloc = 0;
   for (i = 1; i <= num_write; ++i)
   {
      fail_write = i;
      classic(count, count);
      ++failed_writes;
   }
   fail_write = 0;
   /* Preserve even the parent errors for double flush and a periodic
    * flush at the last interlaced row followed by compressed text. */
   flush_probe = 1;
   classic(0, count);
   classic(43, count);
   flush_probe = 0;
   simple();
   animation();
   if (ferror(trace) || fclose(trace))
      die("close trace");
   printf("libpng=%s cases=%u runs=%u alloc-failures=%u write-failures=%u "
          "simple=%u warnings=%u errors=%u flushes=%u transforms=%u output=%zu "
          "flush-probe-errors=%u animations=%u unreleased-frame-blocks=%u "
          "unreleased-frame-bytes=%u\n",
          png_get_libpng_ver(NULL), count + 1, runs, failed_allocs,
          failed_writes, simple_runs, warnings, errors, flushes, transforms,
          total_bytes, flush_probe_errors, has_apng, frames_lost, frames_bytes);
   return 0;
}
