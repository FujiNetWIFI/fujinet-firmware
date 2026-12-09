#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <vector>

#include "mediaType.h"

namespace
{

// The build forces FNIO_IS_STDIO for this target, so fnFile is std::FILE.
#define MEDIATYPE_TEST_FILE "applemediatype_test.tmp"

fnFile *image_starting(const char *start, uint32_t &size)
{
  fnFile *file = fopen(MEDIATYPE_TEST_FILE, "w+b");
  REQUIRE(file != nullptr);
  std::vector<uint8_t> image(8192, 0);
  for (size_t idx = 0; start[idx]; idx++)
    image[idx] = start[idx];
  REQUIRE(fwrite(image.data(), 1, image.size(), file) == image.size());
  size = image.size();
  return file;
}

} // namespace

TEST_CASE("an image starting with a 2MG header is 2MG by any name")
{
  uint32_t size;
  fnFile *file = image_starting("2IMG", size);
  for (const char *name : {"GAME.2MG", "game.po", "config"})
  {
    CAPTURE(name);
    CHECK(MediaType::discover_mediatype(file, name, size, MEDIATYPE_UNKNOWN)
          == MEDIATYPE_2MG);
  }
  CHECK(MediaType::discover_mediatype(file, "config", size, MEDIATYPE_PO) == MEDIATYPE_2MG);
  fclose(file);
  remove(MEDIATYPE_TEST_FILE);
}

TEST_CASE("a plain image takes the type given, or its name's")
{
  uint32_t size;
  fnFile *file = image_starting("", size);
  CHECK(MediaType::discover_mediatype(file, "game.po", size, MEDIATYPE_UNKNOWN) == MEDIATYPE_PO);
  CHECK(MediaType::discover_mediatype(file, "config", size, MEDIATYPE_PO) == MEDIATYPE_PO);
  fclose(file);
  remove(MEDIATYPE_TEST_FILE);
}

TEST_CASE("directory entries call a .2mg name 2MG")
{
  CHECK(MediaType::discover_mediatype("GAME.2MG") == MEDIATYPE_2MG);
  CHECK(MediaType::discover_mediatype("game.po") == MEDIATYPE_PO);
}
