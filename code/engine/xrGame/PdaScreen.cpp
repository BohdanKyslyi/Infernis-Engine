#include "stdafx.h"
#include "PdaScreen.h"
#include "player_hud.h"
#include "actor.h"
#include "level.h"
#include "xrRender/UIRender.h"
#include "../xrEngine/CustomHud.h"
#include <cmath>

extern ENGINE_API float psHUD_FOV;

namespace {
constexpr LPCSTR keys[] = {"pda_screen_tl", "pda_screen_tr", "pda_screen_br", "pda_screen_bl"};

float approach(float value, bool up, float seconds) {
    value += (up ? 1.f : -1.f) * Device.fTimeDelta / seconds;
    clamp(value, 0.f, 1.f);
    return value;
}

float smooth(float t) { return t * t * (3.f - 2.f * t); }
}

// A versioned export keeps the shared render interfaces compatible with older DLLs.
CPdaScreen::DrawScreen CPdaScreen::Renderer() {
    if (!UIRender)
        return nullptr;
    HMODULE module = nullptr;
    const void* table = *reinterpret_cast<void* const*>(UIRender);
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(table), &module))
        return nullptr;
    FARPROC api = GetProcAddress(module, "xrPdaScreenV1");
    if (!api)
        api = GetProcAddress(module, "_xrPdaScreenV1");
    return reinterpret_cast<DrawScreen>(api);
}

bool CPdaScreen::Enabled(LPCSTR section) {
    if (!section || !pSettings->section_exist("items_animations") ||
        !READ_IF_EXISTS(pSettings, r_bool, "items_animations", "enable_3d_pda", false))
        return false;
    LPCSTR hud = READ_IF_EXISTS(pSettings, r_string, "items_animations", "pda_hud", nullptr);
    if (!hud || !hud[0] || xr_strcmp(section, hud) || !pSettings->line_exist(section, "pda_screen_bone"))
        return false;
    for (LPCSTR key : keys)
        if (!pSettings->line_exist(section, key))
            return false;
    return Renderer() != nullptr;
}

bool CPdaScreen::Open(const attachable_hud_item* item) {
    Reset();
    if (!item || !item->m_model || !Enabled(item->m_sect_name.c_str()))
        return false;
    LPCSTR section = item->m_sect_name.c_str();
    LPCSTR bone = pSettings->r_string(section, "pda_screen_bone");
    if (!bone || !bone[0])
        return false;
    m_bone = item->m_model->LL_BoneID(bone);
    if (m_bone == u16(-1))
        return false;
    for (int i = 0; i != 4; ++i) {
        Fvector& v = m_bind[i];
        LPCSTR line = pSettings->r_string(section, keys[i]);
        if (!line || sscanf(line, "%f , %f , %f", &v.x, &v.y, &v.z) != 3 ||
            !std::isfinite(v.square_magnitude()) || v.square_magnitude() > 4.f)
            return false;
    }
    const float h = m_bind[0].distance_to(m_bind[3]);
    const float w = m_bind[0].distance_to(m_bind[1]);
    if (h < 0.01f || w < 0.01f || h > 0.5f || w > 0.5f)
        return false;
    // Reject folded, collinear and repeated corners instead of trapping input
    // inside an invisible dialog when a HUD pack has a malformed screen.
    Fvector normal;
    for (int i = 0; i != 4; ++i) {
        Fvector a, b, n;
        a.sub(m_bind[(i + 1) % 4], m_bind[i]);
        b.sub(m_bind[(i + 2) % 4], m_bind[(i + 1) % 4]);
        n.crossproduct(a, b);
        if (!i)
            normal = n;
        if (normal.dotproduct(n) <= 1e-10f)
            return false;
    }
    // The actor has already updated this frame. Seed the corners now to avoid
    // showing one full-screen frame before the next player_hud::update.
    m_valid = Corners(*item, m_world);
    if (!m_valid)
        return false;
    m_draw = Renderer();
    return Active();
}

void CPdaScreen::Close() {
    if (m_draw)
        m_draw(nullptr, nullptr, nullptr);
    m_draw = nullptr;
    m_valid = false;
}

void CPdaScreen::Reset() {
    Close();
    *this = CPdaScreen{};
}

void CPdaScreen::PlayGesture(LPCSTR name) {
    if (g_player_hud->has_controller_motion(name)) {
        m_gestureTime = g_player_hud->play_controller_motion(name, TRUE);
        m_gestureStart = Device.dwTimeGlobal;
    }
}

void CPdaScreen::Focus(bool down) {
    m_requestFocus = down;
}

