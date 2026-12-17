////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder.cpp
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "ai_space.h"
#include "script_engine.h"
#include "script_binder.h"
#include "xrServer_Objects_ALife.h"
#include "script_binder_object.h"
#include "script_game_object.h"
#include "gameobject.h"
#include "level.h"
// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the frame parts
// Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини кадру
#include "../xrEngine/frame_parts.h"

// comment next string when commiting
//#define DBG_DISABLE_SCRIPTS

// Written by Ivan Danko, 2026-12-09: ruler N-1 "the spawn script split" ( plan "3+" ). Ruler N-0 showed that the script binder's
// net_spawn takes 60..69 % of a spawn burst ( one NPC 7..20 ms ). While "g_spawn_lua_ruler 1" each net_spawn of a
// script binder gets a Lua call / return hook ( only when no other hook is set, e.g. the Lua workbench ): every Lua
// function it calls is timed from its call to its return; the binder's net_spawn and the two levels below it are kept
// by function. LuaJIT 2.0.4 ( 3rd-party\luajit\src\lj_dispatch.c ): a call event comes for every function, a return
// event only for Lua functions, both with the frame's stack slot ( ar->i_ci ), so a call or a return closes every open
// call at its slot and deeper ( tail calls and C functions never say their return ). A net_spawn of 2 ms or more gets
// its lines: "~ Spawn script split" ( the object, the time with the hook's own cost ) and "~   N." ( the 8 slowest
// functions: the file, the line, the name, ms, calls ). Only measured: the same game; the hook slows the measured
// net_spawn, so the A / B of the spawn spread runs with this ruler off.
// Написано (Ivan Danko, 2026-12-09): замір N-1 "склад скрипту появи" ( план "3+" ). Замір N-0 показав, що net_spawn скриптового
// біндера забирає 60..69 % сплеску появи ( один NPC 7..20 мс ). Поки "g_spawn_lua_ruler 1", кожен net_spawn
// скриптового біндера отримує гачок викликів і повернень Lua ( лише коли іншого гачка немає, напр. Lua workbench ):
// кожна функція Lua, яку він викликає, вимірюється від виклику до повернення; net_spawn біндера й два рівні під ним
// зберігаються за функціями. LuaJIT 2.0.4 ( 3rd-party\luajit\src\lj_dispatch.c ): подія виклику приходить для кожної
// функції, подія повернення - лише для функцій Lua, обидві зі слотом стека кадру ( ar->i_ci ), тож виклик або
// повернення закриває кожен відкритий виклик на своєму слоті й глибше ( хвостові виклики та функції C не повідомляють
// про повернення ). net_spawn від 2 мс отримує рядки: "~ Spawn script split" ( об'єкт, час разом із ціною гачка ) і
// "~   N." ( 8 найповільніших функцій: файл, рядок, ім'я, мс, виклики ). Лише замір: та сама гра; гачок сповільнює
// виміряний net_spawn, тож A / B розподілу появи йде з цим заміром вимкненим.
int g_spawn_lua_ruler = 0;

// Written by Ivan Danko, 2026-12-11: the death-freeze fix "net_Relcase" ( below ). 1 = a scripted object skips the
// Lua net_Relcase call when its Lua class has no net_Relcase of its own ( luabind would run the empty C++ default );
// 0 = the old way, the call every time. Console: g_relcase_lua_skip ( console_commands.cpp ).
// Створено (Ivan Danko, 2026-12-11): виправлення фризу смерті "net_Relcase" ( нижче ). 1 = об'єкт зі скриптом
// пропускає виклик net_Relcase у Lua, коли його клас Lua не має власного net_Relcase ( luabind запустив би порожню
// функцію C++ ); 0 = старий шлях, виклик щоразу. Консоль: g_relcase_lua_skip ( console_commands.cpp ).
int g_relcase_lua_skip = 1;

