#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
// Written by Ivan Danko, 2026-12-09: ruler N-0 - the hook of the frame measurement ( snd_source_hook.h )
// Створено (Ivan Danko, 2026-12-09): замір N-0 - гачок заміру кадру ( snd_source_hook.h )
#include "snd_source_hook.h"
#include <sys/stat.h>

static bool source_file_exists(LPCSTR name) {
    string_path physical;
    if (FS.exist(physical, "$game_sounds$", name)) return true;
    FS.update_path(physical, "$game_sounds$", name);
    struct _stat info;
    return _stat(physical, &info) == 0 && info.st_size > 0;
}

bool snd_localized_exists(LPCSTR name) {
    if (source_file_exists(name)) return true;
    if (!snd_language[0] || !xr_strcmp(snd_language, "default")) return false;
    for (const char* p = snd_language; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return false;
    string_path localized;
    xr_sprintf(localized, "localization\\%s\\%s", snd_language, name);
    return source_file_exists(localized);
}

// Written by Ivan Danko, 2026-12-09: ruler N-0 ( snd_source_hook.h ) - the hook xrEngine sets while "cpu_frame_stats 1", and one
// i_create_source call measured for it ( what 0 ); the load of a new source is measured apart ( what 1 )
// Створено (Ivan Danko, 2026-12-09): замір N-0 ( snd_source_hook.h ) - гачок, який xrEngine ставить, поки "cpu_frame_stats 1", і
// один виклик i_create_source, виміряний для нього ( what 0 ); завантаження нового джерела вимірюється окремо ( what 1 )
XRSOUND_API void (*g_snd_source_hook)(u32 what, u64 ticks) = nullptr;

namespace {
struct snd_source_time {
    const u64 start;
    snd_source_time() : start(g_snd_source_hook ? CPU::QPC() : 0) {}
    ~snd_source_time() {
        if (start && g_snd_source_hook)
            g_snd_source_hook(0, CPU::QPC() - start);
    }
    snd_source_time(const snd_source_time&) = delete;
    snd_source_time& operator=(const snd_source_time&) = delete;
};
} // namespace

CSoundRender_Source* CSoundRender_Core::i_create_source(LPCSTR name) {
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - this call measured ( snd_source_time above )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - цей виклик вимірюється ( snd_source_time вище )
    const snd_source_time snd_time;
    // Search
    string_path id;
    xr_strcpy(id, name);
    strlwr(id);
    if (strext(id))
        *strext(id) = 0;
    // Language packs mirror paths under gamedata/sounds/localization/<language>/.
    // Each missing file keeps the unprefixed sound from the original game.
    if (snd_language[0] && xr_strcmp(snd_language, "default") && xr_strlen(snd_language) < 32) {
        bool safe = true;
        for (const char* p = snd_language; *p; ++p)
            if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) safe = false;
        if (safe) {
            string_path localized;
            xr_sprintf(localized, "localization\\%s\\%s.ogg", snd_language, id);
            if (source_file_exists(localized)) {
                xr_sprintf(id, "localization\\%s\\%s", snd_language, name);
                strlwr(id);
                if (strext(id)) *strext(id) = 0;
            }
        }
    }
    for (u32 it = 0; it < s_sources.size(); it++) {
        if (0 == xr_strcmp(*s_sources[it]->fname, id))
            return s_sources[it];
    }

    // Load a _new one
    CSoundRender_Source* S = xr_new<CSoundRender_Source>();
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - the load of a new source measured apart
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - завантаження нового джерела вимірюється окремо
    const u64 snd_load = g_snd_source_hook ? CPU::QPC() : 0;
    S->load(id);
    if (snd_load && g_snd_source_hook)
        g_snd_source_hook(1, CPU::QPC() - snd_load);
    s_sources.push_back(S);
    return S;
}

void CSoundRender_Core::i_destroy_source(CSoundRender_Source* S) {
    // No actual destroy at all
}
