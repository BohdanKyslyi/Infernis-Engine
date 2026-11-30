#pragma once

#include "HudSound.h"

class CActor;
class CInventoryItem;
class CParticlesObject;
class CCustomMonster;
class CWeapon;
class CWeaponKnife;
class CTorch;

class CItemUseController {
public:
    explicit CItemUseController(CActor* actor);
    ~CItemUseController();

    bool Start(CInventoryItem* item);
    // Starts native harvesting for a configured mutant corpse. If the global
    // animation is disabled or invalid, the loot is collected immediately.
    bool StartMutantLoot(CCustomMonster* monster);
    bool StartQuickKnife(CWeaponKnife* knife);
    // Delays the real ownership event until a left-hand HUD animation reaches
    // its configured action_timing. The active weapon stays attached.
    bool StartPickup(CInventoryItem* item);
    // Keep automatically equipped pickup items in the ruck until the pickup
    // HUD has detached. The request also covers a delayed ownership event.
    bool IsPickupEquipmentPending(const CInventoryItem* item, u16 slot_id) const;
    // Cleans the accumulated screen raindrops at the configured point of an
    // optional left-hand HUD animation. The active weapon stays attached.
    bool StartRainWipe();
    // Delays a headlamp or night-vision toggle until the left hand reaches the
    // configured action_timing. Returning false keeps the vanilla immediate
    // toggle available as a fallback.
    bool StartEquipmentToggle(CTorch* torch, bool night_vision);

    // Persistent controller-owned HUD lifecycle used by interfaces such as
    // PDA and backpack. Connecting those interfaces is intentionally kept
    // outside the controller.
    bool StartHudAnimation(const shared_str& hud_section, bool allow_inventory = false);
    // One-shot controller-owned HUD animation used by equipment dressing.
    // Only anm_show/snd_show are played; anm_idle and anm_hide are ignored.
    bool StartHudAnimationOnce(const shared_str& hud_section);
    bool StartMonsterHitReaction(LPCSTR animation_group);
    bool StartSelfExtinguish();
    bool IsSelfExtinguishing() const;
    bool IsHealing() const;
    void RequestHudAnimationHide();
    bool IsHudAnimationActive() const;
    bool IsHudAnimationIdle() const;
    bool CanUseConsumables() const;
    bool TryQueueConsumable(CInventoryItem* item);
    bool QueueHudAnimationOnce(const shared_str& hud_section,
                               bool refresh_outfit_hud = false);
    bool TryQueueHudAnimationOnce(const shared_str& hud_section);
    bool DeferOutfitHudRefresh();
    bool IsOutfitHudRefreshPending() const { return m_outfit_hud_refresh_pending; }

    void Update(float dt);
    void Cancel();
    void Finish();

    bool IsActive() const { return m_active; }
    bool HasWeaponHudAction() const;
    bool IsBusy() const {
        return m_active || m_deferred_hud_animation_section.size() ||
               m_pickup_equipment_id != u16(-1);
    }
    bool IsWeaponLocked() const { return m_active; }
    bool IsMovementLocked() const { return m_active && m_block_movement; }

private:
    enum EControllerMode {
        eControllerModeNone,
        eControllerModeConsumable,
        eControllerModeHudAnimation,
        eControllerModeHudAnimationOneShot,
        eControllerModeMutantLoot,
        eControllerModeQuickKnife,
        eControllerModePickup,
        eControllerModeRainWipe,
        eControllerModeEquipmentToggle,
    };

    enum EHudAnimationPhase {
        eHudAnimationNone,
        eHudAnimationShow,
        eHudAnimationIdle,
        eHudAnimationBlowout,
        eHudAnimationHide,
    };

    void Reset();
    void ApplyPendingOutfitHudRefresh();

    bool StartHudAnimationInternal(const shared_str& hud_section,
                                   bool allow_inventory, bool one_shot, bool show_only = false);
    bool CanQueueAfterHudHide() const;

    bool ResolveConsumableAnimation(CInventoryItem* item, shared_str& item_section,
                                    shared_str& use_section, shared_str& state_section,
                                    shared_str& hud_section) const;
    bool UsesExoItemAnimations() const;
    u32 ResolveConsumableActionTime() const;

    bool CanStartAnimation();
    void BeginAnimation();

    bool PlayHudAnimationMotion(LPCSTR motion_name, EHudAnimationPhase phase, BOOL mix_in,
                                shared_str* played_motion_name = NULL);
    void BeginHudAnimationIdle();
    void BeginHudAnimationHide();
    void UpdateHudAnimation();
    bool IsHudBlowoutActive() const;
    void BeginHudBlowout();
    bool m_hud_blowout_played = false;
    bool m_hud_show_only = false;
    float m_burn_restore_rate = 0.f;
    void UpdateMutantLootAnimation();
    void UpdateQuickKnifeAnimation();
    void UpdatePickupAnimation();
    void UpdatePickupEquipment();
    void UpdateRainWipeAnimation();
    void UpdateEquipmentToggleAnimation();

