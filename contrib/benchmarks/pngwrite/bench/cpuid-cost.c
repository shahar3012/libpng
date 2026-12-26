/* Distributed under the libpng license, see png.h. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <time.h>
#include <cpuid.h>
#include <immintrin.h>

static unsigned long long
t(void)
{
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

__attribute__((target("xsave"))) int
main(void)
{
   unsigned long long n;
   unsigned a, b, c, d, i, acc = 0;
   unsigned int turns = 1000;
   for (int j = 0; j < 3; ++j)
   {
      n = t();
      for (i = 0; i < turns; ++i)
      {
         __cpuid(0, a, b, c, d);
         acc += b;
         __cpuid(1, a, b, c, d);
         acc += c;
         __cpuid_count(7, 0, a, b, c, d);
         acc += b;
      }
      printf("3 x cpuid: %llu ns per iteration\n", (t() - n) / turns);
      n = t();
      for (i = 0; i < turns; ++i)
         acc += _xgetbv(0);
      printf("xgetbv: %llu ns per iteration\n", (t() - n) / turns);
   }
   printf("%u\n", acc);
}