// Written by Ivan Danko, 2026-12-12: ruler S1 "the sound theme split" ( his word 2026-12-12 ~06:16 ). Ruler N-1
// ( run 95 ) showed that the Lua sound_theme.init_npc_sound takes 86-89 % of each NPC net_spawn ( 7.8-10.9 ms ).
// While a measured net_spawn runs ( "g_spawn_lua_ruler 1", spawn_lua_ruler_scope below ), its thread is kept in
// g_slr_cpp_thread, and the C++ parts called from its Lua are timed: 0 = CSoundPlayer::add ( sound_player.cpp ),
// 1 = the search in the sound collection storage and 2 = a new sound collection ( sound_collection_storage.cpp,
// both inside 0 ), 3 = Lua FS exist ( fs_registrator_script.cpp ), 4 = the sound prefix set from Lua
// ( script_game_object3.cpp ). One more line "~   C++:" after "~ Spawn script split". Other threads and the time
// with no measured net_spawn: one compare, no timing.
// Написано (Ivan Danko, 2026-12-12): замір S1 "розклад звукових тем" ( його слово 2026-12-12 ~06:16 ). Замір N-1
// ( прогін 95 ) показав, що Lua sound_theme.init_npc_sound займає 86-89 % net_spawn кожного NPC. Поки йде
// виміряний net_spawn, його потік зберігається в g_slr_cpp_thread, і частини C++, які викликає його Lua,
// вимірюються: 0 = CSoundPlayer::add, 1 = пошук у сховищі звукових колекцій, 2 = нова колекція ( обидва
// всередині 0 ), 3 = Lua FS exist, 4 = префікс звуку з Lua. Ще один рядок "~   C++:" після "~ Spawn script split".
u32 g_slr_cpp_thread = 0;
u64 g_slr_cpp_ticks[5] = {};
u32 g_slr_cpp_calls[5] = {};
u32 g_slr_cpp_storage = 0; // the largest storage size seen / найбільший розмір сховища

// the start of a timed part: the time now on the measured thread, else 0 / початок частини: час на потоці заміру
u64 slr_cpp_now() { return g_slr_cpp_thread && g_slr_cpp_thread == GetCurrentThreadId() ? CPU::QPC() : 0; }

// the end of a timed part ( a start of 0 = not measured ) / кінець частини ( початок 0 = без заміру )
void slr_cpp_add(u32 what, u64 start) {
    if (!start || what >= 5)
        return;
    g_slr_cpp_ticks[what] += CPU::QPC() - start;
    g_slr_cpp_calls[what]++;
}

// the storage size at a search on the measured thread / розмір сховища під час пошуку на потоці заміру
void slr_cpp_storage(u32 size) {
    if (g_slr_cpp_thread && g_slr_cpp_thread == GetCurrentThreadId() && size > g_slr_cpp_storage)
        g_slr_cpp_storage = size;
}

