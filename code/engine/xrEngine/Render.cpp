#include "stdafx.h"
#include "render.h"

IRender_interface::~IRender_interface(){};

// ENGINE_API	IRender_interface*	Render		= NULL;

// resources
IRender_Light::~IRender_Light() { ::Render->light_destroy(this); }
IRender_Glow::~IRender_Glow() { ::Render->glow_destroy(this); }

// Ported by Ivan Danko, 2026-12-17, from Monolith MT (author themrdemonized; MT light.cpp light::destroy, r4.cpp
// CRender::OnFrame): the deferred delete of a light ( Render.h resptrcode_light ). The queue is MT's
// v_all_lights_dque; unlike MT it has a lock: in the window both the secondary thread and the main thread can let a
// light go.
// Перенесення з Monolith MT (автор themrdemonized; light.cpp light::destroy, r4.cpp CRender::OnFrame у MT) -
// Ivan Danko, 2026-12-17: відкладене видалення світла ( Render.h resptrcode_light ). Черга - v_all_lights_dque з MT;
// на відміну від MT вона має замок: у вікні світло можуть відпустити і другий потік, і головний.
#include <atomic>
#include <mutex>

static std::atomic<bool> light_window{false}; // the window is open ( device.cpp on_idle ) / вікно відкрите
static std::mutex light_dque_lock;             // guards light_dque / захищає light_dque
static xr_vector<IRender_Light*> light_dque;   // lights let go in the window / світло, відпущене у вікні

void resptrcode_light::mt_window(bool open) {
    if (open) {
        light_window = true;
        return;
    }
    light_window = false;
    xr_vector<IRender_Light*> dque;
    {
        std::lock_guard<std::mutex> lock(light_dque_lock);
        dque.swap(light_dque);
    }
    for (IRender_Light* L : dque)
        xr_delete(L);
}

void resptrcode_light::release_last(IRender_Light* L) {
    if (light_window) {
        L->set_active(false);
        std::lock_guard<std::mutex> lock(light_dque_lock);
        light_dque.push_back(L);
        return;
    }
    xr_delete(L);
}
