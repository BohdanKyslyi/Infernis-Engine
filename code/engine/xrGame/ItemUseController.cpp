////////////////////////////////////////////////////////////////////////////
//	Module 		: ItemUseController.cpp
//	Created 	: 23.08.2026
//  Modified 	: 06.09.2026
//	Author		: Bohdan «Infernis» Kyslyi
//	Description : Item use controller
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "ItemUseController.h"

#include "Actor.h"
#include "ActorCondition.h"
#include "Actor_Flags.h"
#include "CustomMonster.h"
#include "Weapon.h"
#include "WeaponKnife.h"
#include "Grenade.h"
#include "Torch.h"
#include "HudItem.h"
#include "player_hud.h"
#include "inventory.h"
#include "level.h"
#include "game_cl_base.h"
#include "../xrEngine/Render.h"

#include "CustomDetector.h"
#include "CustomOutfit.h"
#include "UIGameCustom.h"
#include "ui/UIActorMenu.h"
#include "ActorEffector.h"
#include "PostprocessAnimator.h"
#include "ParticlesObject.h"

#include "../xrPhysics/ElevatorState.h"
#include "eatable_item.h"
#include "RepairKit.h"
#include "ai_space.h"
#include "script_engine.h"
#include <luabind/functor.hpp>
#include <algorithm>
#include <cmath>

static bool ConsumableAnimationsEnabled() {
    static bool initialized = false;
    static bool enabled = true;

    if (!initialized) {
        initialized = true;

        if (pSettings->section_exist("items_animations") &&
            pSettings->line_exist("items_animations", "enable_consumables_animations")) {
            enabled = !!pSettings->r_bool("items_animations", "enable_consumables_animations");
        }

        Msg("* Consumable animations: [%s]", enabled ? "enabled" : "disabled");
    }

    return enabled;
}

static bool MutantLootAnimationsEnabled() {
    static bool initialized = false;
    static bool enabled = false;

    if (!initialized) {
        initialized = true;

        if (pSettings->section_exist("items_animations") &&
            pSettings->line_exist("items_animations", "enable_mutant_looting_animations")) {
            enabled =
                !!pSettings->r_bool("items_animations", "enable_mutant_looting_animations");
        }

        Msg("* Mutant loot animations: [%s]", enabled ? "enabled" : "disabled");
    }

    return enabled;
}

static bool PickupAnimationsEnabled() {
    static bool initialized = false;
    static bool enabled = true;

    if (!initialized) {
        initialized = true;

        if (pSettings->section_exist("items_animations") &&
            pSettings->line_exist("items_animations", "enable_pickup_animations")) {
            enabled = !!pSettings->r_bool("items_animations", "enable_pickup_animations");
        }

        Msg("* Pickup animations: [%s]", enabled ? "enabled" : "disabled");
    }

    return enabled;
}

static bool RainWipingEnabled() {
    if (!pSettings->section_exist("items_animations") ||
        !pSettings->line_exist("items_animations", "enable_raindrops_wiping")) {
        return true;
    }

    return !!pSettings->r_bool("items_animations", "enable_raindrops_wiping");
}

static bool EquipmentToggleAnimationsEnabled(bool night_vision) {
    if (!pSettings->section_exist("items_animations"))
        return true;

    LPCSTR line = night_vision ? "enable_night_vision_animation"
                               : "enable_headlamp_animation";
    return !pSettings->line_exist("items_animations", line) ||
        !!pSettings->r_bool("items_animations", line);
}

static bool ResolveEquipmentToggleHud(bool night_vision, bool switch_on,
                                      shared_str& hud_section) {
    if (!g_player_hud || !pSettings->section_exist("items_animations"))
        return false;

    LPCSTR state_line = NULL;
    LPCSTR common_line = NULL;
    if (night_vision) {
        state_line = switch_on ? "night_vision_on_hud" : "night_vision_off_hud";
        common_line = "night_vision_hud";
    } else {
        state_line = switch_on ? "headlamp_on_hud" : "headlamp_off_hud";
        common_line = "headlamp_hud";
    }

    LPCSTR line = pSettings->line_exist("items_animations", state_line)
        ? state_line : common_line;
    if (!pSettings->line_exist("items_animations", line))
        return false;

    LPCSTR configured_huds = pSettings->r_string("items_animations", line);
    if (!configured_huds || !configured_huds[0] || !xr_strcmp(configured_huds, "none"))
        return false;

    xr_vector<shared_str> valid_huds;
    const u32 hud_count = _GetItemCount(configured_huds);
    for (u32 index = 0; index < hud_count; ++index) {
        string256 candidate;
        _GetItem(configured_huds, index, candidate);
        if (!candidate[0] || !xr_strcmp(candidate, "none") ||
            !pSettings->section_exist(candidate) ||
            !pSettings->line_exist(candidate, "anm_show")) {
            continue;
        }

        const shared_str candidate_section = candidate;
        if (g_player_hud->can_attach_controller_item(candidate_section))
            valid_huds.push_back(candidate_section);
    }

    if (valid_huds.empty())
        return false;

    hud_section = valid_huds[Random.randI(valid_huds.size())];
    return true;
}

static bool ResolveGunslingerEquipmentAnimator(bool night_vision, bool switch_on,
                                               shared_str& item_section, shared_str& hud_section) {
    if (!g_player_hud || !pSettings->section_exist("gunslinger_base"))
        return false;

    const LPCSTR key = night_vision ? (switch_on ? "nv_enable_animator" : "nv_disable_animator")
                                    : (switch_on ? "headlamp_enable_animator" : "headlamp_disable_animator");
    const LPCSTR item = READ_IF_EXISTS(pSettings, r_string, "gunslinger_base", key, nullptr);
    if (!item || !item[0] || !pSettings->section_exist(item) ||
        !READ_IF_EXISTS(pSettings, r_bool, item, "action_animator", false))
        return false;

    const shared_str hud = READ_IF_EXISTS(pSettings, r_string, item, "hud", nullptr);
    if (!g_player_hud->can_attach_controller_item(hud, true))
        return false;

    item_section = item;
    hud_section = hud;
    return true;
}

static u32 EquipmentAnimationTime(LPCSTR section, LPCSTR key, u32 fallback) {
    const float seconds = READ_IF_EXISTS(pSettings, r_float, section, key, -1.f);
    return std::isfinite(seconds) && seconds >= 0.f
        ? u32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f) : fallback;
}

static bool MutantLootParticlesEnabled() {
    static bool initialized = false;
    static bool enabled = false;

    if (!initialized) {
        initialized = true;

        if (pSettings->section_exist("items_animations") &&
            pSettings->line_exist("items_animations", "enable_mutant_looting_particles")) {
            enabled =
                !!pSettings->r_bool("items_animations", "enable_mutant_looting_particles");
        }

        Msg("* Mutant loot particles: [%s]", enabled ? "enabled" : "disabled");
    }

    return enabled;
}

static u32 MutantLootParticleTiming() {
    if (!pSettings->section_exist("items_animations") ||
        !pSettings->line_exist("items_animations", "mutant_looting_particle_timing")) {
        return 0;
    }

    return pSettings->r_u32("items_animations", "mutant_looting_particle_timing");
}

static bool HudBlocksMovement(const shared_str& hud_section) {
    if (!hud_section.size() || !pSettings->section_exist(hud_section.c_str()))
        return false;

    if (pSettings->line_exist(hud_section.c_str(), "block_movement"))
        return !!pSettings->r_bool(hud_section.c_str(), "block_movement");

    // Compatibility alias used by some configs.
    return pSettings->line_exist(hud_section.c_str(), "block_move") &&
           !!pSettings->r_bool(hud_section.c_str(), "block_move");
}

static bool TryResolveConsumableHud(LPCSTR config_section, LPCSTR hud_line,
                                    shared_str& hud_section, bool report_invalid) {
    if (!config_section || !config_section[0] ||
        !pSettings->section_exist(config_section) ||
        !pSettings->line_exist(config_section, hud_line)) {
        return false;
    }

    LPCSTR candidate = pSettings->r_string(config_section, hud_line);
    if (candidate && candidate[0] && xr_strcmp(candidate, "none") &&
        pSettings->section_exist(candidate) &&
        (pSettings->line_exist(candidate, "anm_show") ||
         pSettings->line_exist(candidate, "anm_use"))) {
        hud_section = candidate;
        return true;
    }

    if (report_invalid) {
        Msg("! ItemUse: invalid [%s]:[%s] HUD override [%s]; trying fallback",
            config_section, hud_line, candidate && candidate[0] ? candidate : "<empty>");
    }

    return false;
}

CItemUseController::CItemUseController(CActor* actor)
    : m_actor(actor),
      m_item(NULL),
      m_start_time(0),
      m_action_time(0),
      m_animation_duration(0),
      m_active(false),
      m_effect_applied(false),
      m_controller_mode(eControllerModeNone),
      m_hud_animation_phase(eHudAnimationNone),
      m_hud_animation_hide_requested(false),
      m_hud_animation_allow_inventory(false),
      m_mutant_loot_target_id(u16(-1)),
      m_quick_knife_id(u16(-1)),
      m_pickup_target_id(u16(-1)),
      m_equipment_toggle_target_id(u16(-1)),
      m_equipment_toggle_night_vision(false),
      m_equipment_toggle_state(false),
      m_left_hand_detector_id(u16(-1)),
      m_restore_left_hand_detector(false),
      m_mutant_loot_particle_time(0),
      m_mutant_loot_particle_enabled(false),
      m_mutant_loot_particle_started(false),
      m_queued_consumable_id(u16(-1)),
      m_deferred_hud_animation_section(NULL),
      m_queued_hud_animation_section(NULL),
      m_outfit_hud_refresh_pending(false),
      m_block_movement(false),
      m_disable_ui(false),
      m_ui_hidden(false),
      m_prev_game_indicators_shown(false),
      m_prev_crosshair_shown(false),
      m_ppe_effect_timer(0),
      m_controller_animation_start_time(0),
      m_ppe_effect_started(false),
      m_waiting_for_weapon_hide(false),
      m_actor_locked(false),
      m_weapon_hide_locked(false),
      m_prev_inventory_disabled(false),

      m_trash_count(0), m_trash_spawned(false),

      m_anim_sound_loaded(false),
      m_camera_effector_started(false),
      m_use_particles_start_time(0),
      m_use_particles_stop_time(u32(-1)),
      m_use_particles(NULL),
      m_use_particles_started(false) {
    m_use_particles_offset.set(0.f, 0.f, 0.f);
    m_use_particles_orientation.set(0.f, 0.f, 0.f);
}

CItemUseController::~CItemUseController()
{
    Cancel();
}

bool CItemUseController::HasWeaponHudAction() const {
    if (!m_actor)
        return false;

    const CInventory& inventory = m_actor->inventory();
    const auto* weapon = smart_cast<const CWeapon*>(inventory.ActiveItem());
    if (weapon && weapon->IsHudActionLocked())
        return true;

    if (inventory.GetActiveSlot() != GRENADE_SLOT && inventory.GetNextActiveSlot() != GRENADE_SLOT)
        return false;

    const auto* grenade = smart_cast<const CGrenade*>(inventory.ItemFromSlot(GRENADE_SLOT));
    return grenade && grenade->IsQuickThrowActive();
}

bool CItemUseController::Start(CInventoryItem* item) {
    if (!item || m_active || HasWeaponHudAction())
        return false;

    shared_str item_section;
    shared_str use_section;
    shared_str state_section;
    shared_str hud_section;

    // Returning false tells CInventory::Eat() to use the normal immediate
    // ApplyEat() path, preserving non-animated consumables.
    if (!ResolveConsumableAnimation(item, item_section, use_section, state_section,
                                    hud_section)) {
        return false;
    }

    m_item = item;
    m_item_section = item_section;
    m_use_section = use_section;
    m_state_section = state_section;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();

    m_trash_section = NULL;
    m_trash_count = 0;
    m_trash_spawned = false;

    CEatableItem* eatable = smart_cast<CEatableItem*>(item);

    //
    // Cache physical waste for THIS exact portion/state.
    //
    if (eatable && eatable->HasTrash()) {
        m_trash_section = eatable->TrashObject();

        m_trash_count = eatable->TrashCount();
    }

    LoadUseParticles();

    if (eatable) {
        Msg("* ItemUse portion: [%d/%d], use index [%d], state [%s]", eatable->PortionsNum(),
            eatable->TotalPortions(), eatable->PortionIndex(),
            eatable->PortionStateSection().size() ? eatable->PortionStateSection().c_str()
                                                  : "default");
    }

    m_action_time = ResolveConsumableActionTime();

    if (!g_player_hud) {
        Reset();
        return false;
    }

    //
    // ВАЖЛИВО:
    // consumable HUD тут більше НЕ запускаємо.
    // Спочатку починаємо штатне ховання зброї.
    //
    m_active = true;
    m_effect_applied = false;
    m_controller_mode = eControllerModeConsumable;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_waiting_for_weapon_hide = true;

    m_start_time = 0;
    m_animation_duration = 0;

    LockActor();

    if (!m_actor_locked) {
        Reset();
        return false;
    }

    Msg("* ItemUse waiting for weapon hide: [%s]", m_item_section.c_str());

    return true;
}

