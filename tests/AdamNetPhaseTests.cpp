#include "AdamNetPhase.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest/doctest.h"

TEST_CASE("ADAMnet completes a CLR after replying")
{
    const FujiAdamPacket request(FUJI_DEVICEID::DISK, APT::MN_CLR);
    AdamNetPhase phase;

    phase.begin(request);
    phase.sentData();
    phase.finish();
    CHECK(phase.phase() == AdamNetPhase::PHASE::IDLE);
}

TEST_CASE("ADAMnet completes an ignored CLR and accepts a retry")
{
    const FujiAdamPacket request(FUJI_DEVICEID::DISK, APT::MN_CLR);
    AdamNetPhase phase;

    phase.begin(request);
    phase.didIgnore();
    CHECK(phase.phase() == AdamNetPhase::PHASE::DID_IGNORE);
    phase.finish();
    CHECK(phase.phase() == AdamNetPhase::PHASE::IDLE);

    phase.begin(request);
    phase.sentData();
    phase.finish();
    CHECK(phase.phase() == AdamNetPhase::PHASE::IDLE);
}
