/**
 * @file lighting_profile.h
 * @brief Lighting profiles: parameters (become `#define`s), replacement sources, transforms.
 *
 * No Direct3D code. Disk layout: `Engine\cocfix_lighting\<name>\profile.ini` plus source files.
 */
#pragma once
#include "features/lighting/shader_types.h"

namespace lighting {
/** @brief A tunable parameter, compiled into the shaders as a macro. */
struct Param {
    std::string name;            // macro name
    float value = 0, min = 0, max = 1;
    bool isBool = false;
    std::string label;
    bool user = false;           // added by the player ([UserParams])
    bool operator==(const Param&) const = default;
};
/** @brief Replacement source for one game shader. */
struct ShaderSource {
    std::string shader;          // game shader name, e.g. "BackgroundDiffuseLmap"
    std::string file;            // e.g. "BackgroundDiffuseLmap.psh" (.psh/.vsh asm, .hlsl HLSL)
    std::string text;
    bool operator==(const ShaderSource&) const = default;
};
/** @brief A lighting profile. */
struct Profile {
    std::string name;
    std::string basedOn;         // "PC" or "Xbox" for user profiles, "" for the built-ins
    bool builtIn = false;
    std::vector<Param> params;
    std::vector<ShaderSource> sources;
    std::vector<std::string> transforms;   // enabled transform ids
    std::vector<Macro> Macros() const;     // params -> macros (bool -> 0/1)
    Param* FindParam(const std::string& name);
    const Param* FindParam(const std::string& name) const;
    ShaderSource* FindSource(const std::string& shader);
    const ShaderSource* FindSource(const std::string& shader) const;
    bool HasTransform(const std::string& id) const;
    void SetTransform(const std::string& id, bool on);
    bool operator==(const Profile&) const = default;
};

/** @brief Built-in PC profile. */
Profile BuiltInPc();
/** @brief Built-in Xbox profile. */
Profile BuiltInXbox();
/** @brief Copy of a profile under a new name. */
Profile CloneProfile(const Profile& from, const std::string& newName);
bool ValidProfileName(const std::string& name);   // 1-32 of [A-Za-z0-9 _-], no edge spaces, not PC/Xbox
bool ValidMacroName(const std::string& name);     // C identifier, 1-32 chars
std::string FormatFloat(float v);                 // shortest round-trip, always '.' (locale-free)

bool LoadProfile(const std::wstring& root, const std::string& name, Profile& out, std::string& err);
bool SaveProfile(const std::wstring& root, const Profile& p, std::string& err);
bool RenameProfile(const std::wstring& root, const std::string& from, const std::string& to, std::string& err);
bool DeleteProfile(const std::wstring& root, const std::string& name, std::string& err, bool toRecycleBin = true);
std::vector<std::string> ListUserProfiles(const std::wstring& root);   // sorted; root ends with '\'
}