bool CItemUseController::StartMutantLoot(CCustomMonster* monster) {
    if (!monster || !m_actor || !monster->CanMutantLoot(m_actor))
        return false;

    // A configured corpse must never fall through into Lua/corpse inventory
    // handling while another controller transition is still settling.
    if (IsBusy() || HasWeaponHudAction())
        return true;

    shared_str hud_section;
    bool use_animation = MutantLootAnimationsEnabled();

    if (use_animation) {
        if (!pSettings->section_exist("items_animations") ||
            !pSettings->line_exist("items_animations", "mutant_looting_hud")) {
            Msg("! MutantLoot: [items_animations] has no [mutant_looting_hud]; using "
                "immediate fallback");
            use_animation = false;
        } else {
            LPCSTR configured_hud =
                pSettings->r_string("items_animations", "mutant_looting_hud");

            if (!configured_hud || !configured_hud[0] || !xr_strcmp(configured_hud, "none")) {
                Msg("! MutantLoot: [mutant_looting_hud] is empty; using immediate fallback");
                use_animation = false;
            } else {
                hud_section = configured_hud;
            }
        }
    }

    if (use_animation &&
        (!pSettings->section_exist(hud_section.c_str()) ||
         !pSettings->line_exist(hud_section.c_str(), "anm_show") || !g_player_hud ||
         !g_player_hud->can_attach_controller_item(hud_section))) {
        Msg("! MutantLoot: HUD [%s] is missing or invalid; using immediate fallback",
            hud_section.c_str());
        use_animation = false;
    }

    if (!use_animation)
        return CompleteMutantLootImmediately(monster);

    if (!monster->BeginMutantLoot(m_actor))
        return false;

    m_item = NULL;
    m_item_section = monster->cNameSect();
    m_use_section = NULL;
    m_state_section = NULL;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();

    m_start_time = 0;
    if (pSettings->line_exist(hud_section.c_str(), "action_timing"))
        m_action_time = pSettings->r_u32(hud_section.c_str(), "action_timing");
    else if (pSettings->line_exist(hud_section.c_str(), "timing"))
        m_action_time = pSettings->r_u32(hud_section.c_str(), "timing");
    else if (pSettings->line_exist(hud_section.c_str(), "mark_anm_show")) {
        const float seconds = pSettings->r_float(hud_section.c_str(), "mark_anm_show");
        m_action_time = std::isfinite(seconds) ? u32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f)
                                              : u32(-1);
    } else
        m_action_time = u32(-1);
    m_animation_duration = 0;

    m_active = true;
    m_effect_applied = false;
    m_controller_mode = eControllerModeMutantLoot;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_animation_allow_inventory = false;
    m_mutant_loot_target_id = monster->ID();
    m_mutant_loot_particle_time = MutantLootParticleTiming();
    m_mutant_loot_particle_enabled = MutantLootParticlesEnabled();
    m_mutant_loot_particle_started = false;
    m_waiting_for_weapon_hide = true;

    LockActor();

    if (!m_actor_locked) {
        ReleaseMutantLootReservation();
        Reset();
        return CompleteMutantLootImmediately(monster);
    }

    Msg("* MutantLoot: HUD animation waiting for weapon hide, corpse [%u][%s], HUD [%s]",
        (u32)monster->ID(), monster->cNameSect().c_str(), m_hud_section.c_str());
    return true;
}

bool CItemUseController::StartQuickKnife(CWeaponKnife* knife) {
    if (!knife || !m_actor || IsBusy() || HasWeaponHudAction() || !g_player_hud)
        return false;

    LPCSTR configured_hud = "quick_kick_animator_hud";
    if (pSettings->section_exist("items_animations")) {
        if (!READ_IF_EXISTS(pSettings, r_bool, "items_animations", "enable_quick_kick", true))
            return false;
        if (pSettings->line_exist("items_animations", "quick_kick_hud"))
            configured_hud = pSettings->r_string("items_animations", "quick_kick_hud");
        else if (pSettings->line_exist("items_animations", "quick_knife_hud"))
            configured_hud = pSettings->r_string("items_animations", "quick_knife_hud");
    }
    if (!configured_hud || !configured_hud[0] || !xr_strcmp(configured_hud, "none"))
        return false;

    shared_str hud_section = configured_hud;
    if (!pSettings->section_exist(hud_section.c_str()) ||
        !pSettings->line_exist(hud_section.c_str(), "anm_show") ||
        !g_player_hud->can_attach_controller_item(hud_section))
        return false;

    m_item = NULL;
    m_item_section = knife->cNameSect();
    m_use_section = NULL;
    m_state_section = NULL;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();
    if (pSettings->line_exist(hud_section.c_str(), "action_timing"))
        m_action_time = pSettings->r_u32(hud_section.c_str(), "action_timing");
    else if (pSettings->line_exist(hud_section.c_str(), "timing"))
        m_action_time = pSettings->r_u32(hud_section.c_str(), "timing");
    else
        m_action_time = u32(-1);

    m_start_time = 0;
    m_animation_duration = 0;
    m_active = true;
    m_effect_applied = false;
    m_controller_mode = eControllerModeQuickKnife;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_animation_allow_inventory = false;
    m_quick_knife_id = knife->ID();
    m_waiting_for_weapon_hide = true;
    LockActor();
    if (!m_actor_locked) {
        Reset();
        return false;
    }
    return true;
}

bool CItemUseController::StartPickup(CInventoryItem* item) {
    if (!item || !m_actor || IsBusy() || HasWeaponHudAction() || !g_player_hud ||
        !PickupAnimationsEnabled() || !pSettings->section_exist("items_animations")) {
        return false;
    }

    const shared_str item_section = item->object().cNameSect();
    LPCSTR pickup_config_section = item_section.c_str();
    if (!pSettings->line_exist(pickup_config_section, "pickup_hud"))
        pickup_config_section = "items_animations";

    if (!pSettings->line_exist(pickup_config_section, "pickup_hud"))
        return false;

    LPCSTR configured_huds = pSettings->r_string(pickup_config_section, "pickup_hud");
    if (!configured_huds || !configured_huds[0] || !xr_strcmp(configured_huds, "none"))
        return false;

    xr_vector<shared_str> valid_huds;
    const u32 hud_count = _GetItemCount(configured_huds);
    for (u32 index = 0; index < hud_count; ++index) {
        string256 candidate;
        _GetItem(configured_huds, index, candidate);

        if (!candidate[0] || !xr_strcmp(candidate, "none") ||
            !pSettings->section_exist(candidate) ||
            !pSettings->line_exist(candidate, "anm_show")) {
            continue;
        }

        const shared_str candidate_section = candidate;
        if (g_player_hud->can_attach_controller_item(candidate_section))
            valid_huds.push_back(candidate_section);
    }

    if (valid_huds.empty())
        return false;

    const shared_str hud_section = valid_huds[Random.randI(valid_huds.size())];

    // Do not replace a weapon transition with a partial-hand motion. Normal
    // pickup remains available through the caller's immediate fallback.
    CHudItem* active_hud_item = NULL;
    CInventoryItem* active_item = m_actor->inventory().ActiveItem();
    if (active_item)
        active_hud_item = active_item->cast_hud_item();
    if (active_hud_item && active_hud_item->IsPending())
        return false;

    m_item = NULL;
    m_item_section = item_section;
    m_use_section = NULL;
    m_state_section = NULL;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();

    m_start_time = 0;
    m_action_time = pSettings->line_exist(hud_section.c_str(), "action_timing")
        ? pSettings->r_u32(hud_section.c_str(), "action_timing")
        : u32(-1);
    m_animation_duration = 0;
    m_active = true;
    m_effect_applied = false;
    m_controller_mode = eControllerModePickup;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_animation_allow_inventory = false;
    m_pickup_target_id = item->object().ID();
    m_waiting_for_weapon_hide = true;

    PrepareLeftHandDetector();

    // Pickup owns the controls and the left hand, but never holsters slot 0.
    LockActor(false);
    if (!m_actor_locked) {
        Reset();
        return false;
    }

    Msg("* Pickup: waiting for left hand, item [%u][%s], HUD [%s] from [%s], detector [%s]",
        (u32)m_pickup_target_id, m_item_section.c_str(), m_hud_section.c_str(),
        pickup_config_section,
        m_restore_left_hand_detector ? "hide/restore" : "none");
    return true;
}

bool CItemUseController::StartRainWipe() {
    if (!m_actor || IsBusy() || HasWeaponHudAction() || !RainWipingEnabled() || !::Render ||
        ::Render->GetRainDropsFactor() <= EPS_L) {
        return false;
    }

    CInventoryItem* active_item = m_actor->inventory().ActiveItem();
    CWeapon* active_weapon = smart_cast<CWeapon*>(active_item);
    CHudItem* active_hud_item = active_item ? active_item->cast_hud_item() : NULL;
    if ((active_weapon && active_weapon->IsZoomed()) ||
        (active_hud_item && active_hud_item->IsPending())) {
        return false;
    }

    shared_str hud_section;
    bool use_animation = g_player_hud && pSettings->section_exist("items_animations") &&
        pSettings->line_exist("items_animations", "raindrops_wiping_hud");

    if (use_animation) {
        LPCSTR configured_hud =
            pSettings->r_string("items_animations", "raindrops_wiping_hud");
        if (!configured_hud || !configured_hud[0] || !xr_strcmp(configured_hud, "none")) {
            use_animation = false;
        } else {
            hud_section = configured_hud;
            use_animation = pSettings->section_exist(hud_section.c_str()) &&
                pSettings->line_exist(hud_section.c_str(), "anm_show") &&
                g_player_hud->can_attach_controller_item(hud_section);
        }
    }

    // The renderer action remains usable before the optional hand motion is
    // exported or when a mod deliberately sets the HUD entry to "none".
    if (!use_animation) {
        ::Render->ResetRainDrops();
        Msg("* RainWipe: raindrops cleared without HUD animation");
        return true;
    }

    m_item = NULL;
    m_item_section = NULL;
    m_use_section = NULL;
    m_state_section = NULL;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();

    m_start_time = 0;
    m_action_time = pSettings->line_exist(hud_section.c_str(), "action_timing")
        ? pSettings->r_u32(hud_section.c_str(), "action_timing")
        : u32(-1);
    m_animation_duration = 0;
    m_active = true;
    m_effect_applied = false;
    m_controller_mode = eControllerModeRainWipe;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_animation_allow_inventory = false;
    m_waiting_for_weapon_hide = true;

    PrepareLeftHandDetector();

    // The controller blocks weapon input but keeps slot 0 on screen.
    LockActor(false);
    if (!m_actor_locked) {
        Reset();
        return false;
    }

    Msg("* RainWipe: waiting for left hand, HUD [%s], detector [%s]",
        m_hud_section.c_str(),
        m_restore_left_hand_detector ? "hide/restore" : "none");
    return true;
}

bool CItemUseController::StartEquipmentToggle(CTorch* torch, bool night_vision) {
    if (!torch || !m_actor || !m_actor->HUDview() || !EquipmentToggleAnimationsEnabled(night_vision))
        return false;

    const bool switch_on = night_vision ? !torch->GetNightVisionStatus()
                                        : !torch->torch_active();
    CInventoryItem* active_item = m_actor->inventory().ActiveItem();
    auto* active_weapon = smart_cast<CWeapon*>(active_item);
    const shared_str weapon_motion = active_weapon ?
        active_weapon->EquipmentToggleMotion(night_vision, switch_on) : shared_str();

    shared_str animator_section, hud_section;
    const bool donor_item = !active_item &&
        ResolveGunslingerEquipmentAnimator(night_vision, switch_on, animator_section, hud_section);
    if (weapon_motion.size())
        hud_section = active_weapon->HudSection();
    else if (!donor_item && !ResolveEquipmentToggleHud(night_vision, switch_on, hud_section))
        return false;

    const auto* active_hud_item = active_item ? active_item->cast_hud_item() : nullptr;
    // Consume the press while the hands are busy so the toggle stays synchronized with its HUD.
    if (IsBusy() || HasWeaponHudAction() || (active_weapon && active_weapon->IsZoomed()) ||
        (active_hud_item && (active_hud_item->IsPending() ||
            active_hud_item->GetState() != active_hud_item->GetNextState()))) {
        return true;
    }

    m_item = NULL;
    m_item_section = torch->cNameSect();
    m_use_section = animator_section;
    m_state_section = NULL;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();

    m_start_time = 0;
    m_action_time = pSettings->line_exist(hud_section.c_str(), "action_timing")
        ? pSettings->r_u32(hud_section.c_str(), "action_timing")
        : u32(-1);
    m_animation_duration = 0;
    m_active = true;
    m_effect_applied = false;
    m_controller_mode = eControllerModeEquipmentToggle;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_animation_allow_inventory = false;
    m_equipment_toggle_target_id = torch->ID();
    m_equipment_toggle_weapon_id = weapon_motion.size() ? active_weapon->ID() : u16(-1);
    m_equipment_toggle_weapon_motion = weapon_motion;
    m_equipment_toggle_donor_item = donor_item;
    if (donor_item)
        m_action_time = EquipmentAnimationTime(hud_section.c_str(), "mark_anm_show", m_action_time);
    m_equipment_toggle_night_vision = night_vision;
    m_equipment_toggle_state = switch_on;
    m_waiting_for_weapon_hide = true;

    PrepareLeftHandDetector();
    LockActor(false);
    if (!m_actor_locked) {
        Reset();
        return false;
    }

    Msg("* EquipmentToggle: waiting for left hand, target [%u][%s], state [%s], HUD [%s]",
        (u32)m_equipment_toggle_target_id,
        night_vision ? "night_vision" : "headlamp",
        switch_on ? "on" : "off", m_hud_section.c_str());
    return true;
}

