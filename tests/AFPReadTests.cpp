#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

int helper_mount(int port, unsigned int quantum);
void helper_unmount(void);
int helper_read(char *data, unsigned int size, int *eof);
}

struct Answers
{
    int32_t read = kFPNoErr;
    int32_t lock = kFPNoErr;
    int32_t unlock = kFPNoErr;
    std::string data = "0123456789";
};

struct ReadRequest
{
    uint8_t command;
    uint8_t pad;
    u16be_t fork_id;
    u32be_t offset_high;
    u32be_t offset_low;
    u32be_t count_high;
    u32be_t count_low;
} __attribute__((packed));

// A server with a volume of it mounted while this lives.
class ReadServer
{
public:
    explicit ReadServer(const Answers &answers, unsigned int quantum = 1024) : _answers(answers)
    {
        REQUIRE(helper_mount(_server.port(), quantum) == 0);
    }

    ~ReadServer() { helper_unmount(); }

    int reads() const { return _reads; }
    int unlocks() const { return _unlocks; }

    // How many bytes the last read asked for.
    uint64_t bytes_asked() const { return _bytes_asked; }

private:
    DSIReply answer(const DSIRequest &request)
    {
        // An accepted lock returns a 64-bit offset.
        static const ByteBuffer offset(8);

        if (request.body.at(0) == afpReadExt)
        {
            ReadRequest asked = {};
            REQUIRE(request.body.size() >= sizeof(asked));
            memcpy(&asked, request.body.data(), sizeof(asked));
            _bytes_asked = static_cast<uint64_t>(asked.count_high) << 32 | asked.count_low;
            _reads++;
            return {_answers.read, ByteBuffer(_answers.data.begin(), _answers.data.end())};
        }
        if (request.body.at(0) != afpByteRangeLockExt) return {};
        if ((request.body.at(1) & ByteRangeLock_Unlock) == 0) return {_answers.lock, offset};
        _unlocks++;
        return {_answers.unlock, offset};
    }

    const Answers _answers;
    std::atomic<int> _reads{0};
    std::atomic<int> _unlocks{0};
    std::atomic<uint64_t> _bytes_asked{0};
    AFPTestServer _server{[this](const DSIRequest &request) { return answer(request); }};
};

struct ReadResult
{
    int count;
    int eof = 0;
    std::string data;
};

static ReadResult read_file(unsigned int size)
{
    ReadResult result;
    std::string buffer(size, '\0');
    result.count = helper_read(buffer.data(), size, &result.eof);
    if (result.count > 0) result.data = buffer.substr(0, static_cast<size_t>(result.count));
    return result;
}

TEST_CASE("an accepted read returns the data")
{
    ReadServer server({});
    const ReadResult result = read_file(10);
    CHECK(result.data == "0123456789");
    CHECK(result.eof == 0);
    CHECK(server.unlocks() == 1);
}

TEST_CASE("a read asks for the bytes it has room for")
{
    ReadServer server({});
    read_file(10);
    CHECK(server.bytes_asked() == 10);
}

TEST_CASE("the end of the file comes with the data before it")
{
    Answers answers;
    answers.read = kFPEOFErr;
    ReadServer server(answers);
    const ReadResult result = read_file(100);
    CHECK(result.data == "0123456789");
    CHECK(result.eof == 1);
}

TEST_CASE("read data counts when the range does not unlock")
{
    Answers answers;
    answers.unlock = kFPRangeNotLocked;
    ReadServer server(answers);
    CHECK(read_file(10).data == "0123456789");
}

TEST_CASE("a refused read is reported and its range unlocked")
{
    const struct
    {
        int32_t answer;
        int expected;
    } cases[] = {
        {kFPAccessDenied, -EACCES}, {kFPLockErr, -EBUSY},     {kFPMiscErr, -EIO},
        {kFPParamErr, -EIO},        {kFPSessClosed, -EIO}, // Has no errno of its own.
    };
    for (const auto &refusal : cases)
    {
        Answers answers;
        answers.read = refusal.answer;
        answers.data.clear();
        ReadServer server(answers);
        CAPTURE(refusal.answer);
        CHECK(read_file(10).count == refusal.expected);
        CHECK(server.unlocks() == 1);
    }
}

TEST_CASE("a refused read is reported when the range does not unlock either")
{
    Answers answers;
    answers.read = kFPAccessDenied;
    answers.unlock = kFPRangeNotLocked;
    answers.data.clear();
    ReadServer server(answers);
    CHECK(read_file(10).count == -EACCES);
}

TEST_CASE("nothing is read when the range cannot be locked")
{
    Answers answers;
    answers.lock = kFPAccessDenied;
    ReadServer server(answers);
    CHECK(read_file(10).count == -EBUSY);
    CHECK(server.reads() == 0);
}
