#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "SmbCloseFake.h"

TEST_CASE("a failed close keeps its data for the request that is still queued")
{
    CHECK(smb_close_run(0, 1) < 0);
    REQUIRE(smb_close_is_queued());
    CHECK(smb_close_data_is_live());

    smb_close_cancel_queued();
    CHECK_FALSE(smb_close_data_is_live());
    CHECK(smb_close_frees() == 1);
    smb_close_release();
}

TEST_CASE("a connection lost after the reply frees the data once")
{
    CHECK(smb_close_run(1, 1) < 0);
    CHECK_FALSE(smb_close_is_queued());
    CHECK_FALSE(smb_close_data_is_live());
    CHECK(smb_close_frees() == 1);
    smb_close_release();
}

TEST_CASE("a successful close frees the data once")
{
    CHECK(smb_close_run(1, 0) == 0);
    CHECK_FALSE(smb_close_data_is_live());
    CHECK(smb_close_frees() == 1);
    smb_close_release();
}
