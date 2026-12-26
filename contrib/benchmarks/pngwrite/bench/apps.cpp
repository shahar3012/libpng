// Exercise production PNG call sites. Build once per API and load each
// same-series shared libpng through LD_LIBRARY_PATH. Input loading is
// excluded. Output allocation, conversions in the save call and release
// are included. Distributed under the libpng license, see png.h.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <dlfcn.h>
#include <string>
#include <vector>
#if defined(APP_QT)
#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtGui/QImage>
#elif defined(APP_GD)
#include <gd.h>
#elif defined(APP_CV)
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#else
#error Select an application
#endif

static const char *dir = nullptr;
static std::string path;

static void
fail(const char *why)
{
   std::fprintf(stderr, "%s: %s\n", path.c_str(), why);
   std::exit(1);
}

static void
record(const void *p, std::size_t n)
{
   if (!dir)
      return;
   std::FILE *f = std::fopen(path.c_str(), "wb");
   if (!f || std::fwrite(p, 1, n, f) != n || std::fclose(f))
      fail("record");
}

static void
run(const char *name)
{
   const char *base = std::strrchr(name, '/');
   base = base ? base + 1 : name;
   path = dir ? std::string(dir) + "/" + base : name;
   if (dir && path == name)
      fail("input path as output");
   unsigned char hdr[29];
   std::FILE *f = std::fopen(name, "rb");
   if (!f || std::fread(hdr, 1, sizeof hdr, f) != sizeof hdr)
      fail("read IHDR");
   std::rewind(f);
#if defined(APP_QT)
   QImage image(QString::fromUtf8(name));
   if (image.isNull())
      fail("Qt load");
   int w = image.width(), h = image.height();
   std::size_t raw = image.sizeInBytes();
#elif defined(APP_GD)
   gdImagePtr image = gdImageCreateFromPng(f);
   if (!image)
      fail("GD load");
   int w = gdImageSX(image), h = gdImageSY(image);
   std::size_t raw = std::size_t(w) * h * (gdImageTrueColor(image) ? 4 : 1);
#elif defined(APP_CV)
   cv::Mat image = cv::imread(name, cv::IMREAD_UNCHANGED);
   if (image.empty())
      fail("OpenCV load");
   int w = image.cols, h = image.rows;
   std::size_t raw = image.total() * image.elemSize();
#endif
   std::fclose(f);
   int batch = dir || raw >= 65536 ? 1 : raw <= 2048 ? 32 : int(65536 / raw);
   std::size_t output = 0;
   auto t = std::chrono::steady_clock::now();
   for (int k = 0; k < batch; ++k)
   {
#if defined(APP_QT)
      QByteArray dest;
      QBuffer data(&dest);
      if (!data.open(QIODevice::WriteOnly) || !image.save(&data, "PNG"))
         fail("Qt save");
      data.close();
      output = dest.size();
      record(dest.constData(), output);
#elif defined(APP_GD)
      int bytes = 0;
      void *dest = gdImagePngPtr(image, &bytes);
      if (!dest || bytes <= 0)
         fail("GD save");
      output = bytes;
      record(dest, output);
      gdFree(dest);
#elif defined(APP_CV)
      std::vector<unsigned char> dest;
      if (!cv::imencode(".png", image, dest))
         fail("OpenCV save");
      output = dest.size();
      record(dest.data(), output);
#endif
   }
   auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                 std::chrono::steady_clock::now() - t)
                 .count() /
             batch;
   std::printf("%s,%d,%d,%d,%d,%d,%zu,%zu,%d,%lld\n", base, w, h, hdr[24],
               hdr[25], hdr[28], raw, output, batch,
               static_cast<long long>(ns));
#if defined(APP_GD)
   gdImageDestroy(image);
#endif
}

int
main(int argc, char **argv)
{
#if defined(APP_QT)
   QCoreApplication app(argc, argv);
#elif defined(APP_CV)
   cv::setNumThreads(1);
#endif
   Dl_info lib;
   void *sym = dlsym(RTLD_DEFAULT, "png_write_row");
   if (!sym || !dladdr(sym, &lib))
      fail("libpng not linked");
   std::fprintf(stderr, "loaded %s\n", lib.dli_fname);
   std::puts("file,width,height,depth,color,interlace,raw_bytes,output_bytes,"
             "batch,encode_ns");
   for (int i = 1; i < argc; ++i)
   {
      if (!std::strncmp(argv[i], "--dir=", 6))
         dir = argv[i] + 6;
      else
         run(argv[i]);
   }
}
