#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "MediaType2MGTestSupport.h"

// Only the high-score write path opens through the host; these tests never reach it.
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }

TEST_CASE("an image starting with a 2MG header is 2MG by any name and mounts with its data after it")
{
    fnFile *fp = fopen(TWOMG_TEST_FILE, "w+b");
    REQUIRE(fp != nullptr);
    uint32_t size = make_image(fp, true);

    CHECK(MediaType::discover_mediatype(fp, "GAME.2MG", size, MEDIATYPE_UNKNOWN) == MEDIATYPE_2MG);
    CHECK(MediaType::discover_mediatype(fp, "game.po", size, MEDIATYPE_UNKNOWN) == MEDIATYPE_2MG);
    CHECK(MediaType::discover_mediatype(fp, "config", size, MEDIATYPE_PO) == MEDIATYPE_2MG);
    MediaType2MG media;
    CHECK(media.mount(fp, size) == MEDIATYPE_2MG);
    CHECK(media.num_blocks == BLOCKS);
    CHECK(block_is(media, 0));
    CHECK(block_is(media, BLOCKS - 1));
    CHECK_FALSE(media.high_score_enabled);
    media.unmount();
    remove(TWOMG_TEST_FILE);
}

TEST_CASE("a plain ProDOS-order image stays PO and mounts from offset 0")
{
    fnFile *fp = fopen(TWOMG_TEST_FILE, "w+b");
    REQUIRE(fp != nullptr);
    uint32_t size = make_image(fp, false);

    CHECK(MediaType::discover_mediatype(fp, "game.po", size, MEDIATYPE_UNKNOWN) == MEDIATYPE_PO);
    CHECK(MediaType::discover_mediatype(fp, "config", size, MEDIATYPE_PO) == MEDIATYPE_PO);
    MediaTypePO media;
    CHECK(media.mount(fp, size) == MEDIATYPE_PO);
    CHECK(media.num_blocks == BLOCKS);
    CHECK(block_is(media, 0));
    CHECK(block_is(media, BLOCKS - 1));
    media.unmount();
    remove(TWOMG_TEST_FILE);
}

TEST_CASE("directory entries call a .2mg name 2MG")
{
    CHECK(MediaType::discover_mediatype("GAME.2MG") == MEDIATYPE_2MG);
    CHECK(MediaType::discover_mediatype("game.po") == MEDIATYPE_PO);
}

TEST_CASE("write_2mg_header lays out the 64-byte 2MG header")
{
    fnFile *fp = fopen(TWOMG_TEST_FILE, "w+b");
    REQUIRE(fp != nullptr);
    REQUIRE(MediaType2MG::write_2mg_header(fp, 280).is_success());
    fseek(fp, 0, SEEK_END);
    std::vector<uint8_t> h(ftell(fp));
    rewind(fp);
    REQUIRE(fread(h.data(), 1, h.size(), fp) == h.size());
    fclose(fp);
    remove(TWOMG_TEST_FILE);

    REQUIRE(h.size() == 64);
    CHECK(memcmp(&h[0x00], "2IMG", 4) == 0);
    CHECK(memcmp(&h[0x04], "FUJI", 4) == 0);
    CHECK(le(h, 0x08, 2) == 64);        // header size
    CHECK(le(h, 0x0A, 2) == 1);         // version
    CHECK(le(h, 0x0C, 4) == 1);         // ProDOS order
    CHECK(le(h, 0x10, 4) == 0);         // flags
    CHECK(le(h, 0x14, 4) == 280);       // blocks
    CHECK(le(h, 0x18, 4) == 64);        // data offset
    CHECK(le(h, 0x1C, 4) == 280 * 512); // data length
    for (size_t i = 0x20; i < 0x40; i++)
        CHECK(h[i] == 0);               // no comment or creator data, reserved
}

TEST_CASE("an image behind write_2mg_header's header mounts as 2MG")
{
    fnFile *fp = fopen(TWOMG_TEST_FILE, "w+b");
    REQUIRE(fp != nullptr);
    REQUIRE(MediaType2MG::write_2mg_header(fp, BLOCKS).is_success());
    uint32_t size = make_image(fp, false);

    CHECK(MediaType::discover_mediatype(fp, "NEW.2MG", size, MEDIATYPE_UNKNOWN) == MEDIATYPE_2MG);
    MediaType2MG media;
    CHECK(media.mount(fp, size) == MEDIATYPE_2MG);
    CHECK(media.num_blocks == BLOCKS);
    CHECK(block_is(media, 0));
    CHECK(block_is(media, BLOCKS - 1));
    media.unmount();
    remove(TWOMG_TEST_FILE);
}