bool CItemUseController::ResolveConsumableAnimation(CInventoryItem* item,
                                                    shared_str& item_section,
                                                    shared_str& use_section,
                                                    shared_str& state_section,
                                                    shared_str& hud_section) const {
    if (!item || !ConsumableAnimationsEnabled())
        return false;

    item_section = item->object().cNameSect();
    use_section = NULL;
    state_section = NULL;
    hud_section = NULL;

    // Advanced X-Ray / Gunslinger-compatible consumable declaration:
    // has_anim = true
    // hud_section = hud_complect
    // The HUD itself commonly uses anm_use/snd_using/anim_timing aliases.
    if (pSettings->line_exist(item_section.c_str(), "hud_section")) {
        if (pSettings->line_exist(item_section.c_str(), "has_anim") &&
            !pSettings->r_bool(item_section.c_str(), "has_anim")) {
            return false;
        }

        use_section = item_section;
        LPCSTR hud_line = UsesExoItemAnimations() &&
                                 pSettings->line_exist(item_section.c_str(), "hud_section_exo")
            ? "hud_section_exo"
            : "hud_section";

        return TryResolveConsumableHud(item_section.c_str(), hud_line, hud_section, true);
    }

    // 1. The physical item points to its use-section.
    if (!pSettings->line_exist(item_section, "hud"))
        return false;

    use_section = pSettings->r_string(item_section, "hud");

    if (!pSettings->section_exist(use_section) ||
        !pSettings->line_exist(use_section, "timing")) {
        return false;
    }

    // 2. Exoskeleton HUD overrides are optional and never disable the normal
    // animation. The most specific section wins: portion state, physical
    // item, then common use-section.
    CEatableItem* eatable = smart_cast<CEatableItem*>(item);

    if (eatable)
        state_section = eatable->PortionStateSection();

    if (UsesExoItemAnimations()) {
        if ((state_section.size() &&
             TryResolveConsumableHud(state_section.c_str(), "hud_exo", hud_section, true)) ||
            TryResolveConsumableHud(item_section.c_str(), "hud_exo", hud_section, true) ||
            TryResolveConsumableHud(use_section.c_str(), "hud_exo", hud_section, true)) {
            Msg("* ItemUse: exoskeleton HUD [%s] selected for [%s]",
                hud_section.c_str(), item_section.c_str());
            return true;
        }
    }

    // 3. A portion-specific normal HUD has priority over the common one.
    if (state_section.size() &&
        TryResolveConsumableHud(state_section.c_str(), "hud", hud_section, false))
        return true;

    return TryResolveConsumableHud(use_section.c_str(), "hud", hud_section, false);
}

bool CItemUseController::UsesExoItemAnimations() const {
    if (!m_actor)
        return false;

    const CCustomOutfit* outfit = m_actor->GetOutfit();
    return outfit && outfit->UseExoItemAnimations();
}

u32 CItemUseController::ResolveConsumableActionTime() const {
    if (m_hud_section.size() && pSettings->section_exist(m_hud_section.c_str())) {
        if (pSettings->line_exist(m_hud_section.c_str(), "action_timing"))
            return pSettings->r_u32(m_hud_section.c_str(), "action_timing");
        if (pSettings->line_exist(m_hud_section.c_str(), "timing"))
            return pSettings->r_u32(m_hud_section.c_str(), "timing");
        if (pSettings->line_exist(m_hud_section.c_str(), "anim_timing"))
            return pSettings->r_u32(m_hud_section.c_str(), "anim_timing");
    }

    if (UsesExoItemAnimations()) {
        const shared_str* sections[] = {&m_state_section, &m_item_section, &m_use_section};
        LPCSTR lines[] = {"timing_exo", "item_used_timing_exo"};

        for (u32 section_index = 0;
             section_index < sizeof(sections) / sizeof(sections[0]); ++section_index) {
            for (u32 line_index = 0; line_index < sizeof(lines) / sizeof(lines[0]); ++line_index) {
                const shared_str& section = *sections[section_index];
                if (section.size() && pSettings->section_exist(section.c_str()) &&
                    pSettings->line_exist(section.c_str(), lines[line_index])) {
                    return pSettings->r_u32(section.c_str(), lines[line_index]);
                }
            }
        }
    }

    if (m_use_section.size() && pSettings->section_exist(m_use_section.c_str())) {
        if (pSettings->line_exist(m_use_section.c_str(), "timing"))
            return pSettings->r_u32(m_use_section.c_str(), "timing");
        if (pSettings->line_exist(m_use_section.c_str(), "item_used_timing"))
            return pSettings->r_u32(m_use_section.c_str(), "item_used_timing");
    }

    // No explicit timing means "apply at the animation end". BeginAnimation
    // clamps this sentinel to the real motion duration.
    return u32(-1);
}

bool CItemUseController::StartHudAnimation(const shared_str& hud_section,
                                           bool allow_inventory) {
    return StartHudAnimationInternal(hud_section, allow_inventory, false);
}

bool CItemUseController::StartHudAnimationOnce(const shared_str& hud_section) {
    return StartHudAnimationInternal(hud_section, false, true);
}

bool CItemUseController::StartSelfExtinguish() {
    if (!m_actor || !m_actor->g_Alive() || !OnServer() || GodMode() ||
        Level().CurrentControlEntity() != m_actor || !m_actor->HUDview() ||
        !m_actor->conditions().IsBurning())
        return false;

    const LPCSTR animator = READ_IF_EXISTS(pSettings, r_string, "gunslinger_base", "burn_animator", nullptr);
    if (!animator || !animator[0])
        return false;

    // Keep the LTX rate in units per millisecond and convert it for Update's seconds.
    const float rate = READ_IF_EXISTS(pSettings, r_float, animator, "burn_restore", 0.f) * 1000.f;
    const shared_str hud = READ_IF_EXISTS(pSettings, r_string, animator, "hud", nullptr);
    if (!std::isfinite(rate) || rate <= 0.f || !StartHudAnimationInternal(hud, false, true, true))
        return false;

    m_burn_restore_rate = rate;
    const LPCSTR flame = READ_IF_EXISTS(pSettings, r_string, animator, "flame_particles", nullptr);
    if (!flame || !flame[0] || !xr_strcmp(flame, "none"))
        return true;

    if (!::Render->model_HasParticles(flame)) {
        Msg("! ItemUse: self-extinguish particle [%s] not found", flame);
        return true;
    }

    const LPCSTR fire_bone = READ_IF_EXISTS(pSettings, r_string, hud.c_str(), "fire_bone", nullptr);
    if (fire_bone && fire_bone[0] && pSettings->line_exist(hud.c_str(), "fire_point")) {
        m_use_particles_name = flame;
        m_use_particles_bone = fire_bone;
        m_use_particles_offset = pSettings->r_fvector3(hud.c_str(), "fire_point");
    }
    return true;
}

bool CItemUseController::IsSelfExtinguishing() const {
    return m_burn_restore_rate > 0.f && m_hud_animation_phase == eHudAnimationShow;
}

bool CItemUseController::IsHealing() const {
    if (!m_active || m_controller_mode != eControllerModeConsumable || m_waiting_for_weapon_hide ||
        m_effect_applied || !m_item_section.size())
        return false;

    const auto& section = m_item_section;
    return READ_IF_EXISTS(pSettings, r_float, section, "eat_health", 0.f) > 0.f ||
        READ_IF_EXISTS(pSettings, r_float, section, "wounds_heal_perc", 0.f) > 0.f ||
        READ_IF_EXISTS(pSettings, r_float, section, "boost_health_restore", 0.f) > 0.f ||
        READ_IF_EXISTS(pSettings, r_float, section, "boost_bleeding_restore", 0.f) > 0.f;
}

bool CItemUseController::StartMonsterHitReaction(LPCSTR animation_group) {
    if (READ_IF_EXISTS(pSettings, r_bool, "gunslinger_base", "disable_planned_kicks", false))
        return false;

    const u32 count = READ_IF_EXISTS(pSettings, r_u32, animation_group, "count", 0);
    if (!count) {
        Msg("! ItemUse: missing monster reaction animators for [%s]", animation_group);
        return false;
    }

    const u32 first = Random.randI(count);
    for (u32 offset = 0; offset < count; ++offset) {
        string32 key;
        xr_sprintf(key, "animator_%u", (first + offset) % count);
        const LPCSTR section = READ_IF_EXISTS(pSettings, r_string, animation_group, key, nullptr);
        if (!section || !section[0])
            continue;

        const shared_str hud = READ_IF_EXISTS(pSettings, r_string, section, "hud", nullptr);
        if (hud.size() && StartHudAnimationInternal(hud, false, true, true))
            return true;
    }

    Msg("! ItemUse: no playable monster reaction HUD for [%s]", animation_group);
    return false;
}

bool CItemUseController::StartHudAnimationInternal(const shared_str& hud_section,
                                                   bool allow_inventory,
                                                   bool one_shot, bool show_only) {
    if (IsBusy() || HasWeaponHudAction() || !m_actor || !g_player_hud || !hud_section.size())
        return false;

    if (!pSettings->section_exist(hud_section.c_str())) {
        Msg("! ItemUse: HUD animation section [%s] does not exist", hud_section.c_str());
        return false;
    }

    // anm_show remains the entry motion for old consumables, persistent HUD
    // sequences and one-shot dressing animations. Only persistent sequences
    // can continue into optional anm_idle and anm_hide motions.
    if (!pSettings->line_exist(hud_section.c_str(), "anm_show")) {
        Msg("! ItemUse: HUD animation section [%s] has no [anm_show]", hud_section.c_str());
        return false;
    }

    // Validate the resolved hand motion before hiding the inventory or weapon.
    // player_hud's regular HUD loader asserts on a missing motion, while an
    // optional controller animation must safely fall back to normal gameplay.
    if (!g_player_hud->can_attach_controller_item(hud_section, show_only)) {
        Msg("! ItemUse: HUD animation section [%s] has an invalid item visual or unavailable "
            "motion; check HUD fields, [hands_animations_path] and OMF files",
            hud_section.c_str());
        return false;
    }

    m_item = NULL;
    m_item_section = NULL;
    m_use_section = NULL;
    m_state_section = NULL;
    m_hud_section = hud_section;
    LoadStopFunction();
    LoadControllerEffects();

    m_start_time = 0;
    m_action_time = 0;
    m_animation_duration = 0;

    m_active = true;
    m_effect_applied = false;
    m_controller_mode = one_shot ? eControllerModeHudAnimationOneShot
                                 : eControllerModeHudAnimation;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_blowout_played = false;
    m_hud_show_only = show_only;
    m_hud_animation_allow_inventory = allow_inventory;
    m_queued_consumable_id = u16(-1);
    m_queued_hud_animation_section = NULL;
    m_waiting_for_weapon_hide = true;

    LockActor();

    if (!m_actor_locked) {
        Reset();
        return false;
    }

    Msg("* ItemUse %s HUD animation waiting for weapon hide: [%s]",
        one_shot ? "one-shot" : "persistent", m_hud_section.c_str());

    return true;
}

void CItemUseController::RequestHudAnimationHide() {
    if (!m_active || m_controller_mode != eControllerModeHudAnimation)
        return;

    m_hud_animation_hide_requested = true;

    // Nothing has reached the screen yet, so there is no hide animation to
    // play. This also releases all locks immediately.
    if (m_waiting_for_weapon_hide) {
        Cancel();
        return;
    }

    // A close request during show is queued, so show is never cut in half.
    if (m_hud_animation_phase == eHudAnimationIdle || m_hud_animation_phase == eHudAnimationBlowout)
        BeginHudAnimationHide();
}

bool CItemUseController::IsHudAnimationActive() const {
    return m_active && m_controller_mode == eControllerModeHudAnimation;
}

bool CItemUseController::IsHudAnimationIdle() const {
    return IsHudAnimationActive() &&
        (m_hud_animation_phase == eHudAnimationIdle || m_hud_animation_phase == eHudAnimationBlowout);
}

bool CItemUseController::CanUseConsumables() const {
    return CanQueueAfterHudHide();
}

bool CItemUseController::CanQueueAfterHudHide() const {
    return IsHudAnimationIdle() && m_hud_animation_allow_inventory &&
           m_queued_consumable_id == u16(-1) &&
           !m_deferred_hud_animation_section.size() &&
           !m_queued_hud_animation_section.size();
}

