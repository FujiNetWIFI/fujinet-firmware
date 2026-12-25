#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "ICAL.h"
#include "samlib.h"
#include "fnTcpClient.h"
#include "fnConfig.h"

FakeHttpServer fake_http;

// TCP.cpp is linked only because Protocol.cpp casts to it; its harness wants this.
FakePeer fake_peer;

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

fnConfig Config;
fnConfig::fnConfig() {}

namespace
{

std::string vevent(const std::string &lines, const std::string &uid = "club")
{
    return "BEGIN:VEVENT\nUID:" + uid + "\n" + lines + "END:VEVENT\n";
}

// Every Friday from 2026-01-02.
const std::string WEEKLY =
    vevent("DTSTART:20260102T100000Z\nDURATION:PT1H\nRRULE:FREQ=WEEKLY\n"
           "SUMMARY:Club night\nDESCRIPTION:Bring a disk\n");

// The meeting of the day `from`, held on the day `to`.
std::string moved(const std::string &from, const std::string &to)
{
    return vevent("RECURRENCE-ID:" + from + "T100000Z\n" +
                  "DTSTART:" + to + "T100000Z\nDURATION:PT1H\n" +
                  "SUMMARY:Club night (moved)\nDESCRIPTION:At the library\n");
}

std::string open_view(const std::string &feed, const std::string &view,
                      fileAccessMode_t access = ACCESS_MODE::READ)
{
    fake_http = FakeHttpServer();
    fake_http.response = "BEGIN:VCALENDAR\n" + feed + "END:VCALENDAR\n";

    std::string rx, tx, sp;
    NetworkProtocolICAL ical(&rx, &tx, &sp);
    ical.setLineEnding("\n");
    // A host of its own per open, so the window cache never answers.
    static int opened = 0;
    PeoplesUrlParser url("ICAL://host" + std::to_string(opened++) + "/club.ics/" + view);
    REQUIRE(ical.open(&url, access, NETPROTO_TRANS::NONE) == FUJI_ERROR::NONE);
    return std::string(rx); // a copy: the protocol clears rx when it goes
}

// Opening a view for READ gives the number of events in it.
std::string count(const std::string &feed, const std::string &view)
{
    return open_view(feed, view + "?tz=UTC");
}

bool has(const std::string &text, const char *part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("a weekly event is in each of its weeks")
{
    CHECK(count(WEEKLY, "DAY/2026-01-09") == "1\n");
    CHECK(count(WEEKLY, "MONTH/2026-01") == "5\n");
}

TEST_CASE("a moved occurrence is listed on its new day only")
{
    const std::string feed = WEEKLY + moved("20260109", "20260112");
    CHECK(count(feed, "DAY/2026-01-12") == "1\n");
    CHECK(count(feed, "DAY/2026-01-09") == "0\n");
    CHECK(count(feed, "WEEK/2026-01-05") == "0\n");
    CHECK(count(feed, "WEEK/2026-01-12") == "2\n");
    CHECK(count(feed, "MONTH/2026-01") == "5\n");

    const std::string agenda =
        open_view(feed, "AGENDA/2026-01-10?tz=UTC&count=2", ACCESS_MODE::DIRECTORY);
    CHECK(has(agenda, "12 Jan"));
    CHECK(has(agenda, "16 Jan"));
}

TEST_CASE("a move leaves another event at the same time alone")
{
    const std::string lesson =
        vevent("DTSTART:20260109T100000Z\nDURATION:PT1H\nSUMMARY:Lesson\n", "lesson");
    const std::string feed = lesson + WEEKLY + moved("20260109", "20260112");
    CHECK(count(feed, "DAY/2026-01-09") == "1\n");
    CHECK(has(open_view(feed, "DAY/2026-01-09/1?tz=UTC"), "Lesson"));
}

TEST_CASE("a moved occurrence keeps its description")
{
    const std::string text =
        open_view(WEEKLY + moved("20260109", "20260112"), "MONTH/2026-01/2?tz=UTC");
    CHECK(has(text, "Club night (moved)"));
    CHECK(has(text, "At the library"));
}

TEST_CASE("an occurrence can move to the day another one has left")
{
    const std::string feed =
        WEEKLY + moved("20260109", "20260116") + moved("20260116", "20260118");
    CHECK(open_view(feed, "WEEK/2026-01-12?tz=UTC&wkst=MO") == "2\n");
}

TEST_CASE("an override repeated in the feed is listed once")
{
    const std::string twice = moved("20260109", "20260109") + moved("20260109", "20260109");
    const std::string feed = WEEKLY + twice;
    CHECK(count(feed, "DAY/2026-01-09") == "1\n");
    CHECK(has(open_view(feed, "DAY/2026-01-09/1?tz=UTC"), "(moved)"));
}

TEST_CASE("an override whose id is in another zone is listed once")
{
    const std::string feed =
        vevent("DTSTART;TZID=America/New_York:20260102T100000\nRRULE:FREQ=WEEKLY\n"
               "SUMMARY:Club night\n") +
        vevent("RECURRENCE-ID:20260109T150000Z\n"
               "DTSTART;TZID=America/New_York:20260109T100000\n"
               "SUMMARY:Club night (new room)\n");
    CHECK(count(feed, "DAY/2026-01-09") == "1\n");
    CHECK(has(open_view(feed, "DAY/2026-01-09/1?tz=UTC"), "(new room)"));
}

TEST_CASE("an all-day occurrence moves too")
{
    const std::string feed =
        vevent("DTSTART;VALUE=DATE:20260102\nRRULE:FREQ=WEEKLY\nSUMMARY:Club day\n") +
        vevent("RECURRENCE-ID;VALUE=DATE:20260109\n"
               "DTSTART;VALUE=DATE:20260112\nSUMMARY:Club day\n");
    CHECK(count(feed, "DAY/2026-01-12") == "1\n");
    CHECK(count(feed, "DAY/2026-01-09") == "0\n");
}

TEST_CASE("an override without its series is listed")
{
    CHECK(count(moved("20260109", "20260112"), "DAY/2026-01-12") == "1\n");
}

TEST_CASE("a cancelled occurrence is not listed")
{
    const std::string feed =
        WEEKLY + vevent("RECURRENCE-ID:20260109T100000Z\nDTSTART:20260109T100000Z\n"
                        "STATUS:CANCELLED\nSUMMARY:Club night\n");
    CHECK(count(feed, "DAY/2026-01-09") == "0\n");
}
