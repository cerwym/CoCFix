#include "features/graphics/gamma_ramp.h"
#include "test.h"

namespace {
void Identity(uint16_t r[256], uint16_t g[256], uint16_t b[256])
{
    for (int i = 0; i < 256; ++i) r[i] = g[i] = b[i] = uint16_t(i << 8);
}
}

TEST(Gamma_IdentityRampIsDetected)
{
    uint16_t r[256], g[256], b[256];
    Identity(r, g, b);
    CHECK(GammaRampIsIdentity(r, g, b));
    r[64] = 15872;                      // the game's default brightness, slightly darker
    CHECK(!GammaRampIsIdentity(r, g, b));
}

TEST(Gamma_LutTakesHighByteOfEachChannel)
{
    uint16_t r[256], g[256], b[256];
    Identity(r, g, b);
    r[64] = 15872; g[64] = 0x1234; b[64] = 0xFFFF;   // 62, 0x12, 255
    uint32_t lut[256];
    GammaBuildLut(r, g, b, lut);
    CHECK_EQ(lut[64], 0xFF3E12FFu);
    CHECK_EQ(lut[0], 0xFF000000u);
    CHECK_EQ(lut[255], 0xFFFFFFFFu);
}

TEST(Gamma_PcCurveIsRemappedToXboxCurve)
{
    // PC slider 5: p0 = 1.0, an identity ramp. Xbox slider 5: p0 = 0.85, darker.
    uint16_t r[256], g[256], b[256];
    Identity(r, g, b);
    CHECK(DetectPcNotch(r, g, b) == 5);
    CHECK(GammaRemap(BrightnessXbox(), r, g, b));
    CHECK(r[0] == 0 && r[255] == 255 << 8);
    CHECK((r[128] >> 8) > 100 && (r[128] >> 8) < 118);   // 128 -> ~112 (0.5^1.176 * 255)
    CHECK(r[64] == g[64] && g[64] == b[64]);
}

TEST(Gamma_EveryPcNotchIsDetectedAndKeepsItsNotch)
{
    for (int n = 0; n <= 10; ++n) {
        uint16_t r[256], g[256], b[256], x[256];
        BuildBrightnessRamp(BrightnessPc(), n, r);
        for (int i = 0; i < 256; ++i) g[i] = b[i] = r[i];
        CHECK(DetectPcNotch(r, g, b) == n);
        BuildBrightnessRamp(BrightnessXbox(), n, x);
        CHECK(GammaRemap(BrightnessXbox(), r, g, b));
        for (int i = 0; i < 256; ++i) CHECK(r[i] == x[i] && g[i] == x[i] && b[i] == x[i]);
    }
}

TEST(Gamma_PcCurveTargetLeavesRampAlone)
{
    uint16_t r[256], g[256], b[256];
    BuildBrightnessRamp(BrightnessPc(), 3, r);
    for (int i = 0; i < 256; ++i) g[i] = b[i] = r[i];
    CHECK(!GammaRemap(BrightnessPc(), r, g, b));
}

TEST(Gamma_NonPcRampIsLeftAlone)
{
    uint16_t r[256], g[256], b[256];
    Identity(r, g, b);
    g[100] += 2048;                                   // not a pure PC curve (e.g. a fade or flash)
    uint16_t before = r[128];
    CHECK(DetectPcNotch(r, g, b) == -1);
    CHECK(!GammaRemap(BrightnessXbox(), r, g, b));
    CHECK(r[128] == before);
}
