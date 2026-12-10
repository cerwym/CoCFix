#pragma once
/**
 * @file frame_stats.h
 * @brief Frame-pacing statistics. A frame is split into the parts a hitch can come from.
 *
 * Pure code with no game or Direct3D dependency, so it is unit tested.
 */
#include <vector>

/** @brief Time spent in each part of one frame, all in milliseconds. */
struct FrameSample {
    double total = 0;           ///< previous Present returned to this Present returned
    double game = 0;            ///< previous Present return to entry of the Present hook (game CPU work)
    double io = 0;              ///< part of `game` spent inside ReadFile
    double overlay = 0;         ///< per-frame overlay work before the limiter (panel, gamma pass, lighting)
    double wait = 0;            ///< limiter sleeping
    double present = 0;         ///< inside the real Present (driver / GPU back-pressure)
};

/** @brief Part of the frame that dominated a hitch. */
enum class Cause { Game, Io, Overlay, Wait, Present };

/** @brief Dominant cause of a frame. Io when file reads are at least half of the game time and `game` dominates. */
Cause DominantCause(const FrameSample& s);
/** @brief Short display name of a cause. */
const char* CauseName(Cause c);

/** @brief Statistics over a window of frames. */
struct WindowSummary {
    int n = 0;                  ///< frames in the window
    double avg = 0, p50 = 0, p99 = 0, p999 = 0, max = 0;   ///< total frame time statistics, ms
    int over20 = 0, over33 = 0, over50 = 0;                ///< frames above 20 / 33 / 50 ms
    int hitches = 0;            ///< frames above the hitch threshold
    int cause[5] = {};          ///< hitches by dominant Cause
};

/** @brief Collects frame samples and summarises them. */
class FrameWindow {
public:
    /** @brief Adds one frame. */
    void Add(const FrameSample& s) { m_totals.push_back(s.total); m_all.push_back(s); }
    /** @brief Number of frames collected. */
    int Count() const { return (int)m_totals.size(); }
    /** @brief Summarises the window. @param hitchMs Frames longer than this count as hitches. */
    WindowSummary Summarize(double hitchMs) const;
    /** @brief Drops all samples. */
    void Reset() { m_totals.clear(); m_all.clear(); }
private:
    std::vector<double> m_totals;
    std::vector<FrameSample> m_all;
};

/** @brief Hitch threshold for a target frame rate: 1.5 periods, or 25 ms when there is no target. */
inline double HitchThresholdMs(double targetFps) { return targetFps > 0 ? 1500.0 / targetFps : 25.0; }
