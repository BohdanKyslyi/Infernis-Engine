////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder_object_wrapper.cpp
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object binder wrapper
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "script_binder_object_wrapper.h"
#include "script_game_object.h"
#include "xrServer_Objects_ALife.h"
// Edited by Ivan Danko, 2026-12-11: the death-freeze fix - luabind's class table ( net_Relcase_in_lua below )
// Змінено (Ivan Danko, 2026-12-11): виправлення фризу смерті - таблиця класу luabind ( net_Relcase_in_lua нижче )
#include <luabind/detail/class_rep.hpp>

CScriptBinderObjectWrapper::CScriptBinderObjectWrapper(CScriptGameObject* object)
    : CScriptBinderObject(object) {}

CScriptBinderObjectWrapper::~CScriptBinderObjectWrapper() {}

void CScriptBinderObjectWrapper::reinit() { luabind::call_member<void>(this, "reinit"); }

void CScriptBinderObjectWrapper::reinit_static(CScriptBinderObject* script_binder_object) {
    script_binder_object->CScriptBinderObject::reinit();
}

void CScriptBinderObjectWrapper::reload(LPCSTR section) {
    luabind::call_member<void>(this, "reload", section);
}

void CScriptBinderObjectWrapper::reload_static(CScriptBinderObject* script_binder_object,
                                               LPCSTR section) {
    script_binder_object->CScriptBinderObject::reload(section);
}

bool CScriptBinderObjectWrapper::net_Spawn(SpawnType DC) {
    return (luabind::call_member<bool>(this, "net_spawn", DC));
}

bool CScriptBinderObjectWrapper::net_Spawn_static(CScriptBinderObject* script_binder_object,
                                                  SpawnType DC) {
    return (script_binder_object->CScriptBinderObject::net_Spawn(DC));
}

void CScriptBinderObjectWrapper::net_Destroy() { luabind::call_member<void>(this, "net_destroy"); }

void CScriptBinderObjectWrapper::net_Destroy_static(CScriptBinderObject* script_binder_object) {
    script_binder_object->CScriptBinderObject::net_Destroy();
}

void CScriptBinderObjectWrapper::net_Import(NET_Packet* net_packet) {
    luabind::call_member<void>(this, "net_import", net_packet);
}

void CScriptBinderObjectWrapper::net_Import_static(CScriptBinderObject* script_binder_object,
                                                   NET_Packet* net_packet) {
    script_binder_object->CScriptBinderObject::net_Import(net_packet);
}

void CScriptBinderObjectWrapper::net_Export(NET_Packet* net_packet) {
    luabind::call_member<void>(this, "net_export", net_packet);
}

void CScriptBinderObjectWrapper::net_Export_static(CScriptBinderObject* script_binder_object,
                                                   NET_Packet* net_packet) {
    script_binder_object->CScriptBinderObject::net_Export(net_packet);
}

void CScriptBinderObjectWrapper::shedule_Update(u32 time_delta) {
    luabind::call_member<void>(this, "update", time_delta);
}

void CScriptBinderObjectWrapper::shedule_Update_static(CScriptBinderObject* script_binder_object,
                                                       u32 time_delta) {
    script_binder_object->CScriptBinderObject::shedule_Update(time_delta);
}

void CScriptBinderObjectWrapper::save(NET_Packet* output_packet) {
    luabind::call_member<void>(this, "save", output_packet);
}

void CScriptBinderObjectWrapper::save_static(CScriptBinderObject* script_binder_object,
                                             NET_Packet* output_packet) {
    script_binder_object->CScriptBinderObject::save(output_packet);
}

void CScriptBinderObjectWrapper::load(IReader* input_packet) {
    luabind::call_member<void>(this, "load", input_packet);
}

void CScriptBinderObjectWrapper::load_static(CScriptBinderObject* script_binder_object,
                                             IReader* input_packet) {
    script_binder_object->CScriptBinderObject::load(input_packet);
}

