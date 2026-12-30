#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cerrno>
#include <cstdint>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

int helper_mount(int port, unsigned int quantum, int locking);
void helper_unmount(void);
int helper_write(const char *data, unsigned int size);
}

struct Answers
{
    int32_t write = kFPNoErr;
    int first_refused_write = 1;
    int32_t lock = kFPNoErr;
    int32_t unlock = kFPNoErr;
};

enum class Locking
{
    OFF,
    ON
};

// A server with a volume of it mounted while this lives.
class WriteServer
{
public:
    WriteServer(const Answers &answers, unsigned int quantum, Locking locking) : _answers(answers)
    {
        REQUIRE(helper_mount(_server.port(), quantum, locking == Locking::ON) == 0);
    }

    ~WriteServer() { helper_unmount(); }

    int writes() const { return _writes; }
    int unlocks() const { return _unlocks; }

private:
    int32_t result_for(const ByteBuffer &body)
    {
        if (body.at(0) == afpWriteExt)
            return ++_writes >= _answers.first_refused_write ? _answers.write : kFPNoErr;
        if (body.at(0) != afpByteRangeLockExt) return kFPNoErr;
        if ((body.at(1) & ByteRangeLock_Unlock) == 0) return _answers.lock;
        _unlocks++;
        return _answers.unlock;
    }

    DSIReply answer(const DSIRequest &request)
    {
        const int32_t result = result_for(request.body);
        if (result != kFPNoErr) return {result, {}};
        // An accepted lock or write returns a 64-bit offset.
        return {result, ByteBuffer(8)};
    }

    const Answers _answers;
    std::atomic<int> _writes{0};
    std::atomic<int> _unlocks{0};
    AFPTestServer _server{[this](const DSIRequest &request) { return answer(request); }};
};

static constexpr char DATA[] = "0123456789";
static constexpr unsigned int DATA_SIZE = sizeof(DATA) - 1;
static constexpr unsigned int LARGE_QUANTUM = 1024;

TEST_CASE("an accepted write returns its length")
{
    for (Locking locking : {Locking::OFF, Locking::ON})
    {
        WriteServer server({}, LARGE_QUANTUM, locking);
        CHECK(helper_write(DATA, DATA_SIZE) == DATA_SIZE);
        CHECK(server.writes() == 1);
        CHECK(server.unlocks() == (locking == Locking::ON ? 1 : 0));
    }
}

TEST_CASE("a refused write is reported and its range unlocked")
{
    const struct
    {
        int32_t answer;
        int expected;
    } cases[] = {
        {kFPAccessDenied, -EACCES},
        {kFPDiskFull, -ENOSPC},
        {kFPFileBusy, -EIO}, // Has no errno of its own in the library.
    };
    for (const auto &refusal : cases)
    {
        Answers answers;
        answers.write = refusal.answer;
        WriteServer server(answers, LARGE_QUANTUM, Locking::ON);
        CHECK(helper_write(DATA, DATA_SIZE) == refusal.expected);
        CHECK(server.unlocks() == 1);
    }
}

TEST_CASE("a write refused part way returns what was written")
{
    Answers answers;
    answers.write = kFPDiskFull;
    answers.first_refused_write = 2;
    WriteServer server(answers, 4, Locking::OFF);
    CHECK(helper_write(DATA, DATA_SIZE) == 4);
    CHECK(server.writes() == 2);
}

TEST_CASE("nothing is written when the range cannot be locked")
{
    Answers answers;
    answers.lock = kFPAccessDenied;
    WriteServer server(answers, LARGE_QUANTUM, Locking::ON);
    CHECK(helper_write(DATA, DATA_SIZE) == -EBUSY);
    CHECK(server.writes() == 0);
}

TEST_CASE("written data counts when the range does not unlock")
{
    Answers answers;
    answers.unlock = kFPRangeNotLocked;
    WriteServer server(answers, LARGE_QUANTUM, Locking::ON);
    CHECK(helper_write(DATA, DATA_SIZE) == DATA_SIZE);
}
