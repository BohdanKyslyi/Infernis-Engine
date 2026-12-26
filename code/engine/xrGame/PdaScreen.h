#pragma once

struct attachable_hud_item;

// The screen is owned by the HUD, not the inventory PDA (which also exists on NPCs).
class CPdaScreen {
public:
    using DrawUI = void (__cdecl *)();
    static bool Enabled(LPCSTR section);
    bool Open(const attachable_hud_item* item);
    void Close();
    void Reset();
    bool Active() const { return m_draw != nullptr; }
    void Focus(bool down);
    void Click();
    void UpdatePose(attachable_hud_item& item, const shared_str& motion,
                    const Fmatrix& camera, Fmatrix& hands);
    bool Draw(const Frect& uv, DrawUI draw) const;

private:
    using DrawScreen = BOOL (__cdecl *)(const Fvector*, const Frect*, DrawUI);
    static DrawScreen Renderer();
    void UpdateMotion(const shared_str& motion);
    void PlayGesture(LPCSTR name);
    bool Corners(const attachable_hud_item& item, Fvector* world) const;

    DrawScreen m_draw = nullptr;
    u16 m_bone = u16(-1);
    Fvector m_bind[4] = {};
    Fvector m_world[4] = {};
    Fvector m_offset = {};
    float m_open = 0.f;
    float m_focus = 0.f;
    bool m_focused = false;
    bool m_requestFocus = false;
    bool m_requestClick = false;
    bool m_valid = false;
    u32 m_gestureStart = 0;
    u32 m_gestureTime = 0;
};
