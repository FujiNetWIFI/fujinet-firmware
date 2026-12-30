#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"
#include "codepage.h"

int helper_first_name(int port, int encoding, char *name, size_t name_len);
}

static constexpr char REFUSED[] = "<refused>";

static std::string to_server(char encoding, std::string path)
{
    char out[AFP_MAX_PATH];
    if (convert_path_to_afp(encoding, out, &path[0], sizeof(out)) != 0) return REFUSED;
    return out;
}

static std::string from_server(char encoding, std::string name)
{
    char out[AFP_MAX_PATH];
    if (convert_path_to_unix(encoding, out, &name[0], sizeof(out)) != 0) return REFUSED;
    return out;
}

TEST_CASE("long names travel as MacRoman")
{
    CHECK(to_server(kFPLongName, "/Caf\xc3\xa9/Read Me") == "/Caf\x8e/Read Me");
    CHECK(from_server(kFPLongName, "Caf\x8e") == "Caf\xc3\xa9");
    CHECK(from_server(kFPLongName, "Andr\x8e\xd5s Mac") == "Andr\xc3\xa9\xe2\x80\x99s Mac");
}

TEST_CASE("a path MacRoman cannot hold is refused")
{
    CHECK(to_server(kFPLongName, "/\xe6\x97\xa5.txt") == REFUSED);
}

TEST_CASE("UTF-8 names are decomposed on the server and composed here")
{
    CHECK(to_server(kFPUTF8Name, "/\xc3\xa4.txt") == "/a\xcc\x88.txt");
    CHECK(from_server(kFPUTF8Name, "a\xcc\x88.txt") == "\xc3\xa4.txt");
    // e, circumflex and acute become one character.
    CHECK(from_server(kFPUTF8Name, "Vie\xcc\x82\xcc\x81t") == "Vi\xe1\xba\xbft");
}

TEST_CASE("a UTF-8 name that cannot be composed is unchanged")
{
    for (const char *name : {"", "plain", "\xf0\x9f\x92\xbe disk", "q\xcc\x88", "bad\xff!",
                             "cut\xc3", "cut\xe2\x82", "\xc0\xaf", "\xed\xa0\x80"})
    {
        CAPTURE(name);
        CHECK(from_server(kFPUTF8Name, name) == name);
    }
}

TEST_CASE("a mark does not combine across bytes that are not UTF-8")
{
    CHECK(from_server(kFPUTF8Name, "a\xff\xcc\x88") == "a\xff\xcc\x88");
}

TEST_CASE("a long UTF-8 name fits, and one that does not is refused")
{
    const std::string longest(AFP_MAX_PATH - 1, 'x');
    CHECK(from_server(kFPUTF8Name, longest) == longest);
    CHECK(from_server(kFPUTF8Name, longest + "x") == REFUSED);
}

TEST_CASE("a refused UTF-8 name ends between two characters")
{
    char out[5];
    CHECK(convert_utf8dec_to_utf8pre("ab\xe2\x82\xac", 5, out, sizeof(out)) == -1);
    CHECK(std::string(out) == "ab");
}

// A listing of one file, up to the characters of its name.
struct OneFileListing
{
    u16be_t file_bitmap;
    u16be_t folder_bitmap;
    u16be_t count;
    uint8_t entry_length;
    uint8_t is_folder;
    u16be_t name_offset; // From this field on.
    uint8_t name_length;
} __attribute__((packed));

static DSIReply list_one_file(const std::string &name)
{
    OneFileListing listing = {};
    listing.file_bitmap = kFPLongNameBit;
    listing.folder_bitmap = kFPLongNameBit;
    listing.count = 1;
    listing.entry_length = static_cast<uint8_t>(
        sizeof(listing) - offsetof(OneFileListing, entry_length) + name.size());
    listing.name_offset = sizeof(listing.name_offset);
    listing.name_length = static_cast<uint8_t>(name.size());

    DSIReply reply;
    reply.payload = wire_bytes(listing);
    reply.payload.insert(reply.payload.end(), name.begin(), name.end());
    return reply;
}

static std::string listed_name(int encoding, const std::string &name)
{
    int requests = 0;
    AFPTestServer server([&](const DSIRequest &) {
        // The second request finds the end of the listing.
        return requests++ == 0 ? list_one_file(name) : DSIReply{kFPObjectNotFound, {}};
    });
    char listed[AFP_MAX_PATH] = "";
    CHECK(helper_first_name(server.port(), encoding, listed, sizeof(listed)) == 0);
    return listed;
}

TEST_CASE("a folder lists its names converted")
{
    CHECK(listed_name(kFPLongName, "Caf\x8e") == "Caf\xc3\xa9");
    CHECK(listed_name(kFPUTF8Name, "a\xcc\x88.txt") == "\xc3\xa4.txt");
}

TEST_CASE("a name that cannot be converted is listed as the server sent it")
{
    // The library does not translate short names.
    CHECK(from_server(kFPShortName, "NOTES") == REFUSED);
    CHECK(listed_name(kFPShortName, "NOTES") == "NOTES");
}