bool CItemUseController::TryQueueConsumable(CInventoryItem* item) {
    if (!item || !CanUseConsumables())
        return false;

    shared_str item_section;
    shared_str use_section;
    shared_str state_section;
    shared_str hud_section;

    // Non-animated consumables are intentionally not queued: CInventory::Eat()
    // will apply them immediately while the backpack remains in idle.
    if (!ResolveConsumableAnimation(item, item_section, use_section, state_section,
                                    hud_section)) {
        return false;
    }

    m_queued_consumable_id = item->object().ID();

    Msg("* ItemUse queued after HUD hide: [%s]", item_section.c_str());

    // Closing the actor menu also requests the backpack hide lifecycle. Keep a
    // direct request as a fallback for controller use outside CUIGameCustom.
    if (CurrentGameUI())
        CurrentGameUI()->HideActorMenu();

    RequestHudAnimationHide();
    return true;
}

bool CItemUseController::QueueHudAnimationOnce(const shared_str& hud_section,
                                               bool refresh_outfit_hud) {
    if (!hud_section.size() || m_deferred_hud_animation_section.size())
        return false;

    // Slot placement can happen inside CUIActorMenu::ToSlot(), before its
    // CUICellItem has been removed from the old drag-drop container. Starting
    // immediately would hide/rebuild that UI and leave ToSlot() with a stale
    // cell pointer. Keep the request until the controller's next frame update.
    if (m_active && !CanQueueAfterHudHide())
        return false;

    m_deferred_hud_animation_section = hud_section;

    if (refresh_outfit_hud)
        m_outfit_hud_refresh_pending = true;

    return true;
}

bool CItemUseController::DeferOutfitHudRefresh() {
    if (!m_actor || Level().CurrentViewEntity() != m_actor || !CurrentGameUI() ||
        !CurrentGameUI()->ActorMenu().IsShown() ||
        CurrentGameUI()->ActorMenu().GetMenuMode() != mmInventory ||
        !pSettings->section_exist("items_animations") ||
        !pSettings->line_exist("items_animations", "enable_dressing_animations") ||
        !pSettings->r_bool("items_animations", "enable_dressing_animations")) {
        return false;
    }

    m_outfit_hud_refresh_pending = true;
    return true;
}

void CItemUseController::ApplyPendingOutfitHudRefresh() {
    if (!m_outfit_hud_refresh_pending)
        return;

    m_outfit_hud_refresh_pending = false;

    if (!m_actor || Level().CurrentViewEntity() != m_actor || !g_player_hud)
        return;

    CCustomOutfit* outfit = m_actor->GetOutfit();

    if (outfit)
        outfit->ApplySkinModel(m_actor, true, true);
    else
        g_player_hud->load_default();

    Msg("* ItemUse: actor outfit HUD refreshed at animation transition");
}

bool CItemUseController::TryQueueHudAnimationOnce(const shared_str& hud_section) {
    if (!CanQueueAfterHudHide() || !hud_section.size())
        return false;

    if (!pSettings->section_exist(hud_section.c_str())) {
        Msg("! ItemUse: queued HUD animation section [%s] does not exist",
            hud_section.c_str());
        return false;
    }

    if (!pSettings->line_exist(hud_section.c_str(), "anm_show")) {
        Msg("! ItemUse: queued HUD animation section [%s] has no [anm_show]",
            hud_section.c_str());
        return false;
    }

    // An outfit dressing request is still using the old hands during backpack
    // hide. Validate its motion only after the pending outfit HUD is applied.
    if (!g_player_hud ||
        (!m_outfit_hud_refresh_pending &&
         !g_player_hud->can_attach_controller_item(hud_section))) {
        Msg("! ItemUse: queued HUD animation section [%s] has an invalid item visual or "
            "unavailable motion",
            hud_section.c_str());
        return false;
    }

    m_queued_hud_animation_section = hud_section;

    // A queued dressing HUD owns the whole transition, including the preceding
    // backpack hide. Preserve an existing persistent lock or enable the target
    // HUD's stronger movement policy immediately.
    if (HudBlocksMovement(hud_section)) {
        m_block_movement = true;

        if (m_actor)
            m_actor->StopAnyMove();
    }

    Msg("* ItemUse one-shot HUD queued after persistent HUD hide: [%s]",
        hud_section.c_str());

    if (CurrentGameUI())
        CurrentGameUI()->HideActorMenu();

    RequestHudAnimationHide();
    return true;
}

void CItemUseController::LockActor(bool hide_weapon)
{
    if (!m_actor || m_actor_locked)
        return;

    m_block_movement = HudBlocksMovement(m_hud_section);

    if (m_block_movement)
        m_actor->StopAnyMove();

    m_prev_inventory_disabled =
        m_actor->inventory_disabled();

    if (CurrentGameUI())
        CurrentGameUI()->HideActorMenu();

    ApplyUiVisibility();

    m_actor->set_inventory_disabled(true);

    //
    // From this moment the actor cannot attach to ladders.
    //
    LockActorLadder();

    m_weapon_hide_locked = hide_weapon;
    if (m_weapon_hide_locked)
        m_actor->SetWeaponHideState(INV_STATE_BLOCK_ALL, true);

    m_actor_locked = true;

    Msg("* ItemUse actor locked");
}

void CItemUseController::UnlockActor()
{
    if (!m_actor_locked) {
        RestoreUiVisibility();
        return;
    }

    if (m_actor)
    {
        if (m_weapon_hide_locked)
            m_actor->SetWeaponHideState(INV_STATE_BLOCK_ALL, false);

        m_actor->set_inventory_disabled(
            m_prev_inventory_disabled
        );
    }

    //
    // Always release our ladder lock.
    //
    UnlockActorLadder();

    RestoreUiVisibility();

    m_actor_locked = false;
    m_weapon_hide_locked = false;
    m_prev_inventory_disabled = false;

    Msg("* ItemUse actor unlocked");
}

bool CItemUseController::CanStartAnimation()
{
    if (!m_actor)
        return false;

    CInventory& inv = m_actor->inventory();

    //
    // Чекаємо завершення штатної hide-анімації.
    //
    if (inv.GetActiveSlot() != NO_ACTIVE_SLOT)
        return false;

    if (inv.GetNextActiveSlot() != NO_ACTIVE_SLOT)
        return false;

    //
    // Detector — окремий HUD item, тому active slot
    // сам по собі його не гарантує.
    //
    CCustomDetector* detector = smart_cast<CCustomDetector*>(inv.ItemFromSlot(DETECTOR_SLOT));

    if (detector && !detector->IsHidden()) {
        //
        // Повторний виклик безпечний.
        // Якщо detector ще showing/hiding —
        // наступного кадру перевіримо знову.
        //
        detector->HideDetector(true);
        return false;
    }

    return true;
}

void CItemUseController::PrepareLeftHandDetector() {
    m_left_hand_detector_id = u16(-1);
    m_restore_left_hand_detector = false;

    if (!m_actor)
        return;

    CCustomDetector* detector =
        smart_cast<CCustomDetector*>(m_actor->inventory().ItemFromSlot(DETECTOR_SLOT));
    if (detector && !detector->IsHidden()) {
        m_left_hand_detector_id = detector->ID();
        m_restore_left_hand_detector = true;
        detector->HideDetector(true);
    }
}

bool CItemUseController::CanStartLeftHandAnimation() {
    if (!m_actor)
        return false;

    if (!m_restore_left_hand_detector)
        return true;

    CInventoryItem* item = m_actor->inventory().get_object_by_id(m_left_hand_detector_id);
    CCustomDetector* detector = item ? smart_cast<CCustomDetector*>(item) : NULL;
    if (!detector || m_actor->inventory().ItemFromSlot(DETECTOR_SLOT) != detector) {
        m_restore_left_hand_detector = false;
        m_left_hand_detector_id = u16(-1);
        return true;
    }

    if (!detector->IsHidden()) {
        detector->HideDetector(true);
        return false;
    }

    return true;
}

void CItemUseController::BeginAnimation()
{
    if (!m_active)
        return;

    if (!m_actor || !g_player_hud) {
        Cancel();
        return;
    }

    shared_str pose_section;
    if (m_controller_mode == eControllerModeQuickKnife) {
        const auto* knife = smart_cast<const CWeaponKnife*>(
            m_actor->inventory().get_object_by_id(m_quick_knife_id));
        if (!knife || m_actor->inventory().ItemFromSlot(KNIFE_SLOT) != knife) {
            Cancel();
            return;
        }
        if (READ_IF_EXISTS(pSettings, r_bool, m_hud_section.c_str(), "quick_kick_use_knife_pose", true))
            pose_section = knife->HudSection();
    }

    if (m_equipment_toggle_weapon_motion.size()) {
        BeginWeaponEquipmentToggle();
        return;
    }

    // The original no-weapon animator owns slot 0 for its one-shot.
    if (m_equipment_toggle_donor_item &&
        (m_actor->inventory().ActiveItem() || g_player_hud->attached_item(0))) {
        Cancel();
        return;
    }

    if (!g_player_hud->attach_controller_item(m_hud_section, pose_section,
                                              m_hud_show_only || m_equipment_toggle_donor_item)) {
        Msg("! ItemUse: failed to attach HUD [%s]", m_hud_section.c_str());

        CCustomMonster* mutant =
            m_controller_mode == eControllerModeMutantLoot ? MutantLootTarget() : NULL;
        Cancel();

        if (mutant)
            CompleteMutantLootImmediately(mutant);

        return;
    }

    m_waiting_for_weapon_hide = false;
    m_controller_animation_start_time = Device.dwTimeGlobal;

    if (m_controller_mode == eControllerModePickup ||
        m_controller_mode == eControllerModeRainWipe ||
        m_controller_mode == eControllerModeEquipmentToggle) {
        shared_str played_motion_name;
        if (!PlayHudAnimationMotion("anm_show", eHudAnimationShow, FALSE,
                                    &played_motion_name)) {
            Cancel();
            return;
        }

        if (m_action_time == u32(-1) &&
            m_controller_mode == eControllerModeEquipmentToggle) {
            m_action_time = m_animation_duration / 2;
        } else if (m_action_time == u32(-1) || m_action_time > m_animation_duration) {
            m_action_time = m_animation_duration;
        }

        if (m_equipment_toggle_donor_item)
            PlayHudAnimationSound("snd_draw", m_use_section.c_str());
        else
            PlayHudAnimationSound("snd_show");
        StartCameraEffector(played_motion_name);
        UpdatePPEffect();

        if (m_controller_mode == eControllerModePickup) {
            Msg("* Pickup: left-hand animation started, item [%u], duration [%u], action [%u]",
                (u32)m_pickup_target_id, m_animation_duration, m_action_time);
        } else if (m_controller_mode == eControllerModeRainWipe) {
            Msg("* RainWipe: left-hand animation started, duration [%u], action [%u]",
                m_animation_duration, m_action_time);
        } else {
            Msg("* EquipmentToggle: left-hand animation started, target [%s], state [%s], "
                "duration [%u], action [%u]",
                m_equipment_toggle_night_vision ? "night_vision" : "headlamp",
                m_equipment_toggle_state ? "on" : "off",
                m_animation_duration, m_action_time);
        }
        return;
    }

    if (m_controller_mode == eControllerModeQuickKnife) {
        shared_str played_motion_name;
        if (!PlayHudAnimationMotion("anm_show", eHudAnimationShow, FALSE,
                                    &played_motion_name)) {
            Cancel();
            return;
        }
        if (m_action_time == u32(-1))
            m_action_time = m_animation_duration / 2;
        else if (m_action_time > m_animation_duration)
            m_action_time = m_animation_duration;
        PlayHudAnimationSound("snd_show");
        StartCameraEffector(played_motion_name);
        UpdatePPEffect();
        return;
    }

    if (m_controller_mode == eControllerModeMutantLoot) {
        shared_str played_motion_name;

        if (!PlayHudAnimationMotion("anm_show", eHudAnimationShow, FALSE,
                                    &played_motion_name)) {
            Msg("! MutantLoot: failed to play HUD animation [%s]; using immediate fallback",
                m_hud_section.c_str());

            CCustomMonster* mutant = MutantLootTarget();
            Cancel();

            if (mutant)
                CompleteMutantLootImmediately(mutant);

            return;
        }

        if (m_action_time == u32(-1) || m_action_time > m_animation_duration)
            m_action_time = m_animation_duration;

        if (m_mutant_loot_particle_time > m_animation_duration)
            m_mutant_loot_particle_time = m_animation_duration;

        PlayHudAnimationSound("snd_show");
        StartCameraEffector(played_motion_name);
        UpdatePPEffect();

        Msg("* MutantLoot: HUD animation started, corpse [%u], HUD [%s], duration [%u], "
            "effect [%u], particle [%s/%u], sound [%s], camera [%s]",
            (u32)m_mutant_loot_target_id, m_hud_section.c_str(), m_animation_duration,
            m_action_time, m_mutant_loot_particle_enabled ? "yes" : "no",
            m_mutant_loot_particle_time, m_anim_sound_loaded ? "yes" : "no",
            m_camera_effector_started ? "yes" : "no");
        return;
    }

    if (m_controller_mode == eControllerModeHudAnimation ||
        m_controller_mode == eControllerModeHudAnimationOneShot) {
        shared_str played_motion_name;

        if (!PlayHudAnimationMotion("anm_show", eHudAnimationShow, FALSE,
                                    &played_motion_name)) {
            Msg("! ItemUse: failed to play %s HUD show animation [%s]",
                m_controller_mode == eControllerModeHudAnimationOneShot ? "one-shot"
                                                                        : "persistent",
                m_hud_section.c_str());
            Cancel();
            return;
        }

        PlayHudAnimationSound("snd_show");
        if (IsSelfExtinguishing() && m_actor->conditions().IsBurning())
            StartUseParticles();
        StartCameraEffector(played_motion_name);
        UpdatePPEffect();

        Msg("* ItemUse %s HUD animation started: [%s], show duration [%u], sound [%s], "
            "camera [%s]",
            m_controller_mode == eControllerModeHudAnimationOneShot ? "one-shot"
                                                                    : "persistent",
            m_hud_section.c_str(), m_animation_duration,
            m_anim_sound_loaded ? "yes" : "no",
            m_camera_effector_started ? "yes" : "no");
        return;
    }

    LoadAnimSound();

    //
    // FALSE — наш уже перевірений фікс
    // "руки прилітають з іншого виміру".
    //
    shared_str played_motion_name;
    LPCSTR use_motion = pSettings->line_exist(m_hud_section.c_str(), "anm_show")
        ? "anm_show"
        : "anm_use";
    m_animation_duration =
        g_player_hud->play_controller_motion(use_motion, FALSE, &played_motion_name);

    if (m_animation_duration == 0) {
        Msg("! ItemUse: failed to play animation [%s]", m_hud_section.c_str());

        Cancel();
        return;
    }

    //
    // Effect timing не може бути довшим
    // за саму animation.
    //
    if (m_action_time > m_animation_duration)
        m_action_time = m_animation_duration;

    //
    // Звук запускається саме разом із consumable animation,
    // а не під час holster weapon.
    //
    PlayAnimSound();

    m_start_time = Device.dwTimeGlobal;
    StartCameraEffector(played_motion_name);
    UpdatePPEffect();

    if (m_use_particles_stop_time == u32(-1) ||
        m_use_particles_stop_time > m_animation_duration) {
        m_use_particles_stop_time = m_animation_duration;
    }

    if (m_use_particles_name.size() &&
        m_use_particles_start_time >= m_use_particles_stop_time) {
        Msg("! ItemUse: invalid particle interval [%u, %u] for [%s]",
            m_use_particles_start_time, m_use_particles_stop_time,
            m_item_section.c_str());
    }

    Msg("* ItemUse started: [%s], HUD [%s], duration [%u], effect [%u], sound [%s], "
        "camera [%s], particles [%s]",
        m_item_section.c_str(), m_hud_section.c_str(), m_animation_duration, m_action_time,
        m_anim_sound_loaded ? "yes" : "no", m_camera_effector_started ? "yes" : "no",
        m_use_particles_name.size() ? "configured" : "no");
}

