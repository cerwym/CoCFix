/** @file frame_stats.cpp
 * @brief Implementation of the frame-pacing statistics in frame_stats.h.
 */
#include "features/graphics/frame_stats.h"
#include <algorithm>

Cause DominantCause(const FrameSample& s)
{
    Cause best = Cause::Game; double v = s.game;
    if (s.overlay > v) { best = Cause::Overlay; v = s.overlay; }
    if (s.present > v) { best = Cause::Present; v = s.present; }
    if (s.wait > v)    { best = Cause::Wait; v = s.wait; }
    if (best == Cause::Game && s.io * 2 >= s.game && s.io > 0) best = Cause::Io;
    return best;
}

const char* CauseName(Cause c)
{
    switch (c) {
    case Cause::Game: return "game";
    case Cause::Io: return "file-io";
    case Cause::Overlay: return "overlay";
    case Cause::Wait: return "limiter";
    case Cause::Present: return "present";
    }
    return "?";
}

/** @brief Value at quantile `q` of a sorted vector. */
static double Pct(const std::vector<double>& sorted, double q)
{
    if (sorted.empty()) return 0;
    size_t i = (size_t)(q * (sorted.size() - 1) + 0.5);
    return sorted[std::min(i, sorted.size() - 1)];
}

WindowSummary FrameWindow::Summarize(double hitchMs) const
{
    WindowSummary w;
    w.n = (int)m_totals.size();
    if (!w.n) return w;
    std::vector<double> t = m_totals;
    std::sort(t.begin(), t.end());
    double sum = 0;
    for (double v : t) { sum += v; if (v > 20) w.over20++; if (v > 33) w.over33++; if (v > 50) w.over50++; }
    w.avg = sum / w.n; w.p50 = Pct(t, 0.5); w.p99 = Pct(t, 0.99); w.p999 = Pct(t, 0.999); w.max = t.back();
    for (const FrameSample& s : m_all)
        if (s.total > hitchMs) { w.hitches++; w.cause[(int)DominantCause(s)]++; }
    return w;
}
