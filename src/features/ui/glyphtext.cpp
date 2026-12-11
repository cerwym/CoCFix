/**
 * @file glyphtext.cpp
 * @brief Controller button glyphs inside the game's own text.
 *
 * HfeGuiFontTextureImpl caches each string as glyph quads in a slot. The GUI rebuilds its strings
 * every frame, so a device change shows at once.
 *  - GuiBuildText(this, const char* s, 6 more) returns a slot. It makes one 4-vertex quad per
 *    non-space character (a space only advances). A vertex is { short x*10, y*10, u, v },
 *    relative to the origin given when drawing. Slot table: this+0x24+slot*8 is the vertex
 *    pointer, this+0x2A+slot*8 the vertex count (u16).
 *  - GuiDrawText(this, renderer, slot, x, y, colour, flag) is detoured by ui2d.cpp.
 *
 * While a controller is the active device, known strings are rewritten before building: each
 * glyph token becomes "MM", whose two quads give the glyph its place and size in the line. The
 * quads are collapsed so nothing is drawn, and when the slot is drawn the glyph is queued at
 * that spot and drawn by the ImGui overlay at Present.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include "features/input/keytokens.h"
#include <algorithm>
#include "game/gametext.h"
#include "imgui.h"
#include <intrin.h>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

// ---- what is rewritten ------------------------------------------------------------------
// Tokens: {A} {B} {X} {Y} {LB} {RB} {LT} {RT} {START} {BACK} {LS} {RS} {L3} {R3} {DPAD}
/** @brief Exact game string and the text that replaces it. */
struct Rewrite { const char* from; const char* to; };
static const Rewrite kRewrites[] = {
    { "Select", "{A}Select" },
    { "Back",   "{B}Back" },
};

/** @brief Token name to glyph. */
static const struct { const char* tok; GlyphId g; } kTokens[] = {
    {"A", GLYPH_A}, {"B", GLYPH_B}, {"X", GLYPH_X}, {"Y", GLYPH_Y}, {"LB", GLYPH_LB}, {"RB", GLYPH_RB},
    {"LT", GLYPH_LT}, {"RT", GLYPH_RT}, {"START", GLYPH_START}, {"BACK", GLYPH_BACK}, {"LS", GLYPH_LS},
    {"RS", GLYPH_RS}, {"L3", GLYPH_LS_CLICK}, {"R3", GLYPH_RS_CLICK}, {"DPAD", GLYPH_DPAD},
    {"UP", GLYPH_DPAD_UP}, {"DOWN", GLYPH_DPAD_DOWN}, {"LEFT", GLYPH_DPAD_LEFT}, {"RIGHT", GLYPH_DPAD_RIGHT},
};

/**
 * @brief Glyph of the pad button whose mapping presses @p action.
 * @param action "ACTION" for a game action, or "#KEYNAME" for a key.
 * @return The glyph (first match in slot order), or -1 if no pad button does.
 */
int Glyph_ForAction(const char* action)
{
    static const GlyphId kSlot[16] = { GLYPH_A, GLYPH_B, GLYPH_X, GLYPH_Y, GLYPH_LB, GLYPH_RB, GLYPH_LT, GLYPH_RT,
        GLYPH_BACK, GLYPH_START, GLYPH_LS_CLICK, GLYPH_RS_CLICK, GLYPH_DPAD_UP, GLYPH_DPAD_DOWN, GLYPH_DPAD_LEFT, GLYPH_DPAD_RIGHT };
    size_t n = strlen(action);
    for (int i = 0; i < 20; i++) {                     // 16..19: the left stick's four directions
        const std::string& m = g_cfg.padMap[i];
        for (size_t at = 0; at < m.size(); ) {
            size_t end = m.find('+', at);
            if (end == std::string::npos) end = m.size();
            size_t b = at;
            while (b < end && (m[b] == '~' || m[b] == '@')) b++;
            bool isAction = b > at && m[b - 1] == '@';
            bool keyMatch = !isAction && action[0] == '#';                 // "#ESCAPE": a key name
            const char* want = keyMatch ? action + 1 : action;
            size_t wn = keyMatch ? n - 1 : n;
            if ((isAction || keyMatch) && end - b == wn && !_strnicmp(m.c_str() + b, want, wn)) return i < 16 ? kSlot[i] : GLYPH_LS;
            at = end + 1;
        }
    }
    return -1;
}