namespace {
const u32 slr_max_open = 512;
const u32 slr_max_recs = 160;
const u32 slr_keep_depth = 2; // net_spawn ( 0 ) and two levels below it / net_spawn ( 0 ) і два рівні під ним

struct slr_open {
    int slot;
    u32 rec; // u32(-1) = deeper than kept / глибше, ніж зберігається
    u64 start;
};

struct slr_rec {
    const char* source; // the chunk's source string / рядок джерела фрагмента
    int line;
    u32 depth;
    u32 calls;
    u64 ticks;
    string128 name;
};

lua_State* slr_L = nullptr; // the measured state, set only inside a measured net_spawn / лише всередині заміру
slr_open slr_stack[slr_max_open];
u32 slr_top = 0;
slr_rec slr_recs[slr_max_recs];
u32 slr_count = 0;
u32 slr_lost = 0;

// the calls at this stack slot and deeper end ( a return; a call at a slot ends the calls there that never said their
// return )
// виклики на цьому слоті стека й глибше завершуються ( повернення; виклик на слоті завершує там виклики, що не
// повідомили про повернення )
void slr_close(int slot, u64 now) {
    while (slr_top && slr_stack[slr_top - 1].slot >= slot) {
        const slr_open& o = slr_stack[--slr_top];
        if (o.rec != u32(-1))
            slr_recs[o.rec].ticks += now - o.start;
    }
}

// the record of a Lua function at this depth ( a new one gets its name ) / запис функції Lua на цій глибині
u32 slr_find(lua_State* L, lua_Debug* ar, u32 depth) {
    for (u32 i = 0; i < slr_count; ++i)
        if (slr_recs[i].source == ar->source && slr_recs[i].line == ar->linedefined && slr_recs[i].depth == depth)
            return i;
    if (slr_count >= slr_max_recs) {
        ++slr_lost;
        return u32(-1);
    }
    slr_rec& r = slr_recs[slr_count];
    r.source = ar->source;
    r.line = ar->linedefined;
    r.depth = depth;
    r.calls = 0;
    r.ticks = 0;
    const char* name = lua_getinfo(L, "n", ar) && ar->name ? ar->name : "?";
    xr_sprintf(r.name, "%s:%d %s", ar->short_src, r.line, name);
    return slr_count++;
}

void slr_hook(lua_State* L, lua_Debug* ar) {
    if (L != slr_L)
        return; // another coroutine's stack / стек іншої співпрограми
    const u64 now = CPU::QPC();
    const int slot = ar->i_ci;
    slr_close(slot, now);
    if (ar->event != LUA_HOOKCALL || slr_top >= slr_max_open)
        return;
    if (!lua_getinfo(L, "S", ar) || ar->what[0] == 'C')
        return; // Lua functions only / лише функції Lua
    const u32 rec = slr_top <= slr_keep_depth ? slr_find(L, ar, slr_top) : u32(-1);
    if (rec != u32(-1))
        slr_recs[rec].calls++;
    slr_stack[slr_top++] = {slot, rec, now};
}

double slr_ms(u64 ticks) { return CPU::qpc_freq ? double(ticks) * 1000.0 / double(CPU::qpc_freq) : 0.0; }

// one measured net_spawn: the hook set before it and taken off after it, then its lines
// один виміряний net_spawn: гачок ставиться перед ним і знімається після нього, потім його рядки
struct spawn_lua_ruler_scope {
    lua_State* L = nullptr;
    u64 start = 0;
    CGameObject* object;
    explicit spawn_lua_ruler_scope(CGameObject* o) : object(o) {
        if (!g_spawn_lua_ruler || slr_L)
            return; // off, or a measured net_spawn already runs / вимкнено, або виміряний net_spawn уже йде
        lua_State* S = ai().script_engine().lua();
        if (!S || lua_gethook(S))
            return; // another hook keeps its place / інший гачок лишається на своєму місці
        L = S;
        slr_L = S;
        slr_top = 0;
        slr_count = 0;
        slr_lost = 0;
        // ruler S1 ( above ): the C++ parts of this net_spawn timed from here / замір S1: частини C++ звідси
        g_slr_cpp_thread = GetCurrentThreadId();
        g_slr_cpp_storage = 0;
        for (u32 i = 0; i < 5; ++i) {
            g_slr_cpp_ticks[i] = 0;
            g_slr_cpp_calls[i] = 0;
        }
        start = CPU::QPC();
        lua_sethook(S, slr_hook, LUA_MASKCALL | LUA_MASKRET, 0);
    }
    ~spawn_lua_ruler_scope() {
        if (!L)
            return;
        lua_sethook(L, nullptr, 0, 0);
        const u64 now = CPU::QPC();
        g_slr_cpp_thread = 0; // ruler S1: no more timing / замір S1: далі без заміру
        slr_close(-1, now);
        slr_L = nullptr;
        const double ms = slr_ms(now - start);
        if (ms < 2.0)
            return;
        Msg("~ Spawn script split: %s ( %s ) net_spawn %.1f ms with the measure's own cost, %u functions kept%s",
            object ? object->cName().c_str() : "?", object ? object->cNameSect().c_str() : "?", ms, slr_count,
            slr_lost ? ", the table was full" : "");
        u32 order[slr_max_recs];
        for (u32 i = 0; i < slr_count; ++i)
            order[i] = i;
        std::sort(order, order + slr_count, [](u32 a, u32 b) { return slr_recs[a].ticks > slr_recs[b].ticks; });
        u32 shown = 0;
        for (u32 i = 0; i < slr_count && shown < 8; ++i) {
            const slr_rec& r = slr_recs[order[i]];
            if (!r.depth)
                continue; // net_spawn itself = the line above / сам net_spawn = рядок вище
            ++shown;
            Msg("~   %u. depth %u: %s - %.1f ms, %u calls", shown, r.depth, r.name, slr_ms(r.ticks), r.calls);
        }
        // ruler S1 ( above ): the C++ parts of this net_spawn / замір S1: частини C++ цього net_spawn
        Msg("~   C++: CSoundPlayer::add %u calls %.2f ms ( of it: storage search %u calls %.2f ms, up to %u entries; "
            "new collections %u, %.2f ms ) | Lua FS exist %u calls %.2f ms | sound prefix set %u calls %.2f ms",
            g_slr_cpp_calls[0], slr_ms(g_slr_cpp_ticks[0]), g_slr_cpp_calls[1], slr_ms(g_slr_cpp_ticks[1]),
            g_slr_cpp_storage, g_slr_cpp_calls[2], slr_ms(g_slr_cpp_ticks[2]), g_slr_cpp_calls[3],
            slr_ms(g_slr_cpp_ticks[3]), g_slr_cpp_calls[4], slr_ms(g_slr_cpp_ticks[4]));
    }
    spawn_lua_ruler_scope(const spawn_lua_ruler_scope&) = delete;
    spawn_lua_ruler_scope& operator=(const spawn_lua_ruler_scope&) = delete;
};
} // namespace

