#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../MediaType2MGTestSupport.h"

// Only the high-score write path opens through the host; these tests never reach it.
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }

namespace
{

struct HighScore : MediaType2MG
{
    uint16_t lb() const { return _high_score_block_lb; }
    uint16_t ub() const { return _high_score_block_ub; }
};

} // namespace

TEST_CASE("a 2MG high-score marker gives the writable block range")
{
    const uint8_t range[6] = {'H', 'I', 3, 0, 5, 0};
    const uint8_t single[6] = {'H', 'I', 7, 0, 0, 0};

    for (auto marker : {range, single})
    {
        fnFile *fp = fopen(TWOMG_TEST_FILE, "w+b");
        REQUIRE(fp != nullptr);
        uint32_t size = make_image(fp, true, marker);
        HighScore media;
        CHECK(media.mount(fp, size) == MEDIATYPE_2MG);
        CHECK(media.high_score_enabled);
        CHECK(media.lb() == marker[2]);
        CHECK(media.ub() == (marker[4] ? marker[4] : marker[2]));
        media.unmount();
        remove(TWOMG_TEST_FILE);
    }
}
