#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "fnjson.h"
#include "fnConfig.h"
#include "samlib.h"

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

// fnjson.cpp only reads the JSON logging flag, which is off by default.
fnConfig Config;
fnConfig::fnConfig() {}

namespace
{

std::string query(const std::string &document, const std::string &path)
{
    FNJSON json;
    json.setLineEnding("\n");
    json.setDocument(document);
    REQUIRE(json.parse());
    json.setReadQuery(path, 0);

    std::string value(json.available(), '\0');
    json.readValue(reinterpret_cast<uint8_t *>(value.data()), value.size());
    return value;
}

} // namespace

TEST_CASE("an array's items come back one per line")
{
    CHECK(query(R"({"tags":["a","b"]})", "/tags") == "a\nb\n");
}

TEST_CASE("an empty object is an empty line")
{
    CHECK(query(R"({"media":{}})", "/media") == "\n");
}

TEST_CASE("an empty array is an empty line")
{
    CHECK(query(R"({"tags":[]})", "/tags") == "\n");
}

TEST_CASE("an empty array inside the queried object keeps its line")
{
    CHECK(query(R"({"id":7,"tags":[],"name":"x"})", "") == "id\n7\ntags\n\nname\nx\n");
}
