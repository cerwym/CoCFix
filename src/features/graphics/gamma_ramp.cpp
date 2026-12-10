/**
 * @file gamma_ramp.cpp
 * @brief Implementation of the helpers declared in gamma_ramp.h.
 */
#include <cmath>
#include <cstdlib>
#include "features/graphics/gamma_ramp.h"

bool GammaRampIsIdentity(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256])
{
    for (int i = 0; i < 256; ++i)
        if ((red[i] >> 8) != i || (green[i] >> 8) != i || (blue[i] >> 8) != i) return false;
    return true;
}

void GammaBuildLut(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256],
                   uint32_t out[256])
{
    for (int i = 0; i < 256; ++i)
        out[i] = 0xFF000000u | uint32_t(red[i] >> 8) << 16 | uint32_t(green[i] >> 8) << 8 | uint32_t(blue[i] >> 8);
}

BrightnessCurve BrightnessPc() { return { 0.5, 0.1, 1.0, 1.0 }; }
BrightnessCurve BrightnessXbox() { return { 0.5, 0.07, 1.0, 1.0 }; }

void BuildBrightnessRamp(const BrightnessCurve& c, int n, uint16_t out[256])
{
    const double p0 = c.P0(n) > 0.05 ? c.P0(n) : 0.05;
    for (int i = 0; i < 256; ++i) {
        double v = std::pow(i / 255.0, 1.0 / p0) * c.scale + c.offset - 1.0;
        v = v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v;
        out[i] = uint16_t(int(v * 255.0) << 8);
    }
}

int DetectPcNotch(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256])
{
    int best = -1, bestSum = 1 << 30;
    uint16_t ref[256];
    for (int n = 0; n <= 10; ++n) {
        BuildBrightnessRamp(BrightnessPc(), n, ref);
        int sum = 0, worst = 0;
        for (int i = 0; i < 256; ++i) {
            if (red[i] != green[i] || green[i] != blue[i]) { sum = 1 << 30; break; }
            int d = std::abs(int(green[i] >> 8) - int(ref[i] >> 8));
            sum += d; if (d > worst) worst = d;
        }
        if (worst <= 2 && sum < bestSum) { bestSum = sum; best = n; }
    }
    return best;
}

bool GammaRemap(const BrightnessCurve& to, uint16_t red[256], uint16_t green[256], uint16_t blue[256])
{
    if (to == BrightnessPc()) return false;
    const int n = DetectPcNotch(red, green, blue);
    if (n < 0) return false;
    uint16_t out[256];
    BuildBrightnessRamp(to, n, out);
    for (int i = 0; i < 256; ++i) red[i] = green[i] = blue[i] = out[i];
    return true;
}
