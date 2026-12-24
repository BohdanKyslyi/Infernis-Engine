#include "stdafx.h"
#include "HandClock.h"
#include "../xrEngine/shader_bus.h"
#include "Actor.h"
#include "inventory.h"
#include "ItemUseController.h"
#include "level.h"
#include "player_hud.h"
#include "UIGameCustom.h"
#include "Weapon.h"

extern ENGINE_API int g_current_renderer;

namespace {
u32 clock_lane(LPCSTR name, LPCSTR description) {
    return ShaderBus::try_register(name, "xrGame.hand_clock", description, "xrGame/HandClock.cpp");
}

// DX9's ps_2_0 has room for a dot product, but not a decimal formatter.
// The prefix sum at each digit position selects the corresponding tile.
void set_digits(u32 token, int a, int b, int c, int d) {
    ShaderBus::set(token, float(a), float(b - a), float(c - b), float(d - c));
}
} // namespace

CHandClock::CHandClock() {
    if (!pSettings || !pSettings->section_exist("hud_extensions") ||
        !READ_IF_EXISTS(pSettings, r_bool, "hud_extensions", "enable_hand_clock", false))
        return;

    // The existing RG-01 materials use this lane on every backend. It is
    // provided by xrEngine independently of SSFX and the Lua VM.
    m_lane = clock_lane("rege_watch", "Hour, minute, normalized HP, live");
    if (m_lane && (g_current_renderer == 1 || g_current_renderer == 2)) {
        m_time_digits = clock_lane("rege_watch_time", "DX9 time glyph deltas");
        m_life_digits = clock_lane("rege_watch_life", "DX9 percent glyph deltas");
        if (m_time_digits && m_life_digits)
            m_led = clock_lane("rege_watch_led", "DX9 LED color and normalized HP");
    }
    Reset();
}

void CHandClock::Reset() {
    if (m_lane)
        ShaderBus::set(m_lane, 0.f, 0.f, 0.f, 0.f);
    if (m_led) {
        ShaderBus::set(m_led, 0.f, 0.f, 0.f, 0.f);
        ShaderBus::set(m_time_digits, 0.f, 0.f, 0.f, 0.f);
        ShaderBus::set(m_life_digits, 0.f, 0.f, 0.f, 0.f);
    }
    m_minute = u32(-1);
    m_health = 0.f;
}

void CHandClock::Update(CLevel& level) {
    if (!m_lane)
        return;

    CActor* actor = level.game && IsGameTypeSingle()
                        ? smart_cast<CActor*>(level.CurrentViewEntity()) : nullptr;
    const float maximum = actor ? actor->GetMaxHealth() : 0.f;
    if (!actor || !actor->g_Alive() || maximum <= 0.f || !std::isfinite(maximum) ||
        !std::isfinite(actor->GetfHealth())) {
        if (m_minute != u32(-1))
            Reset();
        return;
    }

    const u32 minute = level.GetGameDayTimeMS() / 60000u;
    const float health = clampr(actor->GetfHealth() / maximum, 0.f, 1.f);
    if (minute == m_minute && health == m_health)
        return;

    const int hh = int(minute / 60u), mm = int(minute % 60u);
    if (ShaderBus::set(m_lane, float(hh), float(mm), health, 1.f)) {
        if (m_led) {
            const int hp = int(health * 100.f + 0.5f);
            set_digits(m_time_digits, hh / 10, hh % 10, mm / 10, mm % 10);
            // 10 is the percent glyph, 15 is a blank in both supplied atlases.
            set_digits(m_life_digits, hp == 100 ? 1 : 15, hp >= 10 ? (hp / 10) % 10 : 15,
                       hp % 10, 10);
            if (health < 0.25f)
                ShaderBus::set(m_led, 1.f, 0.12f, 0.04f, health);
            else if (health < 0.50f)
                ShaderBus::set(m_led, 1.f, 0.67f, 0.07f, health);
            else
                ShaderBus::set(m_led, 0.29f, 1.f, 0.41f, health);
        }
        m_minute = minute;
        m_health = health;
    }
}

namespace {
LPCSTR inspection_section() {
    // Resolve the actual hands on each press. Suits can share a visual
    // even if their outfit and player_hud_section names differ.
    const shared_str& hands = g_player_hud->section_name();
    if (hands.size() && pSettings->section_exist(hands.c_str())) {
        LPCSTR hud = READ_IF_EXISTS(pSettings, r_string, hands.c_str(), "hand_clock_hud", nullptr);
        if (hud && *hud)
            return hud;
        LPCSTR visual = READ_IF_EXISTS(pSettings, r_string, hands.c_str(), "visual", nullptr);
        if (visual && *visual && pSettings->section_exist("hand_clock_visuals")) {
            xr_string key(visual);
            for (char& ch : key) {
                if (ch == '\\')
                    ch = '/';
                else if (ch >= 'A' && ch <= 'Z')
                    ch = char(ch - 'A' + 'a');
            }
            if (key.size() >= 4 && key.compare(key.size() - 4, 4, ".ogf") == 0)
                key.resize(key.size() - 4);
            hud = READ_IF_EXISTS(pSettings, r_string, "hand_clock_visuals", key.c_str(), nullptr);
            if (hud && *hud && pSettings->section_exist(hud))
                return hud;
        }
    }
    return READ_IF_EXISTS(pSettings, r_string, "hud_extensions", "hand_clock_hud", nullptr);
}
} // namespace

bool CHandClock::Inspect(CActor& actor) const {
    if (!m_lane || !IsGameTypeSingle() || !actor.g_Alive() || actor.Holder() ||
        !actor.HUDview() || actor.IsZoomAimingMode() || !g_player_hud ||
        !CurrentGameUI() || !CurrentGameUI()->GameIndicatorsShown() ||
        (actor.MovingState() & (mcJump | mcFall | mcLanding | mcLanding2 | mcClimb | mcSprint)))
        return false;

    CItemUseController* controller = actor.GetItemUseController();
    if (!controller || controller->IsBusy() || controller->HasWeaponHudAction())
        return false;

    CInventory& inventory = actor.inventory();
    const u16 slot = inventory.GetActiveSlot();
    if (slot != inventory.GetNextActiveSlot())
        return false;
    if (PIItem item = inventory.ActiveItem()) {
        if (slot != KNIFE_SLOT && slot != INV_SLOT_2 && slot != INV_SLOT_3 &&
            slot != EXTRA_PISTOL_SLOT)
            return false;
        CWeapon* weapon = item->cast_weapon();
        if (!weapon || weapon->IsPending() || weapon->IsZoomed() ||
            weapon->GetState() != CWeapon::eIdle || weapon->GetNextState() != CWeapon::eIdle)
            return false;
    }

    // The controller validates the motion before holstering and restores
    // the previous item, camera and UI when the one-shot ends.
    LPCSTR hud = inspection_section();
    return hud && *hud && pSettings->section_exist(hud) && controller->StartHudAnimationOnce(hud);
}
