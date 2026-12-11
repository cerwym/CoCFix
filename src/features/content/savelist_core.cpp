/**
 * @file savelist_core.cpp
 * @brief Ordering and windowing of the save list (see savelist_core.h).
 */
#include "features/content/savelist_core.h"
#include <algorithm>
#include <cctype>

namespace savelist {

bool IsAutoName(const std::string& name)
{
    std::string s(name);
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s.find("auto") != std::string::npos;
}

/** @brief Clamps @p offset to [0, total - window] (0 when everything fits). */
static int Clamp(int offset, int total, int window)
{
    const int last = std::max(0, total - window);
    return std::clamp(offset, 0, last);
}

Plan BuildPlan(std::vector<Folder> folders, int offset, int window)
{
    Plan p;
    std::vector<Folder> saves;
    for (auto& f : folders) {
        if (!f.hasSave || f.name.empty() || f.name.size() > kMaxName) continue;
        if (IsAutoName(f.name)) p.names.push_back(f.name);
        else saves.push_back(std::move(f));
    }
    std::sort(saves.begin(), saves.end(), [](const Folder& a, const Folder& b) {
        return a.time != b.time ? a.time > b.time : a.name < b.name;
    });
    p.total = (int)saves.size();
    p.offset = Clamp(offset, p.total, window);
    for (int i = p.offset; i < p.total && i < p.offset + window; i++) p.names.push_back(saves[i].name);
    return p;
}

int Step(int offset, int delta, int total, int window)
{
    return Clamp(offset + delta * window, total, window);
}

}  // namespace savelist