bool CItemUseController::PlayHudAnimationMotion(LPCSTR motion_name,
                                                EHudAnimationPhase phase,
                                                BOOL mix_in,
                                                shared_str* played_motion_name) {
    if (!g_player_hud || !motion_name || !motion_name[0])
        return false;

    if (!g_player_hud->has_controller_motion(motion_name))
        return false;

    m_animation_duration =
        g_player_hud->play_controller_motion(motion_name, mix_in, played_motion_name);

    if (!m_animation_duration)
        return false;

    m_start_time = Device.dwTimeGlobal;
    m_hud_animation_phase = phase;

    return true;
}

void CItemUseController::BeginHudAnimationIdle() {
    if (!m_active || m_controller_mode != eControllerModeHudAnimation)
        return;

    if (m_hud_animation_hide_requested) {
        BeginHudAnimationHide();
        return;
    }

    // anm_idle is optional. Without it, the show cycle remains on the model
    // while the controller still exposes the logical idle/ready state.
    if (!PlayHudAnimationMotion("anm_idle", eHudAnimationIdle, TRUE)) {
        m_start_time = Device.dwTimeGlobal;
        m_animation_duration = 0;
        m_hud_animation_phase = eHudAnimationIdle;
    }

    // Backpack inventory keeps the weapon/ladders locked, but the menu itself
    // must be able to send item-use requests throughout the idle phase.
    if (m_hud_animation_allow_inventory && m_actor && m_actor_locked)
        m_actor->set_inventory_disabled(m_prev_inventory_disabled);

    Msg("* ItemUse HUD animation idle: [%s], motion [%s]", m_hud_section.c_str(),
        g_player_hud->has_controller_motion("anm_idle") ? "anm_idle" : "show fallback");
}

void CItemUseController::BeginHudAnimationHide() {
    if (!m_active || m_controller_mode != eControllerModeHudAnimation)
        return;

    if (m_hud_animation_allow_inventory && m_actor && m_actor_locked)
        m_actor->set_inventory_disabled(true);

    const bool emergency = IsHudBlowoutActive() &&
        PlayHudAnimationMotion("anm_hide_emerg", eHudAnimationHide, TRUE);
    if (!emergency && !PlayHudAnimationMotion("anm_hide", eHudAnimationHide, TRUE)) {
        Finish();
        return;
    }

    LPCSTR sound = emergency && pSettings->line_exist(m_hud_section, "snd_hide_emerg")
        ? "snd_hide_emerg" : "snd_hide";
    PlayHudAnimationSound(sound);

    Msg("* ItemUse HUD animation hide: [%s], duration [%u], sound [%s]",
        m_hud_section.c_str(), m_animation_duration,
        m_anim_sound_loaded ? "yes" : "no");
}

bool CItemUseController::IsHudBlowoutActive() const {
    if (!g_pGameLevel || !m_hud_section.size() ||
        !READ_IF_EXISTS(pSettings, r_bool, m_hud_section, "play_blowout_anim", true) ||
        !pSettings->line_exist(m_hud_section, "anm_blowout"))
        return false;

    const float threshold = READ_IF_EXISTS(pSettings, r_float, m_hud_section, "blowout_anim_level", 4.5f);
    return std::isfinite(threshold) && threshold > 0.f && Level().ElectronicsProblems() >= threshold;
}

void CItemUseController::BeginHudBlowout() {
    m_hud_blowout_played = true;
    if (!g_player_hud->has_controller_motion("anm_blowout"))
        return;

    m_animation_duration = g_player_hud->play_controller_motion("anm_blowout", TRUE);
    m_start_time = Device.dwTimeGlobal;
    m_hud_animation_phase = eHudAnimationBlowout;
    PlayHudAnimationSound("snd_blowout");
}

void CItemUseController::UpdateHudAnimation() {
    if (m_hud_animation_phase == eHudAnimationShow) {
        const u32 elapsed = Device.dwTimeGlobal - m_start_time;

        if (elapsed >= m_animation_duration) {
            if (m_controller_mode == eControllerModeHudAnimationOneShot)
                Finish();
            else
                BeginHudAnimationIdle();
        }

        return;
    }

    if (m_hud_animation_phase == eHudAnimationIdle || m_hud_animation_phase == eHudAnimationBlowout) {
        const bool active = IsHudBlowoutActive();
        if (!active)
            m_hud_blowout_played = false;

        if (m_hud_animation_hide_requested) {
            BeginHudAnimationHide();
        } else if (m_hud_animation_phase == eHudAnimationBlowout) {
            const bool finished = m_animation_duration && Device.dwTimeGlobal - m_start_time >= m_animation_duration;
            if (!active || finished) {
                DestroyAnimSound();
                BeginHudAnimationIdle();
            }
        } else if (active && !m_hud_blowout_played) {
            BeginHudBlowout();
        }

        return;
    }

    if (m_hud_animation_phase == eHudAnimationHide) {
        const u32 elapsed = Device.dwTimeGlobal - m_start_time;

        if (elapsed >= m_animation_duration)
            Finish();
    }
}

CCustomMonster* CItemUseController::MutantLootTarget() const {
    if (!g_pGameLevel || m_mutant_loot_target_id == u16(-1))
        return NULL;

    CObject* object = Level().Objects.net_Find(m_mutant_loot_target_id);
    CGameObject* game_object = smart_cast<CGameObject*>(object);

    return game_object ? game_object->cast_custom_monster() : NULL;
}

bool CItemUseController::ApplyMutantLootEffect() {
    CCustomMonster* monster = MutantLootTarget();

    if (!monster) {
        Msg("! MutantLoot: target corpse [%u] disappeared before effect timing",
            (u32)m_mutant_loot_target_id);
        return false;
    }

    if (!monster->CompleteMutantLoot(m_actor))
        return false;

    m_effect_applied = true;
    return true;
}

void CItemUseController::ApplyMutantLootParticle() {
    if (!m_mutant_loot_particle_enabled || m_mutant_loot_particle_started)
        return;

    CCustomMonster* monster = MutantLootTarget();

    if (monster)
        monster->PlayMutantLootParticle();
    else
        Msg("! MutantLoot: target corpse [%u] disappeared before particle timing",
            (u32)m_mutant_loot_target_id);

    m_mutant_loot_particle_started = true;
}

void CItemUseController::ReleaseMutantLootReservation() {
    CCustomMonster* monster = MutantLootTarget();

    if (monster)
        monster->CancelMutantLoot(m_actor);
}

bool CItemUseController::CompleteMutantLootImmediately(CCustomMonster* monster) {
    if (!monster || !m_actor || !monster->BeginMutantLoot(m_actor))
        return false;

    if (!monster->CompleteMutantLoot(m_actor)) {
        monster->CancelMutantLoot(m_actor);
        Msg("! MutantLoot: immediate harvesting failed for corpse [%u][%s]",
            (u32)monster->ID(), monster->cNameSect().c_str());
    } else {
        Msg("* MutantLoot: immediate fallback completed for corpse [%u][%s]",
            (u32)monster->ID(), monster->cNameSect().c_str());
    }

    // The configured corpse interaction was handled even if a transient
    // server-side condition prevented completion. Never fall through to Lua.
    return true;
}

void CItemUseController::UpdateMutantLootAnimation() {
    if (m_hud_animation_phase != eHudAnimationShow)
        return;

    const u32 elapsed = Device.dwTimeGlobal - m_start_time;

    if (m_mutant_loot_particle_enabled && !m_mutant_loot_particle_started &&
        elapsed >= m_mutant_loot_particle_time) {
        ApplyMutantLootParticle();
    }

    if (!m_effect_applied && elapsed >= m_action_time) {
        if (!ApplyMutantLootEffect()) {
            Msg("! MutantLoot: effect failed for corpse [%u]", (u32)m_mutant_loot_target_id);
            Cancel();
            return;
        }
    }

    if (m_animation_duration > 0 && elapsed >= m_animation_duration)
        Finish();
}

bool CItemUseController::ApplyQuickKnifeEffect() {
    if (m_effect_applied)
        return true;
    if (!m_actor || !m_actor->g_Alive())
        return false;
    CWeaponKnife* knife = smart_cast<CWeaponKnife*>(
        m_actor->inventory().get_object_by_id(m_quick_knife_id));
    if (!knife || m_actor->inventory().ItemFromSlot(KNIFE_SLOT) != knife)
        return false;
    knife->FastStrike(0);
    m_effect_applied = true;
    return true;
}

void CItemUseController::UpdateQuickKnifeAnimation() {
    if (m_hud_animation_phase != eHudAnimationShow)
        return;
    const u32 elapsed = Device.dwTimeGlobal - m_start_time;
    if (!m_effect_applied && elapsed >= m_action_time && !ApplyQuickKnifeEffect()) {
        Cancel();
        return;
    }
    if (m_animation_duration > 0 && elapsed >= m_animation_duration)
        Finish();
}

bool CItemUseController::ApplyPickupEffect() {
    if (!m_actor || !g_pGameLevel || m_pickup_target_id == u16(-1))
        return false;

    CObject* object = Level().Objects.net_Find(m_pickup_target_id);
    CInventoryItem* item = object ? smart_cast<CInventoryItem*>(object) : NULL;
    if (!item || item->object().H_Parent() || !item->Useful())
        return false;

    const u16 slot_id = item->BaseSlot();
    if (IsGameTypeSingle() && !item->RuckDefault() &&
        (slot_id == OUTFIT_SLOT || slot_id == HELMET_SLOT || slot_id == BACKPACK_SLOT) &&
        !m_actor->inventory().ItemFromSlot(slot_id) &&
        m_actor->inventory().CanPutInSlot(item, slot_id)) {
        m_pickup_equipment_id = m_pickup_target_id;
        m_pickup_equipment_slot = slot_id;
        m_pickup_equipment_request_time = Device.dwTimeGlobal;
    }

    Game().SendPickUpEvent(m_actor->ID(), m_pickup_target_id);
    m_effect_applied = true;
    return true;
}

bool CItemUseController::IsPickupEquipmentPending(const CInventoryItem* item,
                                                  u16 slot_id) const {
    return item && m_pickup_equipment_id != u16(-1) &&
           item->object().ID() == m_pickup_equipment_id &&
           slot_id == m_pickup_equipment_slot;
}

