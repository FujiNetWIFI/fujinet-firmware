#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AFPPath.h"

TEST_CASE("a file inside a volume")
{
    AFPPath split = afp_split_path("/meatloaf/apps/readme.txt");
    CHECK(split.volume == "meatloaf");
    CHECK(split.path == "/apps/readme.txt");
}

TEST_CASE("the volume root, with and without a trailing slash")
{
    AFPPath bare = afp_split_path("/meatloaf");
    CHECK(bare.volume == "meatloaf");
    CHECK(bare.path == "/");

    AFPPath slash = afp_split_path("/meatloaf/");
    CHECK(slash.volume == "meatloaf");
    CHECK(slash.path == "/");
}

TEST_CASE("no volume at all")
{
    for (const char *url : {"", "/", "//"})
    {
        CAPTURE(url);
        AFPPath split = afp_split_path(url);
        CHECK(split.volume.empty());
        CHECK(split.path.empty());
    }
}

TEST_CASE("a directory keeps no trailing slash")
{
    AFPPath split = afp_split_path("/meatloaf/apps/games/");
    CHECK(split.volume == "meatloaf");
    CHECK(split.path == "/apps/games");
}

TEST_CASE("leading slashes are optional and may repeat")
{
    AFPPath none = afp_split_path("meatloaf/apps");
    CHECK(none.volume == "meatloaf");
    CHECK(none.path == "/apps");

    AFPPath two = afp_split_path("//meatloaf/apps");
    CHECK(two.volume == "meatloaf");
    CHECK(two.path == "/apps");
}

TEST_CASE("names with spaces and dots pass through")
{
    AFPPath split = afp_split_path("/My Volume/Some Folder/a.b.c");
    CHECK(split.volume == "My Volume");
    CHECK(split.path == "/Some Folder/a.b.c");
}