/** @brief A glyph token in a string; @c quad is the index of the first of its two quads. */
struct Mark { GlyphId g; int quad; };
/** @brief A glyph position relative to the text origin, in pixels (taken from the quads). */
struct Placed { GlyphId g; float x0, y0, x1, y1; };

/**
 * @brief Replaces glyph tokens in @p src with "MM" placeholders.
 * @param out   String to build.
 * @param marks Token positions (quad index = number of non-space characters before it).
 * @return True if any glyph was placed.
 */
static bool Expand(const char* src, std::string& out, std::vector<Mark>& marks)
{
    out.clear(); marks.clear();
    int quads = 0;
    for (const char* p = src; *p; ) {
        if (*p == '{') {
            const char* e = strchr(p, '}');
            if (e && e - p < 24) {
                std::string t(p + 1, e);
                int g = -1;
                if (t[0] == '@') g = Glyph_ForAction(t.c_str() + 1);
                else for (auto& k : kTokens) if (t == k.tok) { g = k.g; break; }
                if (g >= 0) { marks.push_back({ (GlyphId)g, quads }); out += "MM"; quads += 2; p = e + 1; goto next; }
                if (t[0] == '@') { p = e + 1; out += "button"; quads += 6; goto next; }   // action not on the pad
            }
        }
        if (*p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') quads++;
        out += *p++;
    next:;
    }
    return !marks.empty();
}

// Key Configuration (CONTROLS menu): each action's label gets the pad button mapped to it.
// Active only while that screen is up, detected by its "Movement / Game" heading being built.
static const Rewrite kKeyConfig[] = {
    { "Forwards", "{@FORWARD} Forwards" }, { "Backwards", "{@BACKWARD} Backwards" },
    { "Strafe Left", "{@STRAFELEFT} Strafe Left" }, { "Strafe Right", "{@STRAFERIGHT} Strafe Right" },
    { "Crouch", "{@CROUCH} Crouch" }, { "Jump", "{@JUMP} Jump" }, { "Sneak", "{@SNEAK} Sneak" },
    { "Lean Left", "{@LEANLEFT} Lean Left" }, { "Lean Right", "{@LEANRIGHT} Lean Right" },
    { "Look Strafe", "{@LOOKSTRAFE} Look Strafe" }, { "Action", "{@USE} Action" },
    { "Inventory", "{@INVENTORY} Inventory" }, { "Quick Heal", "{@QUICKHEAL} Quick Heal" },
    { "Skip Scene", "{@SKIP} Skip Scene" }, { "Aim", "{@AIM} Aim" }, { "Fire", "{@FIRE} Fire" },
    { "Reload", "{@RELOAD} Reload" }, { "Hide/Show Weapon", "{@HIDEWEAPON} Hide/Show Weapon" },
};
static DWORD s_keyConfigSeen = 0;
/** @brief True when @p s equals @p label ignoring surrounding spaces. */
static bool SameLabel(const char* s, const char* label)
{
    while (*s == ' ') s++;
    size_t n = strlen(label);
    if (strncmp(s, label, n)) return false;
    for (s += n; *s; s++) if (*s != ' ') return false;
    return true;
}

/** @brief Replacement text for the string being built, or null to leave it. */
static const char* RewriteFor(const char* s)
{
    for (auto& r : kRewrites) if (!strcmp(s, r.from)) return r.to;
    if (!strcmp(s, "Movement / Game")) { s_keyConfigSeen = GetTickCount(); return nullptr; }
    if (GetTickCount() - s_keyConfigSeen < 500)
        for (auto& r : kKeyConfig) if (SameLabel(s, r.from)) {
            // Leave the label alone when the action is not mapped on the pad.
            char act[24]; const char* e = strchr(r.to + 2, '}');
            size_t n = e ? (size_t)(e - (r.to + 2)) : 0;
            if (n == 0 || n >= sizeof act) return nullptr;
            memcpy(act, r.to + 2, n); act[n] = 0;
            return Glyph_ForAction(act) >= 0 ? r.to : nullptr;
        }
    return nullptr;
}

// ---- per-slot glyph placements ------------------------------------------------------------
static std::unordered_map<uint64_t, std::vector<Placed>> s_slots;
static std::vector<uint64_t> s_backSlots;         ///< slots holding the "{B}Back" menu item
static bool s_backThis = false, s_backPrev = false;   ///< such a slot drawn this frame / the last finished frame

/** @brief True while a menu's "Back" row is on screen (drawn in the last finished frame or this one). */
bool GlyphText_BackShown() { return s_backThis || s_backPrev; }
/** @brief Ends a frame (from Present): a Back row not drawn in the finished frame is no longer shown. */
void GlyphText_FrameEnd() { s_backPrev = s_backThis; s_backThis = false; }
/** @brief Map key for a text object and slot. */
static inline uint64_t Key(void* self, unsigned slot) { return ((uint64_t)(uintptr_t)self << 16) | slot; }

/** @brief A glyph waiting to be drawn at screen position (x0,y0)-(x1,y1) with alpha @c a. */
struct Queued { GlyphId g; float x0, y0, x1, y1; float a; };
static std::vector<Queued> s_queue, s_draw;

// ---- diagnostics ------------------------------------------------------------------------
static int s_traceBuild = 0;
/** @brief Logs the next @p n text builds. */
void GlyphText_Trace(int n) { s_traceBuild = n; }
static volatile LONG s_builds = 0, s_rewrites = 0;
/** @brief Number of text builds seen. */
LONG GlyphText_Builds() { return s_builds; }
static bool s_loggedMismatch = false, s_loggedDraw = false;

typedef unsigned(__thiscall* BuildText_t)(void*, const char*, int, int, int, int, int, int);
static BuildText_t o_BuildText = nullptr;

/** @brief GuiBuildText hook: rewrites the string, builds it, and collapses the glyph placeholder quads. */
static unsigned __fastcall hk_BuildText(void* self, void*, const char* s, int a2, int a3, int a4, int a5, int a6, int a7)
{
    InterlockedIncrement(&s_builds);
    const char* const s0 = s;
    const char* rw = (s && Input_Active() == DEV_PAD) ? RewriteFor(s) : nullptr;
    std::string kb;
    if (s && strchr(s, '{')) {
        static std::vector<std::string> seen;
        std::string key(s);
        if (seen.size() < 64 && std::find(seen.begin(), seen.end(), key) == seen.end()) {
            seen.push_back(key);
            Log("glyphs: text with {tokens} (%s): \"%.80s\"", Input_Active() == DEV_PAD ? "controller" : "keyboard", s);
        }
        if (Input_Active() != DEV_PAD) {   // keyboard: show the bound key, never raw braces
            kb = ExpandKeyboardTokens(s, &Pad_ActionKeyName);
            s = kb.c_str();
        } else if (!rw) rw = s;            // a line of a tip from hk_GetText
    }
    std::string built; std::vector<Mark> marks;
    if (rw && Expand(rw, built, marks)) s = built.c_str();
    else marks.clear();

    unsigned slot = o_BuildText(self, s, a2, a3, a4, a5, a6, a7);
    if (slot >= 200) return slot;
    uint8_t* tab = (uint8_t*)self + 0x24 + slot * 8;
    short* v = *(short**)tab;
    unsigned nv = *(unsigned short*)(tab + 6);
    if (s_traceBuild > 0 && s) {
        s_traceBuild--;
        Log("text: build slot %u, %u chars -> %u verts, caller 0x%06X: \"%.60s\"", slot,
            (unsigned)strlen(s), nv, (unsigned)(uintptr_t)_ReturnAddress(), s);
    }

    uint64_t key = Key(self, slot);
    const bool back = s0 && !strcmp(s0, "Back");   // the menu's Back row, whichever device is active
    auto bi = std::find(s_backSlots.begin(), s_backSlots.end(), key);
    if (back && bi == s_backSlots.end() && s_backSlots.size() < 64) s_backSlots.push_back(key);
    else if (!back && bi != s_backSlots.end()) s_backSlots.erase(bi);
    if (marks.empty()) { if (!s_slots.empty()) s_slots.erase(key); return slot; }

    std::vector<Placed>& out = s_slots[key];
    out.clear();
    for (auto& m : marks) {
        unsigned q0 = m.quad * 4, q1 = q0 + 8;
        if (!v || q1 > nv) {
            if (!s_loggedMismatch) { s_loggedMismatch = true; Log("glyphs: text \"%s\" has %u verts, glyph quad out of range", s, nv); }
            continue;
        }
        short x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
        for (unsigned i = q0; i < q1; i++) {
            short* p = v + i * 4;
            if (p[0] < x0) x0 = p[0]; if (p[0] > x1) x1 = p[0];
            if (p[1] < y0) y0 = p[1]; if (p[1] > y1) y1 = p[1];
        }
        for (unsigned i = q0; i < q1; i++) { short* p = v + i * 4; p[0] = x0; p[1] = y0; }   // collapse
        out.push_back({ m.g, x0 * 0.1f, y0 * 0.1f, x1 * 0.1f, y1 * 0.1f });
    }
    InterlockedIncrement(&s_rewrites);
    return slot;
}

/**
 * @brief Queues the glyphs of a slot being drawn. Called from the GuiDrawText detour in ui2d.cpp.
 * @param self   Text object being drawn.
 * @param slot   Glyph slot index.
 * @param x      X origin as drawn, after any pillarbox remap.
 * @param y      Y origin as drawn, after any pillarbox remap.
 * @param xscale Horizontal scale applied to the glyph quads.
 * @param colour ARGB text colour; its alpha is used for the glyph (0 means opaque).
 */
void GlyphText_OnDraw(void* self, unsigned slot, float x, float y, float xscale, unsigned colour)
{
    if (!s_backSlots.empty() && std::find(s_backSlots.begin(), s_backSlots.end(), Key(self, slot)) != s_backSlots.end())
        s_backThis = true;
    if (s_slots.empty()) return;
    auto it = s_slots.find(Key(self, slot));
    if (it == s_slots.end() || it->second.empty()) return;
    if (!s_loggedDraw) { s_loggedDraw = true; Log("glyphs: first glyph draw at %.1f,%.1f (x scale %.3f, colour %08X)", x, y, xscale, colour); }
    float a = ((colour >> 24) & 0xFF) / 255.0f;
    if (colour == 0) a = 1.0f;
    for (auto& p : it->second) {
        if (s_queue.size() >= 256) break;
        // Square glyph the height of the token's quads, centred in the space the token took.
        float h = (p.y1 - p.y0);
        float cx = x + (p.x0 + p.x1) * 0.5f * xscale, cy = y + (p.y0 + p.y1) * 0.5f;
        float half = h * 0.5f;
        s_queue.push_back({ p.g, cx - half, cy - half, cx + half, cy + half, a });
    }
}

/** @brief Moves the queued glyphs to the draw list; true if there are any. */
bool GlyphText_Pending()
{
    s_draw.swap(s_queue);
    s_queue.clear();
    return !s_draw.empty();
}

/** @brief Draws the glyphs from the last GlyphText_Pending through ImGui. */
void GlyphText_DrawQueued()
{
    void* tex = Glyph_Texture();
    if (!tex) { s_draw.clear(); return; }
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (auto& q : s_draw) {
        float uv[4];
        if (!Glyph_UV(q.g, uv)) continue;
        dl->AddImage((ImTextureID)tex, ImVec2(q.x0, q.y0), ImVec2(q.x1, q.y1), ImVec2(uv[0], uv[1]), ImVec2(uv[2], uv[3]),
                     IM_COL32(255, 255, 255, (int)(255 * q.a)));
    }
    s_draw.clear();
}

/** @brief Writes a one-line counter summary to @p out. */
void GlyphText_Stats(char* out, size_t n)
{
    snprintf(out, n, "builds %ld, rewritten %ld, slots with glyphs %u", s_builds, s_rewrites, (unsigned)s_slots.size());
}

// ---- Xbox wording for tips ---------------------------------------------------------------
// GetText(textMgr, id) returns the string for an id. The text table holds the Xbox strings and
// their PC replacements (the game maps each Xbox id to its PC id). While the pad is in use,
// tips that name controls get the Xbox wording with glyph tokens. Both ids of a pair are covered.
/** @brief Xbox tip: Xbox string id, PC string id (0 if none) and the replacement text. */
struct TipText { int xbox, pc; const char* text; };
static const TipText kTips[] = {
    { 0x1971, 0x1AC4, "Game tips are currently active. If you don't want to see any Game tips, they can be turned off "
                      "from the game options. You can press {#ESCAPE} at any time during gameplay to access the options menu." },
    { 0x1972, 0x1AC5, "Watch out for medical boxes, they contain all the treatments needed to patch up any injuries. "
                      "You can apply treatments through either the interface, or the quick heal button {@QUICKHEAL}." },
    { 0x19B8, 0x1AC6, "Game tips can be turned off from the game options. You can press {#ESCAPE} at any time during "
                      "gameplay to access the options menu." },
    { 0x198C, 0x1AC7, "You can also use {@QUICKHEAL} in-game to quick heal. This will bypass the interface and try to "
                      "apply treatments to all existing injuries. Use with caution if you are running low on medical supplies." },
    { 0x1882, 0x1AC8, "Unable to load saved Options. A new save will be created using default settings. Press {A} to continue." },
    { 0x1976, 0x1AC9, "You've picked up an inventory item! Open the interface {@INVENTORY} to view this item and its "
                      "description. Highlight the item and press {A} to use it with a character, an object, or even by itself." },
    { 0x19B5, 0x1ACA, "Open the interface {@INVENTORY} to view your current inventory. Highlight an item and press {A} "
                      "to use it with a character, an object, or by itself." },
    { 0x1975, 0,      "The aim button {@AIM} can be used with most weapons to aid accuracy. Aim for the legs to slow "
                      "down an advancing enemy, or hit the head for heavy damage. Avoid firing too quickly, and don't forget to reload {@RELOAD}!" },
};

typedef const char*(__thiscall* GetText_t)(void*, int);
static GetText_t o_GetText = nullptr;
static int s_traceText = 0, s_aliasFrom = -1, s_aliasTo = 0;
/** @brief Development aid: makes text id @p from return the text of id @p to. */
void GlyphText_Alias(int from, int to) { s_aliasFrom = from; s_aliasTo = to; }
/** @brief Logs the next @p n GetText lookups. */
void GlyphText_TraceIds(int n) { s_traceText = n; }

/** @brief GetText hook: serves registered texts and the Xbox tip wording. */
static const char* __fastcall hk_GetText(void* self, void*, int id)
{
    const char* r = o_GetText(self, id);
    if (s_traceText > 0) { s_traceText--; Log("text: id 0x%X -> \"%.70s\"", id, r ? r : "(null)"); }
    if (const char* own = GameText_Find(id)) return own;
    if (id == 0xF79 || id == 0xF7A || id == 0xF7B || id == 0xFAE) g_layoutScreenSeen = GetTickCount();
    if (id == s_aliasFrom && s_aliasTo) return hk_GetText(self, nullptr, s_aliasTo);   // dev alias
    if (Input_Active() == DEV_PAD)
        for (auto& t : kTips) if (id == t.xbox || (t.pc && id == t.pc)) return t.text;
    return r;
}

/** @brief Original (unhooked) game text for @p id, or null if the hook is not installed. */
const char* GlyphText_Get(int id) { return o_GetText ? o_GetText((void*)game::addr::TextTable, id) : nullptr; }

/** @brief Installs the GetText and GuiBuildText hooks. */
void GlyphText_InstallCodeHooks()
{
    static const uint8_t kGet[] = { 0x51, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10 };
    if (CheckBytes(game::addr::GetText, kGet, sizeof kGet))
        o_GetText = (GetText_t)Detour(game::addr::GetText, sizeof kGet, (void*)&hk_GetText);
    Log("glyphs: text lookup hook %s", o_GetText ? "ok" : "FAILED (bytes differ)");
    static const uint8_t kBuild[] = { 0x53, 0x8B, 0x5C, 0x24, 0x08 };
    if (CheckBytes(game::addr::GuiBuildText, kBuild, sizeof kBuild))
        o_BuildText = (BuildText_t)Detour(game::addr::GuiBuildText, sizeof kBuild, (void*)&hk_BuildText);
    Log("glyphs: text build hook %s", o_BuildText ? "ok" : "FAILED (bytes differ)");
}