void CItemUseController::UpdatePickupEquipment() {
    if (m_active || m_pickup_equipment_id == u16(-1))
        return;

    CInventoryItem* item = NULL;
    if (m_actor && m_actor->g_Alive() && g_pGameLevel &&
        Level().CurrentViewEntity() == m_actor) {
        item = m_actor->inventory().get_object_by_id(m_pickup_equipment_id);
        if (!item) {
            CObject* object = Level().Objects.net_Find(m_pickup_equipment_id);
            // The action may be at the very end of the motion. Wait for its
            // ownership event, but release the request if pickup was rejected.
            constexpr u32 ownership_timeout = 5000;
            if (object && !object->H_Parent() &&
                Device.dwTimeGlobal - m_pickup_equipment_request_time < ownership_timeout) {
                return;
            }
        }
    }

    // Recheck placement: scripts can fill the slot, move or remove the item
    // while the pickup is playing. Never replace other equipment here.
    if (item && item->CurrPlace() == eItemPlaceRuck &&
        !m_actor->inventory().ItemFromSlot(m_pickup_equipment_slot) &&
        m_actor->inventory().CanPutInSlot(item, m_pickup_equipment_slot)) {
        // Keep the request visible to Inventory::Slot() so it can distinguish
        // this automatic dressing from save restoration and script placement.
        if (m_actor->inventory().Slot(m_pickup_equipment_slot, item, true)) {
            m_actor->inventory().InvalidateState();
            Msg("* Pickup: equipment [%u] moved to slot [%u] after HUD detach",
                u32(m_pickup_equipment_id), u32(m_pickup_equipment_slot));
        }
    }

    m_pickup_equipment_id = u16(-1);
    m_pickup_equipment_slot = u16(-1);
    m_pickup_equipment_request_time = 0;
}

void CItemUseController::UpdatePickupAnimation() {
    if (m_hud_animation_phase != eHudAnimationShow)
        return;

    const u32 elapsed = Device.dwTimeGlobal - m_start_time;
    if (!m_effect_applied && elapsed >= m_action_time && !ApplyPickupEffect()) {
        Cancel();
        return;
    }

    if (m_animation_duration > 0 && elapsed >= m_animation_duration)
        Finish();
}

bool CItemUseController::ApplyRainWipeEffect() {
    if (!::Render)
        return false;

    ::Render->ResetRainDrops();
    m_effect_applied = true;
    Msg("* RainWipe: accumulated raindrops cleared");
    return true;
}

void CItemUseController::UpdateRainWipeAnimation() {
    if (m_hud_animation_phase != eHudAnimationShow)
        return;

    const u32 elapsed = Device.dwTimeGlobal - m_start_time;
    if (!m_effect_applied && elapsed >= m_action_time && !ApplyRainWipeEffect()) {
        Cancel();
        return;
    }

    if (m_animation_duration > 0 && elapsed >= m_animation_duration)
        Finish();
}

bool CItemUseController::ApplyEquipmentToggleEffect() {
    if (m_effect_applied)
        return true;
    if (!m_actor || m_equipment_toggle_target_id == u16(-1))
        return false;

    CInventoryItem* item =
        m_actor->inventory().get_object_by_id(m_equipment_toggle_target_id);
    CTorch* torch = item ? smart_cast<CTorch*>(item) : NULL;
    if (!torch || torch->H_Parent() != m_actor)
        return false;

    if (m_equipment_toggle_night_vision)
        torch->SwitchNightVision(m_equipment_toggle_state);
    else
        torch->Switch(m_equipment_toggle_state);

    m_effect_applied = true;
    Msg("* EquipmentToggle: [%s] switched [%s]",
        m_equipment_toggle_night_vision ? "night_vision" : "headlamp",
        m_equipment_toggle_state ? "on" : "off");
    return true;
}

CWeapon* CItemUseController::EquipmentToggleWeapon() const {
    if (!m_actor || m_equipment_toggle_weapon_id == u16(-1))
        return nullptr;

    auto* weapon = smart_cast<CWeapon*>(m_actor->inventory().ActiveItem());
    return weapon && weapon->ID() == m_equipment_toggle_weapon_id ? weapon : nullptr;
}

void CItemUseController::BeginWeaponEquipmentToggle() {
    auto* weapon = EquipmentToggleWeapon();
    const auto motion = m_equipment_toggle_weapon_motion;
    if (!weapon || !weapon->GetHUDmode() || weapon->GetState() != CWeapon::eIdle ||
        weapon->GetNextState() != CWeapon::eIdle || weapon->IsPending() ||
        weapon->EquipmentToggleMotion(m_equipment_toggle_night_vision, m_equipment_toggle_state) != motion) {
        Cancel();
        return;
    }

    m_waiting_for_weapon_hide = false;
    m_start_time = m_controller_animation_start_time = Device.dwTimeGlobal;
    m_hud_animation_phase = eHudAnimationShow;
    m_animation_duration = weapon->PlayHUDMotion(motion, TRUE, weapon, CWeapon::eIdle);

    string256 key;
    xr_sprintf(key, "lock_time_start_%s", motion.c_str());
    m_action_time = EquipmentAnimationTime(m_hud_section.c_str(), key, 0);
    xr_sprintf(key, "lock_time_end_%s", motion.c_str());
    const u32 tail = EquipmentAnimationTime(m_hud_section.c_str(), key, 0);
    m_animation_duration = (std::max)(m_animation_duration, m_action_time + tail);

    const LPCSTR sound = m_equipment_toggle_night_vision ?
        (m_equipment_toggle_state ? "snd_nv_on" : "snd_nv_off") :
        (m_equipment_toggle_state ? "snd_headlamp_on" : "snd_headlamp_off");
    PlayHudAnimationSound(sound, weapon->cNameSect().c_str());
    UpdateEquipmentToggleAnimation();
}

void CItemUseController::StopWeaponEquipmentToggle() {
    if (m_hud_animation_phase == eHudAnimationShow) {
        if (auto* weapon = EquipmentToggleWeapon())
            weapon->StopEquipmentToggleMotion(m_equipment_toggle_weapon_motion);
    }
}

void CItemUseController::UpdateEquipmentToggleAnimation() {
    if (m_hud_animation_phase != eHudAnimationShow)
        return;

    if (m_equipment_toggle_weapon_motion.size()) {
        auto* weapon = EquipmentToggleWeapon();
        if (!weapon || !weapon->GetHUDmode() || weapon->GetState() != CWeapon::eIdle ||
            weapon->GetNextState() != CWeapon::eIdle) {
            Cancel();
            return;
        }
    }

    const u32 elapsed = Device.dwTimeGlobal - m_start_time;
    if (!m_effect_applied && elapsed >= m_action_time &&
        !ApplyEquipmentToggleEffect()) {
        Cancel();
        return;
    }

    if (elapsed >= m_animation_duration)
        Finish();
}

void CItemUseController::Update(float dt)
{
    UpdatePickupEquipment();

    if (m_deferred_hud_animation_section.size()) {
        const shared_str deferred_hud_animation_section =
            m_deferred_hud_animation_section;
        m_deferred_hud_animation_section = NULL;

        if (!m_actor || !m_actor->g_Alive() || !g_player_hud) {
            Msg("! ItemUse: deferred one-shot HUD [%s] discarded because actor/HUD is "
                "unavailable",
                deferred_hud_animation_section.c_str());
        } else if (m_active) {
            if (!TryQueueHudAnimationOnce(deferred_hud_animation_section)) {
                Msg("! ItemUse: deferred one-shot HUD [%s] could not be queued",
                    deferred_hud_animation_section.c_str());
            }
        } else {
            // Outfit placement has already updated the real equipment slot and
            // third-person model. Swap only the first-person hands at the exact
            // transition between a previous HUD hide and dressing anm_show.
            ApplyPendingOutfitHudRefresh();

            if (!StartHudAnimationOnce(deferred_hud_animation_section)) {
                Msg("! ItemUse: deferred one-shot HUD [%s] failed to start",
                    deferred_hud_animation_section.c_str());
            }
        }
    }

    // Removing an outfit without replacing it has no dressing animation, but
    // its delayed default-hands refresh still needs to happen after the UI
    // operation has completed.
    if (!m_active && m_outfit_hud_refresh_pending)
        ApplyPendingOutfitHudRefresh();

    if (!m_active)
        return;

    //
    // Actor зник / помер — abort без застосування item effect.
    //
    if (!m_actor || !m_actor->g_Alive()) {
        Cancel();
        return;
    }

    //
    // Якщо HUD subsystem раптом недоступна —
    // не залишаємо actor заблокованим назавжди.
    //
    if (!g_player_hud) {
        Cancel();
        return;
    }

    //
    // Фаза 1:
    // чекаємо weapon + detector hide.
    //
    if (m_waiting_for_weapon_hide) {
        if (m_controller_mode == eControllerModePickup ||
            m_controller_mode == eControllerModeRainWipe ||
            m_controller_mode == eControllerModeEquipmentToggle) {
            if (CanStartLeftHandAnimation())
                BeginAnimation();
        } else if (CanStartAnimation())
            BeginAnimation();

        return;
    }

    UpdatePPEffect();

    if (m_controller_mode == eControllerModeHudAnimation ||
        m_controller_mode == eControllerModeHudAnimationOneShot) {
        if (IsSelfExtinguishing() && OnServer() && !GodMode() &&
            Level().CurrentControlEntity() == m_actor) {
            m_actor->conditions().ReduceBurning(m_burn_restore_rate * dt);
            if (m_actor->conditions().IsBurning())
                UpdateUseParticles();
            else
                StopUseParticles();
        }

        UpdateHudAnimation();
        return;
    }

    if (m_controller_mode == eControllerModeMutantLoot) {
        UpdateMutantLootAnimation();
        return;
    }

    if (m_controller_mode == eControllerModeQuickKnife) {
        UpdateQuickKnifeAnimation();
        return;
    }

    if (m_controller_mode == eControllerModePickup) {
        UpdatePickupAnimation();
        return;
    }

    if (m_controller_mode == eControllerModeRainWipe) {
        UpdateRainWipeAnimation();
        return;
    }

    if (m_controller_mode == eControllerModeEquipmentToggle) {
        UpdateEquipmentToggleAnimation();
        return;
    }

    //
    // Фаза 2:
    // consumable animation уже йде.
    //
    const u32 elapsed = Device.dwTimeGlobal - m_start_time;

    if (m_use_particles_name.size() && !m_use_particles_started &&
        elapsed >= m_use_particles_start_time && elapsed < m_use_particles_stop_time) {
        StartUseParticles();
    }

    if (m_use_particles) {
        if (elapsed >= m_use_particles_stop_time)
            StopUseParticles();
        else
            UpdateUseParticles();
    }

    //
    // Реальний effect moment.
    //
    if (!m_effect_applied && elapsed >= m_action_time) {
        if (!m_item) {
            Msg("! ItemUse: source item is NULL");
            Cancel();
            return;
        }

        bool became_empty = false;

        // Controller will spawn physical waste exactly at animation end.
        if (!m_actor->inventory().ApplyEat(m_item, became_empty, false)) {
            Msg("! ItemUse: failed to apply effect for [%s]", m_item_section.c_str());

            Cancel();
            return;
        }

        m_effect_applied = true;

        Msg("* ItemUse effect applied: [%s]", m_item_section.c_str());

        //
        // Після останньої порції item уже
        // позначений SetDropManual(TRUE).
        //
        if (became_empty)
            m_item = NULL;
    }

    //
    // Завершення animation.
    //
    if (m_animation_duration > 0 && elapsed >= m_animation_duration) {
        Finish();
    }
}

void CItemUseController::Cancel() {
    if (!m_active)
        return;

    const bool refresh_outfit_hud = m_outfit_hud_refresh_pending;
    const u16 left_hand_detector_id = m_left_hand_detector_id;
    const bool restore_left_hand_detector = m_restore_left_hand_detector;

    if (m_controller_mode == eControllerModeMutantLoot && !m_effect_applied)
        ReleaseMutantLootReservation();

    //
    // If effect has already happened,
    // physical waste must not magically disappear.
    //
    if (m_effect_applied && !m_trash_spawned) {
        SpawnTrash();
    }

    StopWeaponEquipmentToggle();
    DestroyAnimSound();
    StopCameraEffector();
    StopPPEffect();
    StopUseParticles();

    if (g_player_hud)
        g_player_hud->detach_controller_item();

    UnlockActor();

    if (m_controller_mode == eControllerModeHudAnimation)
        Msg("* ItemUse HUD animation cancelled: [%s]", m_hud_section.c_str());
    else if (m_controller_mode == eControllerModeHudAnimationOneShot)
        Msg("* ItemUse one-shot HUD animation cancelled: [%s]", m_hud_section.c_str());
    else if (m_controller_mode == eControllerModeMutantLoot)
        Msg("* MutantLoot: HUD animation cancelled for corpse [%u]",
            (u32)m_mutant_loot_target_id);
    else if (m_controller_mode == eControllerModeQuickKnife)
        Msg("* QuickKnife: HUD animation cancelled for knife [%u]", (u32)m_quick_knife_id);
    else if (m_controller_mode == eControllerModePickup)
        Msg("* Pickup: left-hand animation cancelled for item [%u]", (u32)m_pickup_target_id);
    else if (m_controller_mode == eControllerModeRainWipe)
        Msg("* RainWipe: left-hand animation cancelled");
    else if (m_controller_mode == eControllerModeEquipmentToggle)
        Msg("* EquipmentToggle: left-hand animation cancelled for [%s]",
            m_equipment_toggle_night_vision ? "night_vision" : "headlamp");
    else
        Msg("* ItemUse cancelled: [%s]", m_item_section.c_str());

    Reset();

    RestoreLeftHandDetector(left_hand_detector_id, restore_left_hand_detector);

    if (refresh_outfit_hud) {
        m_outfit_hud_refresh_pending = true;
        ApplyPendingOutfitHudRefresh();
    }
}