CScriptBinder::CScriptBinder() { init(); }

CScriptBinder::~CScriptBinder() { VERIFY(!m_object); }

void CScriptBinder::init() { m_object = 0; }

void CScriptBinder::clear() {
    try {
        xr_delete(m_object);
    } catch (...) {
        m_object = 0;
    }
    init();
}

void CScriptBinder::reinit() {
    if (m_object) {
        try {
            m_object->reinit();
        } catch (...) {
            clear();
        }
    }
}

void CScriptBinder::Load(LPCSTR section) {}

void CScriptBinder::reload(LPCSTR section) {
#ifndef DBG_DISABLE_SCRIPTS
    VERIFY(!m_object);
    if (!pSettings->line_exist(section, "script_binding"))
        return;

    luabind::functor<void> lua_function;
    if (!ai().script_engine().functor(pSettings->r_string(section, "script_binding"),
                                      lua_function)) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "function %s is not loaded!",
                                        pSettings->r_string(section, "script_binding"));
        return;
    }

    CGameObject* game_object = smart_cast<CGameObject*>(this);

    try {
        lua_function(game_object ? game_object->lua_game_object() : 0);
    } catch (...) {
        clear();
        return;
    }

    if (m_object) {
        try {
            m_object->reload(section);
        } catch (...) {
            clear();
        }
    }
#endif
}

BOOL CScriptBinder::net_Spawn(CSE_Abstract* DC) {
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - the script binder's net_spawn of a spawned object ( FP_SPAWN_SCRIPT,
    // xrGame\Level_network_spawn.cpp; "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - net_spawn скриптового біндера об'єкта, що з'являється ( FP_SPAWN_SCRIPT,
    // xrGame\Level_network_spawn.cpp; лише "cpu_frame_stats 1" )
    const frame_part_scope fp_spawn_script(FP_SPAWN_SCRIPT);
    CSE_Abstract* abstract = (CSE_Abstract*)DC;
    CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(abstract);
    if (object && m_object) {
        // Written by Ivan Danko, 2026-12-09: ruler N-1 - while "g_spawn_lua_ruler 1" the Lua calls of this net_spawn are timed ( above )
        // Написано (Ivan Danko, 2026-12-09): замір N-1 - поки "g_spawn_lua_ruler 1", виклики Lua цього net_spawn вимірюються ( вище )
        const spawn_lua_ruler_scope spawn_lua_ruler(smart_cast<CGameObject*>(this));
        try {
            return ((BOOL)m_object->net_Spawn(object));
        } catch (...) {
            clear();
        }
    }
    return (TRUE);
}

