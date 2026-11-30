#pragma once

class CCustomDetector;

#include "weapon.h"
#include "hudsound.h"
#include "ai_sounds.h"

class ENGINE_API CMotionDef;

//размер очереди считается бесконечность
//заканчиваем стрельбу, только, если кончились патроны
#define WEAPON_ININITE_QUEUE -1

class CController;

class CWeaponMagazined : public CWeapon {
private:
    typedef CWeapon inherited;

protected:
    //звук текущего выстрела
    shared_str m_sSndShotCurrent;
    bool m_has_breechblock_sound = false;
    bool m_has_shot_jam_sound = false;

    //дополнительная информация о глушителе
    LPCSTR m_sSilencerSmokeParticles;

    ESoundTypes m_eSoundShow;
    ESoundTypes m_eSoundHide;
    ESoundTypes m_eSoundShot;
    ESoundTypes m_eSoundEmptyClick;
    ESoundTypes m_eSoundReload;
    bool m_sounds_enabled;
    // General
    //кадр момента пересчета UpdateSounds
    u32 dwUpdateSounds_Frame;

protected:
    virtual void OnMagazineEmpty();

    virtual void switch2_Idle();
    virtual void switch2_Fire();
    virtual void switch2_Empty();
    virtual void switch2_Reload();
    virtual void switch2_Hiding();
    virtual void switch2_Hidden();
    virtual void switch2_Showing();

    virtual void OnShot();
    virtual LPCSTR ShotSound() const { return m_sSndShotCurrent.c_str(); }
    virtual bool JamPreventsShot() const { return false; }

    virtual void OnEmptyClick();

    virtual void OnAnimationEnd(u32 state);
    virtual void OnStateSwitch(u32 S);

    virtual void UpdateSounds();

    bool TryReload();

protected:
    virtual void ReloadMagazine();
    int GetAmmoMagSize() const override;
    virtual bool HasChamberRound() const { return m_chamber_round; }
    void ApplySilencerKoeffs();
    void ResetSilencerKoeffs();

    virtual void state_Fire(float dt);
    virtual void state_MagEmpty(float dt);
    virtual void state_Misfire(float dt);

public:
    CWeaponMagazined(ESoundTypes eSoundType = SOUND_TYPE_WEAPON_SUBMACHINEGUN);
    virtual ~CWeaponMagazined();

    virtual void Load(LPCSTR section);
    void LoadSilencerKoeffs();
    virtual CWeaponMagazined* cast_weapon_magazined() { return this; }

    virtual void SetDefaults();
    bool CanFireTelekinetically() const;
    const Fvector& TelekineticMuzzle();
    void FireTelekineticShot(CObject& shooter, const Fvector& pos, const Fvector& dir);

    virtual void FireStart();
    virtual void FireEnd();
    virtual void Reload();

    virtual void UpdateCL();
    virtual void net_Destroy();
    virtual void net_Export(NET_Packet& P);
    virtual void net_Import(NET_Packet& P);

    virtual void OnH_A_Chield();

    virtual bool Attach(PIItem pIItem, bool b_send_event);
    virtual bool Detach(const char* item_section_name, bool b_spawn_item);
    bool DetachScope(const char* item_section_name, bool b_spawn_item);
    bool IsAddonCompatible(PIItem addon) const;
    virtual bool CanAttach(PIItem pIItem);
    virtual bool CanDetach(const char* item_section_name);

    virtual void InitAddons();

    virtual bool Action(u16 cmd, u32 flags);
    bool IsAmmoAvailable();
    virtual void UnloadMagazine(bool spawn_ammo = true);
    bool RequestMagazineUnload(bool animate);
    enum class SilencerActionResult { UseDefault, Busy, Started };
    SilencerActionResult RequestSilencerAction(PIItem silencer, LPCSTR detach_section = nullptr);
    enum class DetectorTransition { Prepare, Draw, Finish };
    bool RequestDetectorTransition(DetectorTransition phase);
    bool RequestControllerAttack(CController& attacker);
    bool IsControllerAttackActive() const {
        return GetState() == eControllerAttack || GetNextState() == eControllerAttack;
    }
    float RechargeProgress() const;
    bool ImmediatelyRestoreDetector() const { return m_restore_detector_after_reload; }

