/**
 * @file bytecode_transforms.cpp
 * @brief Bytecode transforms, see bytecode_transforms.h.
 *
 * vlight_normalize: the PC Movable_VertexLight_* vertex shaders compute
 * `ilen = rsq(dot(N,N) + dot(c11,c11))` instead of `rsq(dot(N,N))`, which scales N.L by about
 * 0.707. Pointing both sources of `dp3 rX.x, c11, c11` at a zero component of a def constant
 * removes that term. The token count is unchanged.
 */
#include "features/lighting/bytecode_transforms.h"
#include <cstring>

namespace lighting {
namespace {
constexpr DWORD kOpDp3 = 0x08, kOpDef = 0x51;   ///< SM1-3 opcodes
constexpr DWORD kSrcC11 = 0xA0E4000B;          ///< source token for c11 with identity swizzle

/** @brief True if the token is a destination token addressing a constant register. */
bool IsConstDst(DWORD t) { return (t & 0x80000000) && ((t >> 28) & 7) == 2 && ((t >> 11) & 3) == 0; }

/** @brief Targets the Movable_VertexLight_* vertex shaders. */
bool VLightApplies(Stage s, const std::string& n)
{
    return s == Stage::Vertex && n.rfind("Movable_VertexLight_", 0) == 0;
}

/** @brief Rewrites the single `dp3 r, c11, c11`; fails if there is not exactly one or no zero constant exists. */
bool VLightApply(std::vector<DWORD>& t, std::string& log)
{
    size_t at = 0;
    int hits = 0;
    for (size_t i = 1; i + 3 < t.size(); i++)
        if ((t[i] & 0xFFFF) == kOpDp3 && t[i + 2] == kSrcC11 && t[i + 3] == kSrcC11) { at = i; hits++; }
    if (hits != 1) {
        log = "vlight_normalize: expected one 'dp3 r, c11, c11', found " + std::to_string(hits);
        return false;
    }
    for (size_t j = 1; j + 5 < t.size(); j++) {
        if (t[j] != kOpDef || !IsConstDst(t[j + 1])) continue;
        for (int k = 1; k <= 3; k++) {
            float v;
            memcpy(&v, &t[j + 2 + k], 4);
            if (v != 0.0f) continue;
            DWORD reg = t[j + 1] & 0x7FF;
            DWORD src = 0xA0000000u | ((DWORD)(k * 0x55) << 16) | reg;   // cN.yyyy / .zzzz / .wwww
            t[at + 2] = t[at + 3] = src;
            log = "vlight_normalize: dp3 at token " + std::to_string(at) + " now reads c" + std::to_string(reg) +
                  "." + std::string(4, "xyzw"[k]);
            return true;
        }
    }
    log = "vlight_normalize: no def constant with a zero y, z or w component";
    return false;
}
}  // namespace

const std::vector<Transform>& AllTransforms()
{
    static const std::vector<Transform> all = {
        { "vlight_normalize", "Xbox N.L on props and doors (removes the 1/sqrt(2) dimming)", &VLightApplies, &VLightApply },
    };
    return all;
}

const Transform* FindTransform(const std::string& id)
{
    for (auto& t : AllTransforms()) if (id == t.id) return &t;
    return nullptr;
}

}  // namespace lighting