void CScriptBinder::net_Destroy() {
    if (m_object) {
#ifdef _DEBUG
        Msg("* Core object %s is UNbinded from the script object",
            smart_cast<CGameObject*>(this) ? *smart_cast<CGameObject*>(this)->cName() : "");
#endif // _DEBUG
        try {
            m_object->net_Destroy();
        } catch (...) {
            clear();
        }
    }
    xr_delete(m_object);
}

void CScriptBinder::set_object(CScriptBinderObject* object) {
    if (IsGameTypeSingle()) {
        VERIFY2(!m_object, "Cannot bind to the object twice!");
#ifdef _DEBUG
        Msg("* Core object %s is binded with the script object",
            smart_cast<CGameObject*>(this) ? *smart_cast<CGameObject*>(this)->cName() : "");
#endif // _DEBUG
        m_object = object;
    } else {
        xr_delete(object);
    }
}

void CScriptBinder::shedule_Update(u32 time_delta) {
    if (m_object) {
        try {
            // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the object's script as a
            // part ( inside the scheduler )
            // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - скрипт об'єкта як частина
            // ( усередині планувальника )
            frame_part_scope fp_object_script(FP_OBJECT_SCRIPTS);
            m_object->shedule_Update(time_delta);
        } catch (...) {
            clear();
        }
    }
}

void CScriptBinder::save(NET_Packet& output_packet) {
    if (m_object) {
        try {
            m_object->save(&output_packet);
        } catch (...) {
            clear();
        }
    }
}

void CScriptBinder::load(IReader& input_packet) {
    if (m_object) {
        try {
            m_object->load(&input_packet);
        } catch (...) {
            clear();
        }
    }
}

BOOL CScriptBinder::net_SaveRelevant() {
    if (m_object) {
        try {
            return (m_object->net_SaveRelevant());
        } catch (...) {
            clear();
        }
    }
    return (FALSE);
}

void CScriptBinder::net_Relcase(CObject* object) {
    // Written by Ivan Danko, 2026-12-11: the death-freeze fix - while "g_relcase_lua_skip 1" the binder asks once a
    // frame whether its Lua class has its own net_Relcase ( CScriptBinderObjectWrapper::net_Relcase_in_lua, the same
    // choice luabind makes ); no -> nothing to call: return before the cast and the Lua call ( this runs for each
    // destroyed object x each level object ). Unsure ( an exception ) -> the old call.
    // Змінено (Ivan Danko, 2026-12-11): виправлення фризу смерті - поки "g_relcase_lua_skip 1", прив'язка раз на кадр
    // питає, чи має її клас Lua власний net_Relcase ( той самий вибір, що робить luabind ); ні -> нічого викликати:
    // вихід до приведення типу та виклику Lua. Невідомо ( виняток ) -> старий виклик.
    if (m_object && g_relcase_lua_skip) {
        if (m_object->m_relcase_frame != Device.dwFrame) {
            m_object->m_relcase_frame = Device.dwFrame;
            m_object->m_relcase_lua = true;
            try {
                m_object->m_relcase_lua = m_object->net_Relcase_in_lua();
            } catch (...) {
                m_object->m_relcase_lua = true;
            }
        }
        if (!m_object->m_relcase_lua)
            return;
    }
    CGameObject* game_object = smart_cast<CGameObject*>(object);
    if (m_object && game_object) {
        try {
            m_object->net_Relcase(game_object->lua_game_object());
        } catch (...) {
            clear();
        }
    }
}
