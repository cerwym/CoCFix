/**
 * @file gamma_ramp.h
 * @brief Direct3D-free helpers for the brightness pass: gamma ramp to lookup table, brightness
 *        curves and notch detection.
 */
#pragma once
#include <cstdint>

/** @brief True when the ramp changes nothing (entry i == i << 8, as the game and D3D write the identity ramp). */
bool GammaRampIsIdentity(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256]);

/** @brief Builds a 256-entry A8R8G8B8 lookup: R, G, B are the high bytes of the ramp entries, alpha 255. */
void GammaBuildLut(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256],
                   uint32_t out[256]);

/**
 * @brief Brightness curve. The PC and Xbox builds both use
 *        ramp[i] = 255 * clamp((i/255)^(1/p0) * scale + offset - 1), with p0 = base + step * n
 *        for slider notch n (0..10). Only base and step differ: PC 0.5 + 0.1n, Xbox 0.5 + 0.07n.
 */
struct BrightnessCurve {
    double base = 0.5, step = 0.1, offset = 1.0, scale = 1.0;
    /** @brief Exponent parameter p0 at notch `n`. */
    double P0(int n) const { return base + step * n; }
    bool operator==(const BrightnessCurve&) const = default;
};
/** @brief The PC build's curve. */
BrightnessCurve BrightnessPc();
/** @brief The Xbox build's curve. */
BrightnessCurve BrightnessXbox();
/** @brief Builds the 16-bit ramp the game would set for curve `c` at notch `n` (value << 8, value truncated to 0..255). */
void BuildBrightnessRamp(const BrightnessCurve& c, int n, uint16_t out[256]);
/** @brief PC notch (0..10) that produced this ramp (channels equal, within 2 levels), or -1 for anything else (fade, flash, already remapped). */
int DetectPcNotch(const uint16_t red[256], const uint16_t green[256], const uint16_t blue[256]);
/**
 * @brief Rewrites a PC-curve ramp as curve `to` at the same notch.
 * @return True if rewritten. False (ramp untouched) if the ramp is not a PC notch, or if `to` is the PC curve.
 */
bool GammaRemap(const BrightnessCurve& to, uint16_t red[256], uint16_t green[256], uint16_t blue[256]);
