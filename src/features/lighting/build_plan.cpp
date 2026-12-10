/**
 * @file build_plan.cpp
 * @brief Build plan for lighting profiles, see build_plan.h.
 */
#include "features/lighting/build_plan.h"
#include "features/lighting/bytecode_transforms.h"
#include <cctype>
#include <cstring>
#include <set>

namespace lighting {
namespace {
/** @brief Lower-case file extension including the dot. */
std::string LowerExt(const std::string& f)
{
    size_t d = f.find_last_of('.');
    std::string e = d == std::string::npos ? "" : f.substr(d);
    for (auto& c : e) c = (char)tolower((unsigned char)c);
    return e;
}
}  // namespace

void ParseHlslHeader(const std::string& text, std::string& entry, std::string& profile)
{
    std::string line = text.substr(0, text.find('\n'));
    if (line.rfind("//", 0) != 0) return;
    auto word = [&](const char* key, std::string& out) {
        size_t p = line.find(key);
        if (p == std::string::npos) return;
        p += strlen(key);
        while (p < line.size() && line[p] == ' ') p++;
        size_t e = p;
        while (e < line.size() && !isspace((unsigned char)line[e])) e++;
        if (e > p) out = line.substr(p, e - p);
    };
    word("entry:", entry);
    word("profile:", profile);
}

Stage SourceStage(const ShaderSource& s)
{
    std::string e = LowerExt(s.file);
    if (e == ".vsh") return Stage::Vertex;
    if (e == ".hlsl") {
        std::string entry = "main", prof = "ps_2_0";
        ParseHlslHeader(s.text, entry, prof);
        return prof.rfind("vs_", 0) == 0 ? Stage::Vertex : Stage::Pixel;
    }
    return Stage::Pixel;
}

Plan PlanBuilds(const Profile& p, const std::vector<GameShaderRef>& game)
{
    Plan plan;
    std::set<std::pair<int, std::string>> have, done;
    for (auto& g : game) have.insert({ (int)g.stage, g.name });
    for (auto& s : p.sources) {
        BuildItem it;
        it.shader = s.shader;
        it.stage = SourceStage(s);
        if (!have.count({ (int)it.stage, s.shader })) { plan.missing.push_back(s.shader); continue; }
        it.file = s.file;
        it.text = s.text;
        it.hlsl = LowerExt(s.file) == ".hlsl";
        it.profile = it.stage == Stage::Vertex ? "vs_2_0" : "ps_2_0";
        if (it.hlsl) ParseHlslHeader(s.text, it.entry, it.profile);
        it.macros = p.Macros();
        it.macros.push_back({ "HAS_SPEC", s.shader.find("Spec") != std::string::npos ? "1" : "0" });
        it.macros.push_back({ "HAS_DAMAGE", s.shader.find("_Damage") != std::string::npos ? "1" : "0" });
        done.insert({ (int)it.stage, s.shader });
        plan.items.push_back(std::move(it));
    }
    for (auto& id : p.transforms) {
        const Transform* t = FindTransform(id);
        if (!t) continue;
        for (auto& key : have) {
            Stage st = (Stage)key.first;
            if (done.count(key) || !t->applies(st, key.second)) continue;
            BuildItem it;
            it.shader = key.second;
            it.stage = st;
            it.fromSource = false;
            it.transform = id;
            done.insert(key);
            plan.items.push_back(std::move(it));
        }
    }
    return plan;
}

}  // namespace lighting
