/**
 * @file shader_names.cpp
 * @brief Shader naming helpers, see shader_names.h.
 */
#include "features/lighting/shader_names.h"
#include <cctype>
#include <cstring>

namespace lighting {

size_t TokenCount(const DWORD* t, size_t max)
{
    if (!t || max == 0) return 0;
    for (size_t i = 1; i < max;) {
        DWORD tok = t[i];
        if (tok == 0x0000FFFF) return i + 1;
        if ((tok & 0xFFFF) == 0xFFFE) i += 1 + ((tok >> 16) & 0x7FFF);   // comment block
        else i++;
    }
    return 0;
}

std::string DebugPathName(const DWORD* t, size_t count)
{
    if (!t) return "";
    const char* p = (const char*)t;
    size_t len = count * 4;
    static const char key[] = "PcShaders\\";
    for (size_t i = 0; i + 10 < len; i++) {
        if (memcmp(p + i, key, 10) != 0) continue;
        size_t e = i + 10;
        while (e < len && p[e] && p[e] != '.') e++;
        return std::string(p + i + 10, e - i - 10);
    }
    return "";
}

bool ShaderFileStem(const char* path, std::string& stem, Stage& stage)
{
    if (!path) return false;
    std::string s(path);
    for (auto& c : s) if (c == '/') c = '\\';
    std::string low = s;
    for (auto& c : low) c = (char)tolower((unsigned char)c);
    size_t n = low.size();
    if (n < 5) return false;
    std::string ext = low.substr(n - 4);
    if (ext == ".pso") stage = Stage::Pixel;
    else if (ext == ".vso") stage = Stage::Vertex;
    else return false;
    size_t slash = low.find_last_of('\\');
    if (slash == std::string::npos || slash < 7 || low.compare(slash - 7, 8, "shaders\\") != 0) return false;
    stem = s.substr(slash + 1, n - 4 - slash - 1);
    return !stem.empty();
}

}  // namespace lighting
