#include <doctest/doctest.h>

#include <stdio.h>

#include "NResponseBuffer.h"

// Built into ndevice_tests, which provides main().

TEST_CASE("a new response buffer holds nothing")
{
    NResponseBuffer response;

    CHECK_FALSE(response.holdsResponse());
    CHECK(response.available() == 0);
    CHECK(response.tell() == 0);
}

TEST_CASE("set holds a response, even an empty one, until clear")
{
    NResponseBuffer response;

    response.set("");
    CHECK(response.holdsResponse());
    CHECK(response.available() == 0);

    response.set("abc");
    CHECK(response.holdsResponse());
    CHECK(response.available() == 3);
    CHECK(response.data() == "abc");

    response.clear();
    CHECK_FALSE(response.holdsResponse());
    CHECK(response.available() == 0);
}

TEST_CASE("read advances the cursor and stops at the end")
{
    NResponseBuffer response;
    response.set("abcdef");

    CHECK(response.read(4) == "abcd");
    CHECK(response.tell() == 4);
    CHECK(response.available() == 2);

    CHECK(response.read(10) == "ef");
    CHECK(response.available() == 0);
    CHECK(response.read(1) == "");
    CHECK(response.holdsResponse()); // drained is not cleared
}

TEST_CASE("set starts a new response at the beginning")
{
    NResponseBuffer response;
    response.set("abcdef");
    response.read(3);

    response.set("xyz");
    CHECK(response.tell() == 0);
    CHECK(response.read(10) == "xyz");
}

TEST_CASE("seek moves the cursor within the response and returns the new position")
{
    NResponseBuffer response;
    response.set("abcdef");

    CHECK(response.seek(2, SEEK_SET) == 2);
    CHECK(response.read(2) == "cd");
    CHECK(response.seek(-3, SEEK_CUR) == 1);
    CHECK(response.read(1) == "b");
    CHECK(response.seek(-1, SEEK_END) == 5);
    CHECK(response.read(5) == "f");
    CHECK(response.seek(0, SEEK_END) == 6);
    CHECK(response.seek(0, SEEK_SET) == 0);
    CHECK(response.tell() == 0);
}

TEST_CASE("a seek outside the response fails and leaves the cursor alone")
{
    NResponseBuffer response;
    response.set("abcdef");
    response.seek(3, SEEK_SET);

    CHECK(response.seek(7, SEEK_SET) == -1);
    CHECK(response.seek(-1, SEEK_SET) == -1);
    CHECK(response.seek(-4, SEEK_CUR) == -1);
    CHECK(response.seek(4, SEEK_CUR) == -1);
    CHECK(response.seek(1, SEEK_END) == -1);
    CHECK(response.seek(0, 99) == -1);
    CHECK(response.tell() == 3);
}
