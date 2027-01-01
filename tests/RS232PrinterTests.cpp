#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>

#include "fnConfig.h"
#include "fnFsSD.h"
#include "fnSystem.h"
#include "printer.h"
#include "romMountStubs.h"

// Link-time stand-ins for what rs232Printer and the printer emulators reach for.
fnConfig Config;
fnConfig::fnConfig() {}
SystemManager fnSystem;
SystemManager::SystemManager() {}
uint64_t SystemManager::millis() { return 0; }
bool util_wildcard_match(const char *, const char *) { return true; }
long util_parseInt(FILE *) { return 0; }
long util_parseInt(FILE *, char) { return 0; }

// systemBus's first virtual, so its vtable is emitted here.
void systemBus::addDevice(virtualDevice *, fujiDeviceID_t) {}

namespace
{

// Relative to the ctest working directory, as in FsSDListingTests.cpp.
#define SD_ROOT "rs232_printer_test.tmp"

// Reaches the command handler the bus calls. RAW prints every byte as it came.
class TestPrinter : public rs232Printer
{
public:
    TestPrinter() : rs232Printer(&fnSDFAT, PRINTER_FILE_RAW)
    {
        std::filesystem::remove_all(SD_ROOT);
        std::filesystem::create_directories(SD_ROOT);
        REQUIRE(fnSDFAT.start(SD_ROOT).is_success());
    }

    using rs232Printer::rs232_process;
};

Outcome write_packet(TestPrinter &printer, const ByteBuffer &text)
{
    bus.reset();
    printer.rs232_process(FujiBusPacket(FUJI_DEVICEID::PRINTER, CMD::PRINTER_WRITE, text));
    return bus.outcome;
}

ByteBuffer printed()
{
    std::ifstream paper(SD_ROOT "/paper", std::ios::binary);
    return ByteBuffer(std::istreambuf_iterator<char>(paper), {});
}

} // namespace

TEST_CASE("a packet of 256 bytes, or as long as the printer's buffer, prints whole")
{
    for (size_t length : {256, 320})
    {
        CAPTURE(length);
        TestPrinter printer;
        ByteBuffer text = make_image(length);
        CHECK(write_packet(printer, text) == Outcome::Success);
        CHECK(printed() == text);
    }
}

TEST_CASE("a packet longer than the printer's buffer gets a NAK and prints nothing")
{
    TestPrinter printer;
    ByteBuffer text = make_image(80);
    REQUIRE(write_packet(printer, text) == Outcome::Success);
    CHECK(write_packet(printer, make_image(321)) == Outcome::Error);
    CHECK(printed() == text);
}