    virtual bool GetBriefInfo(II_BriefInfo& info);

public:
    virtual bool SwitchMode();
    virtual bool SingleShotMode() { return 1 == m_iQueueSize; }
    virtual void SetQueueSize(int size);
    IC int GetQueueSize() const { return m_iQueueSize; };
    virtual bool StopedAfterQueueFired() { return m_bStopedAfterQueueFired; }
    virtual void StopedAfterQueueFired(bool value) { m_bStopedAfterQueueFired = value; }
    virtual float GetFireDispersion(float cartridge_k, bool for_crosshair = false);

protected:
    //максимальный размер очереди, которой можно стрельнуть
    int m_iQueueSize;
    int m_max_queue_size = 0;
    int EffectiveQueueSize() const;
    //количество реально выстреляных патронов
    int m_iShotNum;
    //после какого патрона, при непрерывной стрельбе, начинается отдача (сделано из-за Абакана)
    int m_iBaseDispersionedBulletsCount;
    //скорость вылета патронов, на которые не влияет отдача (сделано из-за Абакана)
    float m_fBaseDispersionedBulletsSpeed;
    //скорость вылета остальных патронов
    float m_fOldBulletSpeed;
    Fvector m_vStartPos, m_vStartDir;
    //флаг того, что мы остановились после того как выстреляли
    //ровно столько патронов, сколько было задано в m_iQueueSize
    bool m_bStopedAfterQueueFired;
    //флаг того, что хотя бы один выстрел мы должны сделать
    //(даже если очень быстро нажали на курок и вызвалось FireEnd)
    bool m_bFireSingleShot;
    //режимы стрельбы
    bool m_bHasDifferentFireModes;
    xr_vector<s8> m_aFireModes;
    int m_iCurFireMode;
    int m_iPrefferedFireMode;
    void ChangeFireMode(int step);
    shared_str m_fire_mode_motion;
    u32 m_fire_mode_duration = 0;
    float m_fBaseDispersionedBulletsTimeDelta = 0.f;
    float m_fSingleShotsTimeDelta = 0.f;
    float m_recharge_time = 0.f;
    u32 m_last_recharge_shot = 0;
    bool m_has_recharge_shot = false;
    bool m_telekinetic_flame_active = false;
    LPCSTR TelekineticRocketSection() const;

    float m_autoaim_time = 0.f;
    shared_str m_autoaim_modes;
    BOOL m_autoaim_only_alive = FALSE;
    BOOL m_autoaim_ignore_dead = FALSE;
    BOOL m_autoaim_cancel = FALSE;
    BOOL m_autoaim_after_release = FALSE;
    bool m_autoaim_waiting = false;
    bool m_autoaim_trigger_held = false;
    u32 m_autoaim_start_time = 0;

    float ActiveAutoAimTime();
    bool AutoAimAllowsShot(const Fvector& origin, const Fvector& direction, float wait);
    bool PlayHudActionSound(const shared_str& motion);
    shared_str MaskedHudMotion(LPCSTR motion, LPCSTR prefix) const;
    shared_str m_unload_motion;
    u32 m_unload_commit_time = 0;
    u32 m_unload_duration = 0;
    bool m_unload_committed = false;
    bool m_has_unload_sound = false;
    void StartMagazineUnload();
    void UpdateMagazineUnload();

    shared_str m_silencer_action_motion;
    shared_str m_silencer_to_detach;
    u32 m_silencer_detach_time = 0;
    u32 m_silencer_action_duration = 0;
    bool m_has_silencer_attach_sound = false;
    bool m_has_silencer_detach_sound = false;
    void StartSilencerAction();
    void UpdateSilencerAction();
    void UpdateMuzzleParticles();

    shared_str m_detector_transition_motion;
    DetectorTransition m_detector_transition_phase = DetectorTransition::Prepare;
    u32 m_detector_transition_duration = 0;
    bool m_has_detector_prepare_sound = false;
    bool m_has_detector_finish_sound = false;
    void StartDetectorTransition();
    void UpdateDetectorTransition();

    enum class ControllerPhase { Prepare, Recover, Shot, GrenadeShot };
    ControllerPhase m_controller_phase = ControllerPhase::Prepare;
    u16 m_controller_attacker = u16(-1);
    u32 m_controller_phase_start = 0;
    u32 m_controller_phase_duration = 0;
    shared_str m_controller_prepare_motion;
    bool m_has_controller_prepare_sound = false;
    bool m_has_controller_recovery_sound = false;
    shared_str ControllerMotion(LPCSTR base);
    u32 PlayControllerMotion(const shared_str& motion, LPCSTR fallback_sound);
    void StartControllerAttack();
    void UpdateControllerAttack();
    void FireControllerShot();
    void PlayMagazineShotEffects();
    void PlayMagazineShotSound();
    void StopCyclicShotSound();
    shared_str m_cyclic_shot_sound;

