/* Measurement-only: record the actual adjusted deflate settings, filtered
 * row fragments and flushes forwarded by the writer. See instrument.py.
 * Distributed under the libpng license, see png.h.
 */
#include "pngwritebench.c"

static FILE *records;

static void
store(unsigned value)
{
   unsigned char bytes[] = {(unsigned char)(value >> 24),
                            (unsigned char)(value >> 16),
                            (unsigned char)(value >> 8), (unsigned char)value};
   if (fwrite(bytes, 1, 4, records) != 4)
      fail("trace output");
}

void
bench_begin(int compression, int method, int window, int mem, int strategy,
            unsigned int buffer)
{
   const char *base = strrchr(name, '/');
   const char *root = getenv("PNG_CAPTURE_DIR");
   char fname[4096];
   int n;
   if (!root || !directory || !strcmp(root, directory) || records)
      fail("set PNG_CAPTURE_DIR and a distinct --dir= output directory");
   n = snprintf(fname, sizeof fname, "%s/%s.rows", root,
                base ? base + 1 : name);
   if (n < 0 || (size_t)n >= sizeof fname || !(records = fopen(fname, "wb")))
      fail("trace file");
   if (fwrite("PNGRW01\n", 1, 8, records) != 8)
      fail("trace header");
   store((unsigned)(compression + 1)); /* -1 through 9 */
   store((unsigned)method);
   store((unsigned)window);
   store((unsigned)mem);
   store((unsigned)strategy);
   store(buffer);
}

void
bench_record(const png_byte *p, size_t n, int action)
{
   if (n > UINT32_MAX || !records)
      fail("unexpected record");
   store((unsigned)n);
   store((unsigned)action);
   if (n && fwrite(p, 1, n, records) != n)
      fail("trace row");
   if (action == Z_FINISH)
   {
      if (fclose(records))
         fail("trace close");
      records = NULL;
   }
}