void CPdaScreen::Click() {
    m_requestClick = true;
}

void CPdaScreen::UpdateMotion(const shared_str& motion) {
    // The persistent item controller owns show, hide and emission interruptions.
    const bool click = m_requestClick;
    m_requestClick = false;
    if (motion == "anm_blowout" || motion == "anm_hide" || motion == "anm_hide_emerg") {
        m_gestureTime = 0;
        return;
    }
    if (m_requestFocus != m_focused) {
        m_focused = m_requestFocus;
        m_gestureTime = 0;
        PlayGesture(m_focused ? "anm_pda_focus_in" : "anm_pda_focus_out");
    }
    if (m_gestureTime && Device.dwTimeGlobal - m_gestureStart < m_gestureTime)
        return;
    m_gestureTime = 0;
    if (click) {
        PlayGesture(m_focused ? "anm_pda_focus_click" : "anm_pda_click");
        if (m_gestureTime)
            return;
    }
    LPCSTR idle = "anm_idle";
    if (m_focused && g_player_hud->has_controller_motion("anm_pda_focus"))
        idle = "anm_pda_focus";
    else if (!m_focused && Actor() && Actor()->AnyMove() && g_player_hud->has_controller_motion("anm_pda_walk"))
        idle = "anm_pda_walk";
    if (motion != idle && g_player_hud->has_controller_motion(idle))
        g_player_hud->play_controller_motion(idle, TRUE);
}

bool CPdaScreen::Corners(const attachable_hud_item& item, Fvector* world) const {
    if (!item.m_model || m_bone >= item.m_model->LL_BoneCount() ||
        !item.m_model->LL_GetBoneVisible(m_bone))
        return false;
    // The points are mesh-space vertices. Use the same inverse-bind correction as skinning.
    Fmatrix model;
    model.mul_43(item.m_item_transform, item.m_model->LL_GetTransform_R(m_bone));
    for (int i = 0; i != 4; ++i)
        model.transform_tiny(world[i], m_bind[i]);
    return true;
}

void CPdaScreen::UpdatePose(attachable_hud_item& item, const shared_str& motion,
                            const Fmatrix& camera, Fmatrix& hands) {
    if (!Active() && m_open <= 0.f)
        return;
    m_open = approach(m_open, Active(), 0.22f);
    m_focus = approach(m_focus, m_focused, 0.25f);
    m_valid = false;
    if (Active()) {
        UpdateMotion(motion);
        if (!Corners(item, m_world))
            return;
        Fvector center = {};
        for (const Fvector& corner : m_world)
            center.add(corner);
        center.mul(0.25f);
        center.sub(camera.c);
        const float h = m_bind[0].distance_to(m_bind[3]);
        const float w = m_bind[0].distance_to(m_bind[1]);
        const float fill = 0.56f + 0.24f * smooth(m_focus);
        const float tangent = std::tan(deg2rad(psHUD_FOV * Device.fFOV) * 0.5f);
        if (!(tangent > EPS_S) || !std::isfinite(tangent))
            return;
        // Fit both axes, including 4:3 and ultrawide. Translate hands and device
        // together so a custom HUD FOV does not change the apparent reading size.
        const float distance = std::max(h, w * Device.fASPECT) / (2.f * fill * tangent);
        m_offset.set(-center.dotproduct(camera.i), -center.dotproduct(camera.j),
                     distance - center.dotproduct(camera.k));
        m_valid = true;
    }
    Fvector shift;
    camera.transform_dir(shift, m_offset);
    shift.mul(smooth(m_open));
    hands.c.add(shift);
    item.m_item_transform.c.add(shift);
    if (m_valid)
        for (Fvector& corner : m_world)
            corner.add(shift);
}

bool CPdaScreen::Draw(const Frect& uv, DrawUI draw) const {
    if (!Active() || !m_valid || !Actor() || !Actor()->HUDview() || !Actor()->g_Alive() ||
        Level().CurrentViewEntity() != Actor() || !psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2))
        return false;
    Fvector screen[4];
    const float tangent = std::tan(deg2rad(psHUD_FOV * Device.fFOV) * 0.5f);
    for (int i = 0; i != 4; ++i) {
        Fvector v;
        Device.mView.transform_tiny(v, m_world[i]);
        if (!(v.z > EPS_S && tangent > EPS_S))
            return false;
        const float k = 1.f / (v.z * tangent);
        screen[i].set((1.f + v.x * k * Device.fASPECT) * Device.dwWidth * 0.5f,
                      (1.f - v.y * k) * Device.dwHeight * 0.5f, v.z);
    }
    return !!m_draw(screen, &uv, draw);
}