bool CScriptBinderObjectWrapper::net_SaveRelevant() {
    return (luabind::call_member<bool>(this, "net_save_relevant"));
}

bool CScriptBinderObjectWrapper::net_SaveRelevant_static(
    CScriptBinderObject* script_binder_object) {
    return (script_binder_object->CScriptBinderObject::net_SaveRelevant());
}

void CScriptBinderObjectWrapper::net_Relcase(CScriptGameObject* object) {
    luabind::call_member<void>(this, "net_Relcase", object);
}

void CScriptBinderObjectWrapper::net_Relcase_static(CScriptBinderObject* script_binder_object,
                                                    CScriptGameObject* object) {
    script_binder_object->CScriptBinderObject::net_Relcase(object);
}

// Written by Ivan Danko, 2026-12-11: the death-freeze fix "net_Relcase". When an object is destroyed, every level
// object gets net_Relcase ( xr_object_list.cpp ), and each scripted one called Lua through luabind::call_member even
// when its Lua class has no net_Relcase: luabind then runs the empty C++ default ( a new Lua value for the argument,
// a protected call; ~1.2 us a pair, 300..434 ms when 40 NPCs die, runs 62-64 ). This makes the choice of
// luabind::detail::do_call_member_selection ( luabind\src\wrapper_base.cpp:34-59 ) without the call: the entry of
// the class table; a C function whose 3rd upvalue is the luabind mark 0x1337 = not overridden -> false; anything
// else ( a Lua function, another C function, nothing ) -> true, the old call. The Lua stack is left as it was. The
// first true of each class prints its name once ( "* net_Relcase: ..." ).
// Створено (Ivan Danko, 2026-12-11): виправлення фризу смерті "net_Relcase". Коли об'єкт знищується, кожен об'єкт
// рівня отримує net_Relcase, і кожен об'єкт зі скриптом викликав Lua через luabind::call_member, навіть коли його
// клас Lua не має net_Relcase: тоді luabind запускає порожню функцію C++ ( нове значення Lua для аргументу,
// захищений виклик; ~1.2 мкс на пару, 300..434 мс, коли гинуть 40 NPC ). Тут той самий вибір, що робить
// luabind::detail::do_call_member_selection, але без виклику: запис таблиці класу; функція C, чиє 3-тє upvalue -
// мітка luabind 0x1337 = не перевизначено -> false; будь-що інше ( функція Lua, інша функція C, нічого ) -> true,
// старий виклик. Стек Lua лишається як був. Перший true кожного класу друкує його ім'я один раз.
bool CScriptBinderObjectWrapper::net_Relcase_in_lua() {
    const luabind::wrapped_self_t& self = luabind::detail::wrap_access::ref(*this);
    lua_State* L = self.state();
    if (!L)
        return (true); // no Lua object: the old call / немає об'єкта Lua: старий виклик
    const int top = lua_gettop(L);
    self.get(L);
    luabind::detail::object_rep* obj = static_cast<luabind::detail::object_rep*>(lua_touserdata(L, -1));
    bool in_lua = true;
    const char* class_name = "?";
    if (obj && obj->crep()) {
        class_name = obj->crep()->name();
        obj->crep()->get_table(L);
        lua_pushstring(L, "net_Relcase");
        lua_gettable(L, -2);
        if (lua_iscfunction(L, -1) && lua_getupvalue(L, -1, 3))
            in_lua = lua_touserdata(L, -1) != reinterpret_cast<void*>(0x1337);
    }
    lua_settop(L, top);
    if (in_lua) {
        // each class once in the log ( the main thread only, as the Lua call itself ) / кожен клас один раз у лозі
        static xr_vector<const void*> said;
        const void* key = obj ? static_cast<const void*>(obj->crep()) : nullptr;
        if (std::find(said.begin(), said.end(), key) == said.end()) {
            said.push_back(key);
            Msg("* net_Relcase: the Lua class \"%s\" has its own net_Relcase - it is called as before",
                class_name ? class_name : "?");
        }
    }
    return (in_lua);
}