void CItemUseController::Finish() {
    if (!m_active)
        return;

    if (m_controller_mode == eControllerModeMutantLoot) {
        ApplyMutantLootParticle();

        if (!m_effect_applied && !ApplyMutantLootEffect()) {
            Cancel();
            return;
        }
    }

    if (m_controller_mode == eControllerModeQuickKnife && !m_effect_applied &&
        !ApplyQuickKnifeEffect()) {
        Cancel();
        return;
    }

    if (m_controller_mode == eControllerModeEquipmentToggle && !m_effect_applied &&
        !ApplyEquipmentToggleEffect()) {
        Cancel();
        return;
    }

    const bool start_queued_consumable =
        m_controller_mode == eControllerModeHudAnimation &&
        m_queued_consumable_id != u16(-1);
    const u16 queued_consumable_id = m_queued_consumable_id;
    const bool start_queued_hud_animation =
        m_controller_mode == eControllerModeHudAnimation &&
        m_queued_hud_animation_section.size();
    const shared_str queued_hud_animation_section = m_queued_hud_animation_section;
    const bool refresh_outfit_hud = m_outfit_hud_refresh_pending;
    const shared_str function_on_stop = m_function_on_stop;
    const u16 left_hand_detector_id = m_left_hand_detector_id;
    const bool restore_left_hand_detector = m_restore_left_hand_detector;

    //
    // Normal physical trash moment:
    // real end of consumable animation.
    //
    if (m_effect_applied && !m_trash_spawned) {
        SpawnTrash();
    }

    StopWeaponEquipmentToggle();
    DestroyAnimSound();
    StopCameraEffector();
    // A one-shot PPE deliberately outlives a normal controller finish. This
    // keeps a fade transition active while function_on_stop opens the next UI.
    // Cancel() still removes it immediately.
    StopUseParticles();

    if (g_player_hud)
        g_player_hud->detach_controller_item();

    UnlockActor();

    if (m_controller_mode == eControllerModeHudAnimation)
        Msg("* ItemUse HUD animation finished: [%s]", m_hud_section.c_str());
    else if (m_controller_mode == eControllerModeHudAnimationOneShot)
        Msg("* ItemUse one-shot HUD animation finished: [%s]", m_hud_section.c_str());
    else if (m_controller_mode == eControllerModeMutantLoot)
        Msg("* MutantLoot: HUD animation finished for corpse [%u]",
            (u32)m_mutant_loot_target_id);
    else if (m_controller_mode == eControllerModeQuickKnife)
        Msg("* QuickKnife: HUD animation finished for knife [%u]", (u32)m_quick_knife_id);
    else if (m_controller_mode == eControllerModePickup)
        Msg("* Pickup: left-hand animation finished for item [%u]", (u32)m_pickup_target_id);
    else if (m_controller_mode == eControllerModeRainWipe)
        Msg("* RainWipe: left-hand animation finished");
    else if (m_controller_mode == eControllerModeEquipmentToggle)
        Msg("* EquipmentToggle: left-hand animation finished for [%s]",
            m_equipment_toggle_night_vision ? "night_vision" : "headlamp");
    else
        Msg("* ItemUse finished: [%s]", m_item_section.c_str());

    Reset();

    RestoreLeftHandDetector(left_hand_detector_id, restore_left_hand_detector);

    if (refresh_outfit_hud) {
        m_outfit_hud_refresh_pending = true;
        ApplyPendingOutfitHudRefresh();
    }

    // The controller is fully detached and unlocked before calling Lua. This
    // lets a story callback safely start the next HUD sequence immediately.
    CallStopFunction(function_on_stop);

    if (start_queued_hud_animation && m_actor && m_actor->g_Alive()) {
        if (StartHudAnimationOnce(queued_hud_animation_section)) {
            Msg("* ItemUse: persistent HUD hide completed, queued one-shot animation started");
        } else {
            Msg("! ItemUse: failed to start queued one-shot HUD animation [%s]",
                queued_hud_animation_section.c_str());
        }

        return;
    }

    if (!start_queued_consumable || !m_actor || !m_actor->g_Alive())
        return;

    CInventoryItem* queued_item =
        m_actor->inventory().get_object_by_id(queued_consumable_id);

    if (!queued_item) {
        Msg("! ItemUse: queued item [%u] is no longer in actor inventory",
            u32(queued_consumable_id));
        return;
    }

    if (Start(queued_item)) {
        Msg("* ItemUse: backpack hide completed, queued animation started");
        return;
    }

    // The config or HUD can disappear between queueing and the end of hide.
    // Preserve usability by falling back to the regular immediate effect.
    bool became_empty = false;

    if (!m_actor->inventory().ApplyEat(queued_item, became_empty))
        Msg("! ItemUse: failed to apply queued item [%u]", u32(queued_consumable_id));
}

void CItemUseController::Reset()
{
    if (m_item) {
        CRepairKit* repair_kit = m_item->cast_repair_kit();
        if (repair_kit)
            repair_kit->SetRepairTarget(NULL);
    }

    m_item = NULL;

    m_item_section = NULL;
    m_use_section = NULL;
    m_state_section = NULL;
    m_hud_section = NULL;

    m_start_time = 0;
    m_action_time = 0;
    m_animation_duration = 0;

    m_active = false;
    m_effect_applied = false;

    m_controller_mode = eControllerModeNone;
    m_hud_show_only = false;
    m_burn_restore_rate = 0.f;
    m_hud_animation_phase = eHudAnimationNone;
    m_hud_animation_hide_requested = false;
    m_hud_animation_allow_inventory = false;
    m_mutant_loot_target_id = u16(-1);
    m_quick_knife_id = u16(-1);
    m_pickup_target_id = u16(-1);
    m_equipment_toggle_target_id = u16(-1);
    m_equipment_toggle_weapon_id = u16(-1);
    m_equipment_toggle_weapon_motion = nullptr;
    m_equipment_toggle_donor_item = false;
    m_equipment_toggle_night_vision = false;
    m_equipment_toggle_state = false;
    m_left_hand_detector_id = u16(-1);
    m_restore_left_hand_detector = false;
    m_mutant_loot_particle_time = 0;
    m_mutant_loot_particle_enabled = false;
    m_mutant_loot_particle_started = false;
    m_queued_consumable_id = u16(-1);
    m_deferred_hud_animation_section = NULL;
    m_queued_hud_animation_section = NULL;
    m_outfit_hud_refresh_pending = false;
    m_block_movement = false;
    m_function_on_stop = NULL;

    m_disable_ui = false;
    m_ui_hidden = false;
    m_prev_game_indicators_shown = false;
    m_prev_crosshair_shown = false;

    m_ppe_effect = NULL;
    m_ppe_effect_timer = 0;
    m_controller_animation_start_time = 0;
    m_ppe_effect_started = false;

    m_waiting_for_weapon_hide = false;
    m_actor_locked = false;
    m_weapon_hide_locked = false;
    m_prev_inventory_disabled = false;

    m_trash_section = NULL;
    m_trash_count = 0;
    m_trash_spawned = false;

    m_camera_effector_started = false;

    m_use_particles_name = NULL;
    m_use_particles_bone = NULL;
    m_use_particles_offset.set(0.f, 0.f, 0.f);
    m_use_particles_orientation.set(0.f, 0.f, 0.f);
    m_use_particles_start_time = 0;
    m_use_particles_stop_time = u32(-1);
    m_use_particles = NULL;
    m_use_particles_started = false;
}

void CItemUseController::RestoreLeftHandDetector(u16 detector_id, bool restore_detector) {
    if (!restore_detector || !m_actor || detector_id == u16(-1))
        return;

    CInventoryItem* item = m_actor->inventory().get_object_by_id(detector_id);
    CCustomDetector* detector = item ? smart_cast<CCustomDetector*>(item) : NULL;
    if (detector && m_actor->inventory().ItemFromSlot(DETECTOR_SLOT) == detector)
        detector->ShowDetector(true);
}

void CItemUseController::LoadControllerEffects() {
    m_disable_ui = false;
    m_ui_hidden = false;
    m_prev_game_indicators_shown = false;
    m_prev_crosshair_shown = false;

    const shared_str ui_section = FindConfigSection("disable_ui");

    if (ui_section.size())
        m_disable_ui = !!pSettings->r_bool(ui_section.c_str(), "disable_ui");

    m_ppe_effect = NULL;
    m_ppe_effect_timer = 0;
    m_controller_animation_start_time = 0;
    m_ppe_effect_started = false;

    // A full-screen fade would also black out the hands and the live display.
    if (m_hud_section.size() && CPdaScreen::Enabled(m_hud_section.c_str()))
        return;

    const shared_str effect_section = FindConfigSection("ppe_effect");

    if (!effect_section.size())
        return;

    LPCSTR configured_effect =
        pSettings->r_string(effect_section.c_str(), "ppe_effect");

    if (!configured_effect || !configured_effect[0] || !xr_strcmp(configured_effect, "none"))
        return;

    string_path effect_name;
    xr_strcpy(effect_name, configured_effect);

    LPCSTR extension = strext(effect_name);

    if (!extension)
        xr_strcat(effect_name, POSTPROCESS_FILE_EXTENSION);
    else if (xr_strcmp(extension, POSTPROCESS_FILE_EXTENSION)) {
        Msg("! ItemUse: PPE [%s] from [%s] must use the [%s] extension", effect_name,
            effect_section.c_str(), POSTPROCESS_FILE_EXTENSION);
        return;
    }

    string_path full_path;
    if (!FS.exist(full_path, "$level$", effect_name) &&
        !FS.exist(full_path, "$game_anims$", effect_name)) {
        Msg("! ItemUse: PPE [%s] from [%s] was not found", effect_name,
            effect_section.c_str());
        return;
    }

    m_ppe_effect = effect_name;

    const shared_str timer_section = FindConfigSection("ppe_effect_timer");
    if (timer_section.size())
        m_ppe_effect_timer =
            pSettings->r_u32(timer_section.c_str(), "ppe_effect_timer");

    Msg("* ItemUse PPE configured: [%s], timer [%u]", m_ppe_effect.c_str(),
        m_ppe_effect_timer);
}

void CItemUseController::ApplyUiVisibility() {
    if (!m_disable_ui || m_ui_hidden || !CurrentGameUI())
        return;

    m_prev_game_indicators_shown = CurrentGameUI()->GameIndicatorsShown();
    m_prev_crosshair_shown = CurrentGameUI()->CrosshairShown();
    CurrentGameUI()->ShowGameIndicators(false);
    CurrentGameUI()->ShowCrosshair(false);
    m_ui_hidden = true;

    Msg("* ItemUse UI disabled");
}

void CItemUseController::RestoreUiVisibility() {
    if (!m_ui_hidden)
        return;

    if (CurrentGameUI()) {
        CurrentGameUI()->ShowGameIndicators(m_prev_game_indicators_shown);
        CurrentGameUI()->ShowCrosshair(m_prev_crosshair_shown);
    }

    m_ui_hidden = false;
    m_prev_game_indicators_shown = false;
    m_prev_crosshair_shown = false;

    Msg("* ItemUse UI visibility restored");
}

void CItemUseController::StartPPEffect() {
    if (m_ppe_effect_started || !m_ppe_effect.size() || !m_actor ||
        !m_actor->HasCameraManager()) {
        return;
    }

    CPostprocessAnimator* effect =
        xr_new<CPostprocessAnimator>((int)effItemUse, false);
    effect->Load(m_ppe_effect.c_str());
    m_actor->Cameras().AddPPEffector(effect);
    m_ppe_effect_started = true;

    Msg("* ItemUse PPE started: [%s]", m_ppe_effect.c_str());
}

void CItemUseController::UpdatePPEffect() {
    if (m_ppe_effect_started || !m_ppe_effect.size()) {
        return;
    }

    if (Device.dwTimeGlobal - m_controller_animation_start_time >= m_ppe_effect_timer)
        StartPPEffect();
}

void CItemUseController::StopPPEffect() {
    if (!m_ppe_effect_started)
        return;

    if (m_actor && m_actor->HasCameraManager())
        m_actor->Cameras().RemovePPEffector((EEffectorPPType)effItemUse);

    m_ppe_effect_started = false;
}

void CItemUseController::LoadStopFunction() {
    m_function_on_stop = NULL;

    if (!m_hud_section.size() || !pSettings->section_exist(m_hud_section.c_str()) ||
        !pSettings->line_exist(m_hud_section.c_str(), "function_on_stop")) {
        return;
    }

    LPCSTR function_name =
        pSettings->r_string(m_hud_section.c_str(), "function_on_stop");

    if (function_name && function_name[0] && xr_strcmp(function_name, "none"))
        m_function_on_stop = function_name;
}

