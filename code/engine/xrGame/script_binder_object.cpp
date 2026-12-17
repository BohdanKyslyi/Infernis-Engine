////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder_object.cpp
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object binder
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "script_binder_object.h"
#include "script_game_object.h"

// Edited by Ivan Danko, 2026-12-11: the death-freeze fix - the net_Relcase check starts unknown ( u32(-1) ); the
// first destroy frame makes it
// Змінено (Ivan Danko, 2026-12-11): виправлення фризу смерті - перевірка net_Relcase спершу невідома ( u32(-1) );
// перший кадр знищення її робить
CScriptBinderObject::CScriptBinderObject(CScriptGameObject* object) {
    m_object = object;
    m_relcase_frame = u32(-1);
    m_relcase_lua = true;
}

CScriptBinderObject::~CScriptBinderObject() {
#ifdef DEBUG
    if (m_object)
        Msg("Destroying binded object %s", m_object->Name());
#endif
}

void CScriptBinderObject::reinit() {}

void CScriptBinderObject::reload(LPCSTR section) {}

bool CScriptBinderObject::net_Spawn(SpawnType DC) { return (true); }

void CScriptBinderObject::net_Destroy() {}

void CScriptBinderObject::net_Import(NET_Packet* net_packet) {}

void CScriptBinderObject::net_Export(NET_Packet* net_packet) {}

void CScriptBinderObject::shedule_Update(u32 time_delta) {}

void CScriptBinderObject::save(NET_Packet* output_packet) {}

void CScriptBinderObject::load(IReader* input_packet) {}

bool CScriptBinderObject::net_SaveRelevant() { return (false); }

void CScriptBinderObject::net_Relcase(CScriptGameObject* object) {}

// Written by Ivan Danko, 2026-12-11: the death-freeze fix - the C++ object has no net_Relcase in Lua
// Створено (Ivan Danko, 2026-12-11): виправлення фризу смерті - об'єкт C++ не має net_Relcase у Lua
bool CScriptBinderObject::net_Relcase_in_lua() { return (false); }
