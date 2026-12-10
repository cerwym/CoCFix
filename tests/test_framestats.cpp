#include "features/graphics/frame_stats.h"
#include "test.h"
#include <cmath>

static FrameSample S(double total, double game, double io, double overlay, double wait, double present)
{ FrameSample s; s.total = total; s.game = game; s.io = io; s.overlay = overlay; s.wait = wait; s.present = present; return s; }

TEST(FrameStats_CauseIsTheLargestPart)
{
    CHECK(DominantCause(S(40, 38, 0, 1, 0, 1)) == Cause::Game);
    CHECK(DominantCause(S(40, 5, 0, 30, 0, 5)) == Cause::Overlay);
    CHECK(DominantCause(S(40, 5, 0, 1, 0, 34)) == Cause::Present);
    CHECK(DominantCause(S(17, 2, 0, 1, 14, 0)) == Cause::Wait);
}

TEST(FrameStats_FileReadsDominatingGameTimeAreBlamedOnIo)
{
    CHECK(DominantCause(S(60, 58, 40, 1, 0, 1)) == Cause::Io);
    CHECK(DominantCause(S(60, 58, 10, 1, 0, 1)) == Cause::Game);
}

TEST(FrameStats_WindowPercentilesAndCounts)
{
    FrameWindow w;
    for (int i = 0; i < 97; i++) w.Add(S(16.7, 15, 0, 1, 0, 0.7));
    w.Add(S(25, 24, 0, 0, 0, 1));
    w.Add(S(60, 58, 50, 1, 0, 1));
    w.Add(S(120, 20, 0, 1, 0, 99));
    WindowSummary s = w.Summarize(HitchThresholdMs(60));
    CHECK(s.n == 100);
    CHECK(std::fabs(s.p50 - 16.7) < 1e-9);
    CHECK(std::fabs(s.max - 120) < 1e-9);
    CHECK(s.over20 == 3 && s.over33 == 2 && s.over50 == 2);
    CHECK(s.hitches == 2);                     // 25 ms is under the 25 ms threshold only at exactly 1.5 periods
    CHECK(s.cause[(int)Cause::Io] == 1 && s.cause[(int)Cause::Present] == 1);
}

TEST(FrameStats_EmptyWindowIsZeroAndResetClears)
{
    FrameWindow w;
    CHECK(w.Summarize(25).n == 0);
    w.Add(S(10, 9, 0, 0, 0, 1)); w.Reset();
    CHECK(w.Count() == 0);
}

TEST(FrameStats_HitchThresholdIsOnePointFivePeriods)
{
    CHECK(std::fabs(HitchThresholdMs(60) - 25.0) < 1e-9);
    CHECK(std::fabs(HitchThresholdMs(0) - 25.0) < 1e-9);
}
