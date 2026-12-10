/**
 * @file native_menu_layout.cpp
 * @brief Menu rectangle arithmetic for native_menu::CanGrow and GrowForExtraRows.
 */
/**
 * @file native_menu_layout.cpp
 * @brief Menu rectangle arithmetic for native_menu::CanGrow and GrowForExtraRows.
 */
#include "game/native_menu_layout.h"
#include "game/addresses.h"
#include "game/addresses.h"
#include <algorithm>

namespace native_menu {
namespace {
/// Normalised rectangle as stored in the game's menu objects.
/// Normalised rectangle as stored in the game's menu objects.
struct Rect { float left, top, right, bottom; };
/// Vertical limits of the usable area.
/// Vertical limits of the usable area.
constexpr float safeTop = .025f, safeBottom = .975f;
/// Height of one menu row.
float RowPitch() { return *reinterpret_cast<const float*>(game::addr::MenuRowPitch); }
}

bool CanGrow(const void* menu, unsigned addedRows, float occupiedBottom)
{
    const auto* base = static_cast<const char*>(menu);
    const auto& title = *reinterpret_cast<const Rect*>(base + 0x23C);
    const auto& body = *reinterpret_cast<const Rect*>(base + 0x24C);
    return std::max(body.bottom, occupiedBottom) - title.top + addedRows * RowPitch()
           <= safeBottom - safeTop;
}

float GrowForExtraRows(void* menu, unsigned addedRows, float occupiedBottom)
{
    auto* base = static_cast<char*>(menu);
    // MenuSetTitleRect and MenuSetBodyRect store these; MenuBuildBackground reads both to build
    // the background quads on each activation.
    auto& title = *reinterpret_cast<Rect*>(base + 0x23C);
    auto& body = *reinterpret_cast<Rect*>(base + 0x24C);
    const float growth = addedRows * RowPitch();
    const float bottom = std::max(body.bottom, occupiedBottom);
    // Centre the added space; take more from above the title when a decoration (for example the
    // calibration caption) is near the bottom.
    const float up = std::min(std::max(0.f, title.top - safeTop),
                              std::max(growth * .5f, bottom + growth - safeBottom));
    title.top -= up;
    title.bottom -= up;
    body.top -= up;
    body.bottom += growth - up;
    // Existing items already have their normalised rect (MenuItemNormalise). Back is built next
    // from the row cursor at +0x264.
    auto rows = *reinterpret_cast<char***>(base + 8);
    auto end = *reinterpret_cast<char***>(base + 12);
    for (; rows != end; ++rows) {
        auto& rect = *reinterpret_cast<Rect*>(*rows + 0x118);
        rect.top -= up;
        rect.bottom -= up;
    }
    *reinterpret_cast<float*>(base + 0x264) -= up;
    return growth - up;
}
}
