#include "features/input/padscan.h"
#include "test.h"

TEST(PadScan_FirstScanRunsAtAnyUptime)
{
    for (DWORD now : { 1000u, 0x7FFFFFFFu, 0x80000000u, 0xC0000000u, 0xFFFFFFF0u }) {
        PadScan s;
        CHECK(s.Due(now));
    }
}

TEST(PadScan_RepeatsAtMostTwiceASecondAcrossWrap)
{
    PadScan s;
    CHECK(s.Due(0xFFFFFF00u));
    CHECK(!s.Due(0xFFFFFF00u + 499));
    CHECK(s.Due(0xFFFFFF00u + 500));     // the tick counter has wrapped here
}