void CItemUseController::CallStopFunction(const shared_str& function_name) {
    if (!function_name.size())
        return;

    luabind::functor<void> function;

    if (!ai().script_engine().functor(function_name.c_str(), function) ||
        !function.is_valid()) {
        Msg("! ItemUse: function_on_stop [%s] was not found; callback skipped",
            function_name.c_str());
        return;
    }

    Msg("* ItemUse: calling function_on_stop [%s]", function_name.c_str());

    try {
        function();
    } catch (...) {
        // Script errors are reported by the script engine. Keep the completed
        // controller lifecycle from turning a broken callback into a native
        // crash.
        Msg("! ItemUse: function_on_stop [%s] failed", function_name.c_str());
    }
}

void CItemUseController::LoadAnimSound() {
    DestroyAnimSound();

    shared_str sound_section;
    LPCSTR sound_line = "snd_using_anim";

    if (UsesExoItemAnimations()) {
        sound_section = FindConfigSection("snd_using_anim_exo");
        if (sound_section.size()) {
            sound_line = "snd_using_anim_exo";
        } else {
            sound_section = FindConfigSection("snd_use_exo_anm");
            if (sound_section.size())
                sound_line = "snd_use_exo_anm";
        }
    }

    if (!sound_section.size())
        sound_section = FindConfigSection("snd_using_anim");

    if (!sound_section.size()) {
        sound_section = FindConfigSection("snd_using");
        if (sound_section.size())
            sound_line = "snd_using";
    }

    if (!sound_section.size())
        return;

    HUD_SOUND_ITEM::LoadSound(sound_section.c_str(), sound_line, m_anim_sound, sg_SourceType);

    m_anim_sound_loaded = true;
}

void CItemUseController::PlayHudAnimationSound(LPCSTR sound_line, LPCSTR section) {
    DestroyAnimSound();

    if (!section)
        section = m_hud_section.c_str();
    if (!sound_line || !sound_line[0] || !section || !section[0])
        return;

    const LPCSTR value = READ_IF_EXISTS(pSettings, r_string, section, sound_line, nullptr);
    if (!value || !value[0])
        return;

    string256 path;
    _GetItem(value, 0, path);
    if (!path[0] || xr_strcmp(path, "$silent") == 0)
        return;

    HUD_SOUND_ITEM::LoadSound(section, sound_line, m_anim_sound, sg_SourceType);
    m_anim_sound_loaded = true;

    PlayAnimSound();
}

void CItemUseController::PlayAnimSound() {
    if (!m_anim_sound_loaded)
        return;

    if (!m_actor)
        return;

    HUD_SOUND_ITEM::PlaySound(m_anim_sound, m_actor->Position(), m_actor,
                              true, // HUD mode -> sm_2D
                              false, // not looped
                              u8(-1), g_player_hud ? g_player_hud->controller_motion_speed() : 1.f
    );
}

void CItemUseController::StopAnimSound() {
    if (!m_anim_sound_loaded)
        return;

    HUD_SOUND_ITEM::StopSound(m_anim_sound);
}

void CItemUseController::DestroyAnimSound() {
    if (!m_anim_sound_loaded)
        return;

    HUD_SOUND_ITEM::StopSound(m_anim_sound);
    HUD_SOUND_ITEM::DestroySound(m_anim_sound);

    m_anim_sound_loaded = false;
}

shared_str CItemUseController::FindConfigSection(LPCSTR line) const {
    if (!line || !line[0])
        return NULL;

    // The most animation-specific section wins. This also lets portion states
    // override a common use section without duplicating the controller setup.
    const shared_str* sections[] = {
        &m_hud_section,
        &m_state_section,
        &m_use_section,
        &m_item_section,
    };

    for (u32 i = 0; i < sizeof(sections) / sizeof(sections[0]); ++i) {
        const shared_str& section = *sections[i];

        if (section.size() && pSettings->section_exist(section.c_str()) &&
            pSettings->line_exist(section.c_str(), line)) {
            return section;
        }
    }

    return NULL;
}

void CItemUseController::StartCameraEffector(const shared_str& played_motion_name) {
    StopCameraEffector();

    if (!m_actor || !m_actor->HasCameraManager())
        return;

    string_path effector_name;
    effector_name[0] = 0;

    shared_str config_section = FindConfigSection("cam_eff_name");
    bool legacy_effector = false;
    if (!config_section.size()) {
        config_section = FindConfigSection("use_cam_effector");
        legacy_effector = config_section.size() != 0;
    }
    const bool explicitly_configured = config_section.size() != 0;

    if (explicitly_configured) {
        LPCSTR configured_name = pSettings->r_string(
            config_section.c_str(), legacy_effector ? "use_cam_effector" : "cam_eff_name");

        // Explicit "none" also disables the automatic motion-name fallback.
        if (!configured_name || !configured_name[0] || !xr_strcmp(configured_name, "none"))
            return;

        if (legacy_effector && !strchr(configured_name, '\\') && !strchr(configured_name, '/'))
            strconcat(sizeof(effector_name), effector_name, "camera_effects\\", configured_name);
        else
            xr_strcpy(effector_name, configured_name);
    } else if (played_motion_name.size()) {
        // Controller HUD items have no CHudItem parent, so the legacy camera
        // lookup in attachable_hud_item::anim_play() cannot run for them.
        // Keep a convenient convention for consumables:
        // $game_anims$\camera_effects\<played HUD motion>.anm
        strconcat(sizeof(effector_name), effector_name, "camera_effects\\",
                  played_motion_name.c_str(), ".anm");
    } else {
        return;
    }

    if (!strext(effector_name))
        xr_strcat(effector_name, ".anm");

    string_path full_path;
    bool effector_exists = !!FS.exist(full_path, "$game_anims$", effector_name);

    const bool quick_knife = m_controller_mode == eControllerModeQuickKnife;
    const auto try_motion_effector = [&](LPCSTR directory, LPCSTR motion) {
        if (!motion || !motion[0])
            return false;
        strconcat(sizeof(effector_name), effector_name, directory, motion, ".anm");
        return !!FS.exist(full_path, "$game_anims$", effector_name);
    };
    const LPCSTR weapon_effects = "camera_effects\\weapon\\";
    const LPCSTR item_effects = "camera_effects\\";

    if (!effector_exists && !explicitly_configured && quick_knife)
        effector_exists = try_motion_effector(weapon_effects, played_motion_name.c_str());

    // A randomized HUD motion can be named motion1..motion8. Try its base alias too.
    if (!effector_exists && !explicitly_configured && m_hud_section.size() &&
        (pSettings->line_exist(m_hud_section.c_str(), "anm_show") ||
         pSettings->line_exist(m_hud_section.c_str(), "anm_use"))) {
        string256 base_motion_name;
        LPCSTR motion_line = pSettings->line_exist(m_hud_section.c_str(), "anm_show")
            ? "anm_show"
            : "anm_use";
        _GetItem(pSettings->r_string(m_hud_section.c_str(), motion_line), 0,
                 base_motion_name);

        effector_exists = (quick_knife && try_motion_effector(weapon_effects, base_motion_name)) ||
            try_motion_effector(item_effects, base_motion_name);
    }

    if (!effector_exists && !explicitly_configured && quick_knife) {
        const auto* knife = smart_cast<const CWeaponKnife*>(
            m_actor->inventory().get_object_by_id(m_quick_knife_id));
        if (knife && m_actor->inventory().ItemFromSlot(KNIFE_SLOT) == knife) {
            const LPCSTR attack = READ_IF_EXISTS(pSettings, r_string, knife->HudSection().c_str(),
                "anm_attack", nullptr);
            if (attack && attack[0]) {
                string256 base_motion_name;
                _GetItem(attack, 0, base_motion_name);
                effector_exists = try_motion_effector(weapon_effects, base_motion_name);
            }
        }
    }

    if (!effector_exists) {
        if (explicitly_configured) {
            Msg("! ItemUse: camera effector [%s] from [%s] was not found", effector_name,
                config_section.c_str());
        }
        return;
    }

    bool cyclic = false;
    bool hud_affect = false;

    if (explicitly_configured) {
        if (pSettings->line_exist(config_section.c_str(), "cam_eff_cyclic"))
            cyclic = !!pSettings->r_bool(config_section.c_str(), "cam_eff_cyclic");

        if (pSettings->line_exist(config_section.c_str(), "cam_eff_hud_affect"))
            hud_affect = !!pSettings->r_bool(config_section.c_str(), "cam_eff_hud_affect");
    }

    CAnimatorCamEffector* effector = xr_new<CAnimatorCamEffector>();
    effector->SetType(eCEItemUse);
    effector->SetCyclic(cyclic);
    effector->SetHudAffect(hud_affect);
    effector->Start(effector_name);

    m_actor->Cameras().AddCamEffector(effector);
    m_camera_effector_started = true;

    Msg("* ItemUse camera effector started: [%s], cyclic [%s], HUD affect [%s]",
        effector_name, cyclic ? "yes" : "no", hud_affect ? "yes" : "no");
}

void CItemUseController::StopCameraEffector() {
    if (!m_camera_effector_started)
        return;

    if (m_actor && m_actor->HasCameraManager())
        m_actor->Cameras().RemoveCamEffector(eCEItemUse);

    m_camera_effector_started = false;
}

void CItemUseController::LoadUseParticles() {
    StopUseParticles();

    m_use_particles_name = NULL;
    m_use_particles_bone = NULL;
    m_use_particles_offset.set(0.f, 0.f, 0.f);
    m_use_particles_orientation.set(0.f, 0.f, 0.f);
    m_use_particles_start_time = 0;
    m_use_particles_stop_time = u32(-1);
    m_use_particles_started = false;

    const shared_str config_section = FindConfigSection("use_particles");

    if (!config_section.size())
        return;

    LPCSTR particles_name = pSettings->r_string(config_section.c_str(), "use_particles");

    if (!particles_name || !particles_name[0] || !xr_strcmp(particles_name, "none"))
        return;

    m_use_particles_name = particles_name;

    if (pSettings->line_exist(config_section.c_str(), "use_particles_bone"))
        m_use_particles_bone =
            pSettings->r_string(config_section.c_str(), "use_particles_bone");

    if (pSettings->line_exist(config_section.c_str(), "use_particles_offset"))
        m_use_particles_offset =
            pSettings->r_fvector3(config_section.c_str(), "use_particles_offset");

    if (pSettings->line_exist(config_section.c_str(), "use_particles_orientation"))
        m_use_particles_orientation =
            pSettings->r_fvector3(config_section.c_str(), "use_particles_orientation");

    if (pSettings->line_exist(config_section.c_str(), "use_particles_start_time"))
        m_use_particles_start_time =
            pSettings->r_u32(config_section.c_str(), "use_particles_start_time");

    if (pSettings->line_exist(config_section.c_str(), "use_particles_stop_time"))
        m_use_particles_stop_time =
            pSettings->r_u32(config_section.c_str(), "use_particles_stop_time");

    Msg("* ItemUse particles configured: [%s], bone [%s], start [%u]",
        m_use_particles_name.c_str(),
        m_use_particles_bone.size() ? m_use_particles_bone.c_str() : "item root",
        m_use_particles_start_time);
}

void CItemUseController::StartUseParticles() {
    if (m_use_particles_started || !m_use_particles_name.size())
        return;

    m_use_particles_started = true;

    if (!g_player_hud)
        return;

    Fmatrix transform;
    if (!g_player_hud->controller_item_transform(
            transform, m_use_particles_bone.size() ? m_use_particles_bone.c_str() : NULL,
            m_use_particles_offset, m_use_particles_orientation)) {
        Msg("! ItemUse: particle bone [%s] was not found in HUD [%s]",
            m_use_particles_bone.size() ? m_use_particles_bone.c_str() : "item root",
            m_hud_section.c_str());
        return;
    }

    // FALSE is required for looped effects: the controller owns and destroys
    // the particle together with the item-use animation.
    m_use_particles = CParticlesObject::Create(m_use_particles_name.c_str(), FALSE);
    m_use_particles->UpdateParent(transform, zero_vel);
    m_use_particles->Play(true);

    Msg("* ItemUse particles started: [%s]", m_use_particles_name.c_str());
}

void CItemUseController::UpdateUseParticles() {
    if (!m_use_particles)
        return;

    if (!m_use_particles->IsPlaying()) {
        StopUseParticles();
        return;
    }

    if (!g_player_hud) {
        StopUseParticles();
        return;
    }

    Fmatrix transform;
    if (!g_player_hud->controller_item_transform(
            transform, m_use_particles_bone.size() ? m_use_particles_bone.c_str() : NULL,
            m_use_particles_offset, m_use_particles_orientation)) {
        StopUseParticles();
        return;
    }

    m_use_particles->UpdateParent(transform, zero_vel);
}

void CItemUseController::StopUseParticles() {
    if (!m_use_particles)
        return;

    m_use_particles->Stop(FALSE);
    CParticlesObject::Destroy(m_use_particles);
}

void CItemUseController::SpawnTrash() {
    if (m_trash_spawned)
        return;

    if (!m_actor)
        return;

    if (!m_trash_section.size() || m_trash_count == 0) {
        return;
    }

    SpawnConsumableTrash(m_actor, m_trash_section, m_trash_count);

    m_trash_spawned = true;
}
