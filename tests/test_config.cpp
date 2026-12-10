#include "platform/config_rows.h"
#include "test.h"
#include <cstring>

// The rule: nothing CoCFix offers needs a restart except the audio speaker mode; cheats and patches
// live only in cocfix.ini, each with a short one-line comment.
TEST(Config_OnlyAudioMayNeedRestart)
{
    for (size_t i = 0; i < ConfigRowCount(); ++i) {
        ConfigRowInfo r = ConfigRow(i);
        bool audio = !strcmp(r.section, "Audio") && !strcmp(r.key, "Surround");
        if ((r.apply == Apply::RestartAudio) != audio) {
            std::printf("  row %s/%s has the wrong apply class\n", r.section, r.key);
            g_failures++;
        }
    }
}

TEST(Config_IniOnlyRowsHaveShortComments)
{
    for (size_t i = 0; i < ConfigRowCount(); ++i) {
        ConfigRowInfo r = ConfigRow(i);
        if (r.apply != Apply::IniOnly) continue;
        bool ok = r.help && *r.help && strlen(r.help) <= 100 && !strchr(r.help, '\n');
        if (!ok) { std::printf("  ini-only row %s/%s needs a one-line comment of at most 100 characters\n", r.section, r.key); g_failures++; }
    }
}
