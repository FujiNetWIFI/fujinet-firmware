#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

unsigned long long helper_file_field(char *block, int is_folder, unsigned int bitmap);
void helper_file_name(char *block, unsigned int bitmap, char *name, size_t name_len);
unsigned long long helper_volume_field(char *reply, unsigned int size, unsigned int bitmap);
long long helper_server_time(char *reply, unsigned int size);
int helper_set_parms(int port, const char *name);
}

// The library's protocol code is built for this test so that a misaligned
// access stops the program, see CMakeLists.txt.

static constexpr unsigned int START_OF_2000 = 946684800;

// The value of a field whose bytes are 1, 2, 3 and so on.
static constexpr uint64_t COUNT_16 = 0x0102;
static constexpr uint64_t COUNT_32 = 0x01020304;
static constexpr uint64_t COUNT_64 = 0x0102030405060708;
static constexpr uint64_t COUNT_DATE = COUNT_32 + START_OF_2000;

struct FieldCase
{
    unsigned int bitmap;
    uint64_t expected;
};

static constexpr FieldCase SHARED_FIELDS[] = {
    {kFPAttributeBit, COUNT_16}, {kFPParentDirIDBit, COUNT_32}, {kFPCreateDateBit, COUNT_DATE},
    {kFPModDateBit, COUNT_DATE}, {kFPBackupDateBit, COUNT_DATE}, {kFPNodeIDBit, COUNT_32},
    {kFPExtRsrcForkLenBit, COUNT_64},
};

static constexpr FieldCase FOLDER_FIELDS[] = {
    {kFPOffspringCountBit, COUNT_16},
    {kFPOwnerIDBit, COUNT_32},
    {kFPGroupIDBit, COUNT_32},
    {kFPAccessRightsBit, COUNT_32},
};

static constexpr FieldCase FILE_FIELDS[] = {
    {kFPDataForkLenBit, COUNT_32},
    {kFPRsrcForkLenBit, COUNT_32},
    {kFPExtDataForkLenBit, COUNT_64},
};

static constexpr FieldCase VOLUME_FIELDS[] = {
    {kFPVolAttributeBit, COUNT_16},     {kFPVolSignatureBit, COUNT_16},
    {kFPVolCreateDateBit, COUNT_DATE},  {kFPVolModDateBit, COUNT_DATE},
    {kFPVolBackupDateBit, COUNT_DATE},  {kFPVolIDBit, COUNT_16},
    {kFPVolBytesFreeBit, COUNT_32},     {kFPVolBytesTotalBit, COUNT_32},
    {kFPVolBlockSizeBit, COUNT_32},
};

// Puts the same bytes at an even and at an odd address.
template <typename Call> static void at_both_alignments(const ByteBuffer &bytes, Call call)
{
    alignas(8) char buffer[64] = {};
    REQUIRE(bytes.size() < sizeof(buffer));
    for (size_t offset : {0, 1})
    {
        CAPTURE(offset);
        std::copy(bytes.begin(), bytes.end(), buffer + offset);
        call(buffer + offset);
    }
}

static const ByteBuffer COUNT = {1, 2, 3, 4, 5, 6, 7, 8};

static void check_file_field(const FieldCase &field, int is_folder)
{
    CAPTURE(field.bitmap);
    at_both_alignments(COUNT, [&](char *block) {
        CHECK(helper_file_field(block, is_folder, field.bitmap) == field.expected);
    });
}

TEST_CASE("the fields of a file or folder are read at any address")
{
    for (const FieldCase &field : SHARED_FIELDS)
    {
        check_file_field(field, 0);
        check_file_field(field, 1);
    }
    for (const FieldCase &field : FOLDER_FIELDS) check_file_field(field, 1);
    for (const FieldCase &field : FILE_FIELDS) check_file_field(field, 0);
}

TEST_CASE("a name is read at any address")
{
    char name[8];
    // The offset of the name, then its length and text.
    at_both_alignments({0, 2, 3, 'a', 'b', 'c'}, [&](char *block) {
        helper_file_name(block, kFPLongNameBit, name, sizeof(name));
        CHECK(std::string(name) == "abc");
    });
    // The offset and four unused bytes, then a hint, the length and the text.
    at_both_alignments({0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 'a', 'b', 'c'}, [&](char *block) {
        helper_file_name(block, kFPUTF8NameBit, name, sizeof(name));
        CHECK(std::string(name) == "abc");
    });
}

struct VolumeReply
{
    DSIHeader header;
    u16be_t bitmap;
    uint8_t field[8];
} __attribute__((packed));

static void check_volume_field(unsigned int bitmap, const ByteBuffer &value, uint64_t expected)
{
    CAPTURE(bitmap);
    VolumeReply reply = {};
    reply.bitmap = static_cast<uint16_t>(bitmap);
    std::copy(value.begin(), value.end(), reply.field);
    at_both_alignments(wire_bytes(reply), [&](char *bytes) {
        CHECK(helper_volume_field(bytes, sizeof(reply), bitmap) == expected);
    });
}

TEST_CASE("the fields of a volume are read at any address")
{
    for (const FieldCase &field : VOLUME_FIELDS)
        check_volume_field(field.bitmap, COUNT, field.expected);

    // On Windows the library keeps only 32 bits of a volume's size.
    const ByteBuffer size = {0, 0, 0, 0, 1, 2, 3, 4};
    for (unsigned int bitmap : {kFPVolExtBytesFreeBit, kFPVolExtBytesTotalBit})
        check_volume_field(bitmap, size, COUNT_32);
}

struct ServerReply
{
    DSIHeader header;
    u32be_t time;
    uint8_t volume_count;
} __attribute__((packed));

TEST_CASE("the time of a server is read at any address")
{
    ServerReply reply = {};
    reply.time = COUNT_32;
    at_both_alignments(wire_bytes(reply), [&](char *bytes) {
        CHECK(helper_server_time(bytes, sizeof(reply)) == COUNT_DATE);
    });
}

TEST_CASE("parameters are written after a name of any length")
{
    const ByteBuffer parms = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
    for (const std::string name : {"a", "ab", "abc", "abcd"})
    {
        CAPTURE(name);
        ByteBuffer sent;
        {
            AFPTestServer server([&sent](const DSIRequest &request) {
                sent = request.body;
                return DSIReply{kFPNoErr, {}};
            });
            CHECK(helper_set_parms(server.port(), name.c_str()) == kFPNoErr);
        }
        REQUIRE(sent.size() > parms.size());
        CHECK(ByteBuffer(sent.end() - static_cast<ptrdiff_t>(parms.size()), sent.end()) == parms);
    }
}