    s32 HudLockTime(LPCSTR prefix, LPCSTR motion) const;
    bool PlayMagazineReloadMotion(const shared_str& motion, BOOL mix);
    void CommitMagazineReload();
    void UpdateMagazineReloadTiming();
    bool m_timed_magazine_reload = false;
    bool m_magazine_reload_committed = false;
    bool m_restore_detector_after_reload = false;
    u32 m_magazine_reload_commit_time = 0;
    u32 m_magazine_reload_end_time = 0;

    bool PlayTimedHudTransition(const shared_str& motion);
    bool IsHudTransitionLocked() const;
    bool HandleTimedFireInput(u32 flags);
    bool ShouldDelayAimExit();
    bool DeferAimExit() override;
    void UpdateTimedHudInput();
    shared_str SprintTransitionMotion(bool entering) const;
    bool TryPlaySprintTransition(u32 movement);
    shared_str m_timed_hud_motion;
    u32 m_hud_transition_start = 0;
    u32 m_hud_transition_lock = 0;
    bool m_deferred_hud_shot = false;
    bool m_deferred_aim_exit = false;
    bool m_fire_press_blocked_by_aim = false;
    bool IsEnteringAim();
    bool HasFireActionInProgress();

    //переменная блокирует использование
    //только разных типов патронов
    bool m_bLockType;
    bool m_chamber_round;
    bool m_gunslinger_movement_idles = false;
    float m_upgrade_scope_zoom = 0.f;
    float m_upgrade_ironsight_zoom = 0.f;
    u32 m_previous_hud_movement = 0;
    int m_reload_target_capacity;
    xr_vector<shared_str> m_ammo_capacity_upgrades;
    int AmmoCapacity(u8 ammo_type) const;

public:
    virtual void OnZoomIn();
    virtual void OnZoomOut();
    void OnNextFireMode();
    void OnPrevFireMode();
    bool HasFireModes() { return m_bHasDifferentFireModes; };
    virtual int GetCurrentFireMode() { return m_aFireModes[m_iCurFireMode]; };

    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);

protected:
    void OnUpgradeHudChanged() override;
    shared_str WeaponActionMotion(LPCSTR base) const override;
    int FireModeForHudBones() const override { return GetQueueSize(); }
    virtual bool install_upgrade_impl(LPCSTR section, bool test);

protected:
    virtual bool AllowFireWhileWorking() { return false; }

    //виртуальные функции для проигрывания анимации HUD
    virtual void PlayAnimShow();
    virtual void PlayAnimHide();
    virtual void PlayAnimReload();
    virtual void PlayAnimIdle();
    virtual void PlayAnimIdleMoving();
    virtual void PlayAnimIdleSprint();
    virtual void PlayAnimBore();
    virtual void PlayAnimShoot();
    virtual void PlayReloadSound();
    LPCSTR ReloadMotion(bool launcher = false) const;
    LPCSTR ReloadSound() const;
    LPCSTR OptionalHudMotion(LPCSTR preferred, LPCSTR fallback) const;
    bool IsLastRoundJam() const;
    bool IsReloadAmmoChange() const;
    CCustomDetector* ReloadDetector() const;
    shared_str DetectorReloadMotion(CCustomDetector* detector) const;
    shared_str AmmoChangeReloadMotion(LPCSTR suffix, CCustomDetector* detector = nullptr) const;
    LPCSTR ShootMotion(LPCSTR fallback) const;
    virtual LPCSTR StateMotion(LPCSTR normal, LPCSTR empty, LPCSTR jammed) const;
    void PlayDryFireMotion(LPCSTR normal, LPCSTR aimed);
    virtual shared_str SelectDryFireMotion(LPCSTR normal, LPCSTR aimed) const;
    virtual shared_str HudStateVariant(LPCSTR base, LPCSTR fallback) const;
    bool IsAimTransitionPlaying() const;
    bool RollForLightMisfire() const;
    void PlayLightMisfire();
    virtual void PlayAnimAim();
    void PlayAimTransition(bool entering);
    bool IsRecoveringFromShot() const;
    bool CanPlayHipIdleDuringRecharge();
    void UpdateGunslingerMovementIdle();
    shared_str GunslingerMovementIdle(u32 movement) const;
    BOOL MixShootMotion() const;
    void PlayFireMotion(const shared_str& motion);

    virtual int ShotsFired() { return m_iShotNum; }
    virtual float GetWeaponDeterioration();

    virtual void FireBullet(const Fvector& pos, const Fvector& dir, float fire_disp,
                            const CCartridge& cartridge, u16 parent_id, u16 weapon_id,
                            bool send_hit);
};
