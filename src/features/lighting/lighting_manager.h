/**
 * @file lighting_manager.h
 * @brief The lighting mode (PC, Xbox, Custom) and active profile, turned into shader replacements on the render thread.
 */
#pragma once
#include "features/lighting/lighting_profile.h"
#include "features/lighting/build_plan.h"
#include <string>
#include <vector>

namespace lighting {
/** @brief Lighting mode. */
enum class Mode { Pc = 0, Xbox = 1, Custom = 2 };
/** @brief "PC", "Xbox" or "Custom". */
const char* ModeName(Mode);
/** @brief Case-insensitive parse of a mode name. */
bool ParseMode(const std::string&, Mode&);
/** @brief Build result for one shader. */
struct ShaderState { std::string shader; Stage stage; bool fromSource; bool ok; bool active; std::string log; };
/** @brief Singleton owning the mode, the custom profile and the replacement shaders. */
class LightingManager {
public:
    static LightingManager& Get();
    void Init();                                  // after ShaderRegistry::Install; reads g_cfg; loads d3dx
    Mode GetMode() const;
    void SetMode(Mode);                           // persists [Lighting] Mode, rebuilds next frame
    const Profile& Active() const;                // PC, Xbox, or the custom profile (Xbox if none)
    bool HasCustom() const;
    const std::string& CustomName() const;
    Profile& EditCustom();                        // creates an unsaved "Custom" clone of Xbox if none
    bool SelectCustom(const std::string& name, std::string& err);   // load from disk, persists CustomProfile
    void AdoptCustom(Profile p);                  // becomes the (unsaved) custom profile
    bool SaveCustom(std::string& err);            // writes it, persists CustomProfile
    void RevertCustom();                          // back to the saved copy (or drop an unsaved one)
    void DropCustom();                            // no custom profile any more
    bool CustomModified() const;
    void MarkDirty();                             // rebuild 250 ms after the last call
    void RebuildNow();                            // rebuild at the next Tick
    void Tick();                                  // Present, render thread
    std::vector<ShaderState> States() const;
    std::vector<std::string> Missing() const;
    int ErrorCount() const;
    bool CompilerAvailable() const;
    std::wstring Root() const;                    // g_dir + L"cocfix_lighting\\"
    void LogState() const;
private:
    void Rebuild();
};
}
