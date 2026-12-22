////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder_object.h
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object binder
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "script_export_space.h"

class CSE_ALifeObject;
class CScriptGameObject;
class NET_Packet;

class CScriptBinderObject {
public:
    typedef CSE_ALifeObject* SpawnType;
    CScriptGameObject* m_object;
    // Written by Ivan Danko, 2026-12-11: the death-freeze fix "net_Relcase" ( script_binder.cpp
    // CScriptBinder::net_Relcase ) - the answer of net_Relcase_in_lua kept for one frame
    // Створено (Ivan Danko, 2026-12-11): виправлення фризу смерті "net_Relcase" ( script_binder.cpp
    // CScriptBinder::net_Relcase ) - відповідь net_Relcase_in_lua, збережена на один кадр
    u32 m_relcase_frame; // the frame of the last check ( u32(-1) = none ) / кадр останньої перевірки
    bool m_relcase_lua;  // the Lua class has its own net_Relcase / клас Lua має власний net_Relcase

public:
    CScriptBinderObject(CScriptGameObject* object);
    virtual ~CScriptBinderObject();
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual bool net_Spawn(SpawnType DC);
    virtual void net_Destroy();
    virtual void net_Import(NET_Packet* net_packet);
    virtual void net_Export(NET_Packet* net_packet);
    virtual void shedule_Update(u32 time_delta);
    virtual void save(NET_Packet* output_packet);
    virtual void load(IReader* input_packet);
    virtual bool net_SaveRelevant();
    virtual void net_Relcase(CScriptGameObject* object);
    // Written by Ivan Danko, 2026-12-11: the death-freeze fix - true when a call of net_Relcase would run a Lua
    // function ( the Lua class has its own net_Relcase ); the C++ object has none: false
    // Створено (Ivan Danko, 2026-12-11): виправлення фризу смерті - true, коли виклик net_Relcase запустив би
    // функцію Lua ( клас Lua має власний net_Relcase ); об'єкт C++ її не має: false
    virtual bool net_Relcase_in_lua();

    DECLARE_SCRIPT_REGISTER_FUNCTION
};
add_to_type_list(CScriptBinderObject)
#undef script_type_list
#define script_type_list save_type_list(CScriptBinderObject)
