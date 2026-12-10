/**
 * @file limiter.cpp
 * @brief Frame limiter and frame statistics.
 *
 * Each frame gets one period after the previous deadline. Coarse waits use Sleep(1) (1 ms timer
 * resolution is requested once) and the last ~2 ms spin with Sleep(0) and pause. If a frame
 * ends more than one period late the deadline is resynchronised instead of catching up.
 */
#include "platform/common.h"
#include "features/graphics/frame_stats.h"
#include <cstdio>
#include <mmsystem.h>
#include <algorithm>
#include <intrin.h>

FrameStats g_stats;

static LARGE_INTEGER s_freq = {};   ///< QueryPerformanceFrequency
static int64_t s_next = 0;          ///< deadline of the current frame
static int64_t s_lastPresent = 0;   ///< time the previous Present returned
static int64_t s_logTimer = 0;      ///< time of the last periodic log
static bool s_timerRes = false;     ///< timeBeginPeriod(1) called

// Per-frame timestamps for hitch attribution (see frame_stats.h).
static int64_t s_tEnter = 0, s_tWaitStart = 0, s_tWaitEnd = 0, s_ioAtLast = 0, s_ioAtEnter = 0;
static FrameWindow s_window;        ///< samples since the last periodic log
static int s_hitchLogged = 0;       ///< hitch lines logged in this window (capped)
static FILE* s_csv = nullptr;       ///< per-frame CSV when FrameTrace is on
static uint64_t s_csvFrame = 0;     ///< frame counter for the CSV

/** @brief Current QueryPerformanceCounter value. */
static int64_t Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }

/** @brief Marks the start of the Present hook. */
void Limiter_PresentEnter()
{
    s_tEnter = Now();
    s_ioAtEnter = g_ioTicks;
}

/** @brief Waits until the frame deadline. */
void Limiter_Wait()
{
    s_tWaitStart = Now();
    struct Done { ~Done() { s_tWaitEnd = Now(); } } done;
    if (!s_freq.QuadPart) QueryPerformanceFrequency(&s_freq);
    if (!s_timerRes) {
        timeBeginPeriod(1); s_timerRes = true;
    }
    if (!g_cfg.limiterOn || g_cfg.targetFps <= 0) { s_next = 0; return; }

    const int64_t period = (int64_t)(s_freq.QuadPart / (double)g_cfg.targetFps);
    int64_t now = Now();
    if (s_next == 0) s_next = now;
    s_next += period;
    if (now > s_next + period) {        // badly late (loading, alt-tab): resync
        s_next = now;
        return;
    }
    const int64_t twoMs = s_freq.QuadPart / 500;
    for (;;) {
        now = Now();
        int64_t left = s_next - now;
        if (left <= 0) break;
        if (left > twoMs) Sleep(1);
        else if (left > twoMs / 4) Sleep(0);
        else _mm_pause();
    }
}

/** @brief Records the frame after the real Present returned: rolling averages, hitch attribution, periodic log. */
void Limiter_FramePresented()
{
    if (!s_freq.QuadPart) QueryPerformanceFrequency(&s_freq);
    int64_t now = Now();
    if (s_lastPresent) {
        float ms = (float)((now - s_lastPresent) * 1000.0 / s_freq.QuadPart);
        g_stats.ms[g_stats.head] = ms;
        g_stats.head = (g_stats.head + 1) % FrameStats::N;
        if (g_stats.filled < FrameStats::N) g_stats.filled++;

        // Rolling averages over the ring buffer (about 4 s at 60 fps).
        int n = g_stats.filled;
        float sum = 0, sorted[FrameStats::N];
        for (int i = 0; i < n; i++) { sum += g_stats.ms[i]; sorted[i] = g_stats.ms[i]; }
        if ((g_stats.head & 15) == 0 || n < 16) {
            g_stats.avgMs = sum / n;
            g_stats.avgFps = g_stats.avgMs > 0 ? 1000.0f / g_stats.avgMs : 0;
            int k = std::max(1, n / 100);                // worst 1 %
            std::partial_sort(sorted, sorted + k, sorted + n, std::greater<float>());
            float worst = 0;
            for (int i = 0; i < k; i++) worst += sorted[i];
            worst /= k;
            g_stats.low1Fps = worst > 0 ? 1000.0f / worst : 0;
        }
    }
    if (s_lastPresent && s_tEnter > s_lastPresent && s_tWaitEnd >= s_tEnter) {
        const double ms = 1000.0 / s_freq.QuadPart;
        FrameSample f;
        f.total = (now - s_lastPresent) * ms;
        f.game = (s_tEnter - s_lastPresent) * ms;
        f.io = (s_ioAtEnter - s_ioAtLast) * ms;
        if (f.io > f.game) f.io = f.game;
        f.overlay = (s_tWaitStart - s_tEnter) * ms;
        f.wait = (s_tWaitEnd - s_tWaitStart) * ms;
        f.present = (now - s_tWaitEnd) * ms;
        s_window.Add(f);
        const double hitch = HitchThresholdMs(g_cfg.limiterOn ? g_cfg.targetFps : 0);
        if (f.total > hitch && s_hitchLogged < 20) {
            s_hitchLogged++;
            Log("pace: hitch %.1f ms: game %.1f (file-io %.1f) overlay %.1f limiter %.1f present %.1f -> %s",
                f.total, f.game, f.io, f.overlay, f.wait, f.present, CauseName(DominantCause(f)));
        }
        if (g_cfg.frameTrace) {
            if (!s_csv) {
                s_csv = _wfopen((g_dir + L"cocfix_frames.csv").c_str(), L"w");
                if (s_csv) fprintf(s_csv, "frame,total_ms,game_ms,file_io_ms,overlay_ms,limiter_ms,present_ms\n");
            }
            if (s_csv) fprintf(s_csv, "%llu,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n", (unsigned long long)s_csvFrame++, f.total, f.game, f.io, f.overlay, f.wait, f.present);
        }
    }
    s_ioAtLast = g_ioTicks;
    s_lastPresent = now;

    if (!s_logTimer) s_logTimer = now;
    if (now - s_logTimer > s_freq.QuadPart * 10) {      // every 10 s, for offline checking
        s_logTimer = now;
        const WindowSummary w = s_window.Summarize(HitchThresholdMs(g_cfg.limiterOn ? g_cfg.targetFps : 0));
        if (w.n)
            Log("pace: %d frames in 10 s: avg %.2f p50 %.2f p99 %.2f p99.9 %.2f max %.1f ms; over 20/33/50 ms: %d/%d/%d; "
                "%d hitches (game %d, file-io %d, overlay %d, limiter %d, present %d)",
                w.n, w.avg, w.p50, w.p99, w.p999, w.max, w.over20, w.over33, w.over50, w.hitches,
                w.cause[(int)Cause::Game], w.cause[(int)Cause::Io], w.cause[(int)Cause::Overlay],
                w.cause[(int)Cause::Wait], w.cause[(int)Cause::Present]);
        s_window.Reset();
        s_hitchLogged = 0;
        if (s_csv) fflush(s_csv);
        Log("fps: avg %.1f (%.2f ms), 1%% low %.1f, limiter %s %.0f",
            g_stats.avgFps, g_stats.avgMs, g_stats.low1Fps,
            g_cfg.limiterOn ? "on" : "off", g_cfg.targetFps);
    }
}
