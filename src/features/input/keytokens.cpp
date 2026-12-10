/**
 * @file keytokens.cpp
 * @brief Implements ExpandKeyboardTokens.
 */
#include "features/input/keytokens.h"
#include <cstring>
#include <cstdlib>

std::string ExpandKeyboardTokens(const char* src, const char* (*actionKey)(const char* action))
{
    static const struct { const char* tok; const char* key; } kPad[] = {
        { "A", "Enter" }, { "B", "Esc" }, { "START", "Esc" }, { "BACK", "Tab" },
        { "UP", "Up" }, { "DOWN", "Down" }, { "LEFT", "Left" }, { "RIGHT", "Right" }, { "DPAD", "Arrow keys" },
    };
    std::string out;
    for (const char* p = src; *p; ) {
        const char* e = *p == '{' ? strchr(p, '}') : nullptr;
        if (!e || e - p >= 24) { out += *p++; continue; }
        const std::string t(p + 1, e);
        std::string rep;
        if (!t.empty() && t[0] == '@') {
            const char* k = actionKey ? actionKey(t.c_str() + 1) : nullptr;
            rep = k && *k ? k : t.substr(1);
        } else {
            for (auto& k : kPad) if (t == k.tok) rep = k.key;
            if (rep.empty()) rep = t;
        }
        out += rep;
        p = e + 1;
    }
    return out;
}