    CCustomMonster* MutantLootTarget() const;
    bool ApplyMutantLootEffect();
    void ApplyMutantLootParticle();
    void ReleaseMutantLootReservation();
    bool CompleteMutantLootImmediately(CCustomMonster* monster);
    bool ApplyQuickKnifeEffect();
    bool ApplyPickupEffect();
    bool ApplyRainWipeEffect();
    bool ApplyEquipmentToggleEffect();
    CWeapon* EquipmentToggleWeapon() const;
    void BeginWeaponEquipmentToggle();
    void StopWeaponEquipmentToggle();
    bool CanStartLeftHandAnimation();
    void RestoreLeftHandDetector(u16 detector_id, bool restore_detector);
    void PrepareLeftHandDetector();

    void LockActor(bool hide_weapon = true);
    void UnlockActor();

    void LoadControllerEffects();
    void ApplyUiVisibility();
    void RestoreUiVisibility();

    void StartPPEffect();
    void UpdatePPEffect();
    void StopPPEffect();

    void LoadAnimSound();
    void PlayHudAnimationSound(LPCSTR sound_line, LPCSTR section = nullptr);
    void PlayAnimSound();
    void StopAnimSound();
    void DestroyAnimSound();

    shared_str FindConfigSection(LPCSTR line) const;

    void StartCameraEffector(const shared_str& played_motion_name);
    void StopCameraEffector();

    void LoadUseParticles();
    void StartUseParticles();
    void UpdateUseParticles();
    void StopUseParticles();

    void SpawnTrash();

    void LoadStopFunction();
    void CallStopFunction(const shared_str& function_name);

private:
    CActor* m_actor;
    CInventoryItem* m_item;

    shared_str m_item_section;
    shared_str m_use_section;
    shared_str m_state_section;
    shared_str m_hud_section;

    u32 m_start_time;
    u32 m_action_time;
    u32 m_animation_duration;

    bool m_active;
    bool m_effect_applied;

    EControllerMode m_controller_mode;
    EHudAnimationPhase m_hud_animation_phase;
    bool m_hud_animation_hide_requested;
    bool m_hud_animation_allow_inventory;
    u16 m_mutant_loot_target_id;
    u16 m_quick_knife_id;
    u16 m_pickup_target_id;
    // These fields survive Reset(): ownership can arrive after Finish() or
    // Cancel(). Only UpdatePickupEquipment() consumes the pending placement.
    u16 m_pickup_equipment_id = u16(-1);
    u16 m_pickup_equipment_slot = u16(-1);
    u32 m_pickup_equipment_request_time = 0;
    u16 m_equipment_toggle_target_id;
    u16 m_equipment_toggle_weapon_id = u16(-1);
    shared_str m_equipment_toggle_weapon_motion;
    bool m_equipment_toggle_donor_item = false;
    bool m_equipment_toggle_night_vision;
    bool m_equipment_toggle_state;
    u16 m_left_hand_detector_id;
    bool m_restore_left_hand_detector;
    u32 m_mutant_loot_particle_time;
    bool m_mutant_loot_particle_enabled;
    bool m_mutant_loot_particle_started;
    u16 m_queued_consumable_id;
    shared_str m_deferred_hud_animation_section;
    shared_str m_queued_hud_animation_section;
    bool m_outfit_hud_refresh_pending;
    bool m_block_movement;
    shared_str m_function_on_stop;

    // Optional controller-wide presentation settings. UI visibility is
    // restored to the state that existed before this controller acquired it.
    bool m_disable_ui;
    bool m_ui_hidden;
    bool m_prev_game_indicators_shown;
    bool m_prev_crosshair_shown;

    // Optional one-shot postprocess. Its timer is relative to the first HUD
    // motion, not to the current show/idle/hide phase.
    shared_str m_ppe_effect;
    u32 m_ppe_effect_timer;
    u32 m_controller_animation_start_time;
    bool m_ppe_effect_started;

    //
    // Item use state.
    //
    bool m_waiting_for_weapon_hide;
    bool m_actor_locked;
    bool m_weapon_hide_locked;

    //
    // Не хочемо випадково розблокувати inventory,
    // якщо його до нас заблокувала інша система.
    //
    bool m_prev_inventory_disabled;

    //
    // Cached trash recipe of the CURRENT use.
    //
    // Must survive after ApplyEat(), because the source item
    // can already be empty/destroying before animation Finish().
    //
    shared_str m_trash_section;
    u32 m_trash_count;
    bool m_trash_spawned;

    HUD_SOUND_ITEM m_anim_sound;
    bool m_anim_sound_loaded;

    // Optional camera animation played together with the consumable HUD motion.
    bool m_camera_effector_started;

    // Optional HUD particle attached to the temporary item (for example,
    // cigarette smoke). Times are relative to the consumable animation start.
    shared_str m_use_particles_name;
    shared_str m_use_particles_bone;
    Fvector m_use_particles_offset;
    Fvector m_use_particles_orientation;
    u32 m_use_particles_start_time;
    u32 m_use_particles_stop_time;
    CParticlesObject* m_use_particles;
    bool m_use_particles_started;
};
