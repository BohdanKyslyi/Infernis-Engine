#pragma once

class CActor;
class IKinematics;

// A separate skinned wearable that follows either the HUD hands or the legs.
// It does not replace the source model or its animation tracks.
class CBackpackHudVisual {
public:
    CBackpackHudVisual(LPCSTR visual_line, bool hud_visual);
    ~CBackpackHudVisual();

    CBackpackHudVisual(const CBackpackHudVisual&) = delete;
    CBackpackHudVisual& operator=(const CBackpackHudVisual&) = delete;

    void Clear();
    void InvalidateBoneMap();
    void Render(CActor* actor, IKinematics* source, Fmatrix& transform);

private:
    void UpdateModel(CActor* actor);
    bool BindSkeleton(IKinematics* source);

    LPCSTR m_visual_line;
    bool m_hud_visual;
    shared_str m_item_section;
    shared_str m_visual_name;
    IKinematics* m_model = nullptr;
    IKinematics* m_source = nullptr;
    xr_vector<u16> m_bone_map;
    u64 m_default_visibility = 0;
    Fbox m_bind_bounds;
};
