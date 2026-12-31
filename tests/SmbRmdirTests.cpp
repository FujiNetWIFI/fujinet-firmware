#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <cstdint>
#include <ctime>

#include "SmbRmdirFake.h"
#include "smb2.h"

TEST_CASE("smb2_rmdir_async() opens a directory, deletes it and closes it")
{
    smb_rmdir_start();
    REQUIRE(smb_rmdir_command() == SMB2_CREATE);
    CHECK(smb_rmdir_create_options() == SMB2_FILE_DIRECTORY_FILE);

    smb_rmdir_answer(SMB2_STATUS_SUCCESS);
    REQUIRE(smb_rmdir_command() == SMB2_SET_INFO);
    CHECK(smb_rmdir_deletes());

    smb_rmdir_answer(SMB2_STATUS_SUCCESS);
    REQUIRE(smb_rmdir_command() == SMB2_CLOSE);
    CHECK(smb_rmdir_calls() == 0);

    smb_rmdir_answer(SMB2_STATUS_SUCCESS);
    CHECK(smb_rmdir_command() == -1);
    CHECK(smb_rmdir_calls() == 1);
    CHECK(smb_rmdir_result() == 0);
    smb_rmdir_finish();
}

TEST_CASE("a directory that is not empty is closed and gives -ENOTEMPTY")
{
    smb_rmdir_start();
    smb_rmdir_answer(SMB2_STATUS_SUCCESS);
    REQUIRE(smb_rmdir_command() == SMB2_SET_INFO);
    smb_rmdir_answer(SMB2_STATUS_DIRECTORY_NOT_EMPTY);
    REQUIRE(smb_rmdir_command() == SMB2_CLOSE);
    smb_rmdir_answer(SMB2_STATUS_SUCCESS);
    CHECK(smb_rmdir_calls() == 1);
    CHECK(smb_rmdir_result() == -ENOTEMPTY);
    smb_rmdir_finish();
}

TEST_CASE("a file gives -ENOTDIR and is not deleted")
{
    smb_rmdir_start();
    smb_rmdir_answer(SMB2_STATUS_NOT_A_DIRECTORY);
    CHECK(smb_rmdir_command() == -1);
    CHECK(smb_rmdir_calls() == 1);
    CHECK(smb_rmdir_result() == -ENOTDIR);
    smb_rmdir_finish();
}

TEST_CASE("a connection lost during the delete sends nothing more")
{
    smb_rmdir_start();
    smb_rmdir_answer(SMB2_STATUS_SUCCESS);
    REQUIRE(smb_rmdir_command() == SMB2_SET_INFO);
    smb_rmdir_answer(SMB2_STATUS_CANCELLED);
    CHECK(smb_rmdir_command() == -1);
    CHECK(smb_rmdir_calls() == 1);
    CHECK(smb_rmdir_result() < 0);
    smb_rmdir_finish();
}
