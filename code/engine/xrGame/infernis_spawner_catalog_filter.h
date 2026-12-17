#pragma once

#include "../xrCore/xr_ini.h"
#include <string_view>

namespace infernis_spawner {
inline bool catalog_active_mp_sections() {
    return !pSettings || READ_IF_EXISTS(pSettings, r_bool, "spawner_runtime", "active_mp_sections", true);
}

inline bool catalog_section_allowed(const CInifile& settings, LPCSTR section, bool active_mp_sections) {
    if (active_mp_sections)
        return true;
    // An explicit marker supports mod sections and can exempt SP sections named mp_*.
    const std::string_view name(section);
    const bool multiplayer = settings.line_exist(section, "spawner_mp")
        ? settings.r_bool(section, "spawner_mp")
        : name.compare(0, 3, "mp_") == 0;
    return !multiplayer;
}
} // namespace infernis_spawner
