#include "stdafx.h"
#include "igame_level.h"
#include "igame_persistent.h"

#include "xrSheduler.h"
#include "xr_object_list.h"
#include "std_classes.h"

#include "xr_object.h"
#include "../xrCore/net_utils.h"

#include "CustomHUD.h"
// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the frame parts
// Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини кадру
#include "frame_parts.h"

class fClassEQ {
    CLASS_ID cls;

public:
    fClassEQ(CLASS_ID C) : cls(C){};
    IC bool operator()(CObject* O) { return cls == O->CLS_ID; }
};
#ifdef DEBUG
BOOL debug_destroy = TRUE;
#endif

CObjectList::CObjectList() : m_owner_thread_id(GetCurrentThreadId()) {
    std::memset(map_NETID, 0, 0xffff * sizeof(CObject*));
}

CObjectList::~CObjectList() {
    R_ASSERT(objects_active.empty());
    R_ASSERT(objects_sleeping.empty());
    R_ASSERT(destroy_queue.empty());
    //.	R_ASSERT				( map_NETID.empty()			);
}

CObject* CObjectList::FindObjectByName(shared_str name) {
    for (Objects::iterator I = objects_active.begin(); I != objects_active.end(); I++)
        if ((*I)->cName().equal(name))
            return (*I);
    for (Objects::iterator I = objects_sleeping.begin(); I != objects_sleeping.end(); I++)
        if ((*I)->cName().equal(name))
            return (*I);
    return NULL;
}
CObject* CObjectList::FindObjectByName(LPCSTR name) { return FindObjectByName(shared_str(name)); }

CObject* CObjectList::FindObjectByCLS_ID(CLASS_ID cls) {
    {
        Objects::iterator O =
            std::find_if(objects_active.begin(), objects_active.end(), fClassEQ(cls));
        if (O != objects_active.end())
            return *O;
    }
    {
        Objects::iterator O =
            std::find_if(objects_sleeping.begin(), objects_sleeping.end(), fClassEQ(cls));
        if (O != objects_sleeping.end())
            return *O;
    }

    return NULL;
}

void CObjectList::o_remove(Objects& v, CObject* O) {
    //.	if(O->ID()==1026)
    //.	{
    //.		Log("ahtung");
    //.	}
    Objects::iterator _i = std::find(v.begin(), v.end(), O);
    VERIFY(_i != v.end());
    v.erase(_i);
    //.	Msg("---o_remove[%s][%d]", O->cName().c_str(), O->ID() );
}

void CObjectList::o_activate(CObject* O) {
    VERIFY(O && O->processing_enabled());
    o_remove(objects_sleeping, O);
    objects_active.push_back(O);
    O->MakeMeCrow();
}
void CObjectList::o_sleep(CObject* O) {
    VERIFY(O && !O->processing_enabled());
    o_remove(objects_active, O);
    objects_sleeping.push_back(O);
    O->MakeMeCrow();
}

void CObjectList::SingleUpdate(CObject* O) {
    if (Device.dwFrame == O->dwFrame_UpdateCL) {
#ifdef DEBUG
//		if (O->getDestroy())
//			Msg					("- !!!processing_enabled
//->destroy_queue.push_back %s[%d] frame [%d]",O->cName().c_str(), O->ID(), Device.dwFrame);
#endif // #ifdef DEBUG

        return;
    }

    if (!O->processing_enabled()) {
#ifdef DEBUG
//		if (O->getDestroy())
//			Msg					("- !!!processing_enabled
//->destroy_queue.push_back %s[%d] frame [%d]",O->cName().c_str(), O->ID(), Device.dwFrame);
#endif // #ifdef DEBUG

        return;
    }

    if (O->H_Parent())
        SingleUpdate(O->H_Parent());

    Device.Statistic->UpdateClient_updated++;
    O->dwFrame_UpdateCL = Device.dwFrame;

    //	Msg							("[%d][0x%08x]IAmNotACrowAnyMore (CObjectList::SingleUpdate)",
    //Device.dwFrame, dynamic_cast<void*>(O));

    O->UpdateCL();

    VERIFY3(O->dbg_update_cl == Device.dwFrame, "Broken sequence of calls to 'UpdateCL'",
            *O->cName());
#if 0 // ndef DEBUG
	__try
	{
#endif
    if (O->H_Parent() && (O->H_Parent()->getDestroy() || O->H_Root()->getDestroy())) {
        // Push to destroy-queue if it isn't here already
        Msg("! ERROR: incorrect destroy sequence for object[%d:%s], section[%s], parent[%d:%s]",
            O->ID(), *O->cName(), *O->cNameSect(), O->H_Parent()->ID(), *O->H_Parent()->cName());
    }
#if 0 // ndef DEBUG
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		CObject* parent_obj = O->H_Parent();
		CObject* root_obj	= O->H_Root();
		Msg	("! ERROR: going to crush: [%d:%s], section[%s], parent_obj_addr[0x%08x], root_obj_addr[0x%08x]",O->ID(),*O->cName(),*O->cNameSect(), *((u32*)&parent_obj), *((u32*)&root_obj));
		if (parent_obj)
		{
			__try
			{
				Msg("! Parent object: [%d:%s], section[%s]", 
					parent_obj->ID(), 
					parent_obj->cName().c_str(),
					parent_obj->cNameSect().c_str());

			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				Msg("! Failed to get parent object info.");
			}
		}
		if (root_obj)
		{
			__try
			{
				Msg("! Root object: [%d:%s], section[%s]", 
					root_obj->ID(), 
					root_obj->cName().c_str(),
					root_obj->cNameSect().c_str());
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				Msg("! Failed to get root object info.");
			}
		}
		R_ASSERT(false);
	} //end of __except
#endif

#ifdef DEBUG
//	if (O->getDestroy())
//		Msg						("- !!!processing_enabled
//->destroy_queue.push_back %s[%d] frame [%d]",O->cName().c_str(), O->ID(), Device.dwFrame);
#endif // #ifdef DEBUG
}

void CObjectList::clear_crow_vec(Objects& o) {
    for (u32 _it = 0; _it < o.size(); _it++) {
        //		Msg				("[%d][0x%08x]IAmNotACrowAnyMore (clear_crow_vec)",
        //Device.dwFrame, dynamic_cast<void*>(o[_it]));
        o[_it]->IAmNotACrowAnyMore();
    }
    o.clear();
}

// Written by Ivan Danko, 2026-12-11: ruler C-7 "the destroy queue" ( used in the destroy block of Update below )
// - the milliseconds of one tick, the 3 slowest objects kept ( the longest first ), the log lines
// Створено (Ivan Danko, 2026-12-11): замір C-7 "черга знищення" ( у блоці знищення Update нижче ) - мілісекунди
// одного тіку, 3 найповільніші об'єкти ( найдовший перший ), рядки журналу
static double c7_ms_k() {
    static const double k = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return 1000.0 / double(f.QuadPart);
    }();
    return k;
}

static void c7_top(u64* top_t, CObject** top_o, u64 ticks, CObject* o) {
    for (int i = 0; i < 3; i++) {
        if (ticks > top_t[i]) {
            for (int j = 2; j > i; j--) {
                top_t[j] = top_t[j - 1];
                top_o[j] = top_o[j - 1];
            }
            top_t[i] = ticks;
            top_o[i] = o;
            return;
        }
    }
}

static void c7_print(const u64* t, u64 end, const u32* n, const u64* top_t, const shared_str* name,
                     const shared_str* sect) {
    const double k = c7_ms_k();
    const double all = double(end - t[0]) * k;
    if (all < 5.0)
        return;
    Msg("~ Destroy queue this frame ( ruler C-7 ): %u objects, %.1f ms = relcase active %.1f ( %u objects ) | "
        "relcase sleeping %.1f ( %u ) | sound %.1f | callbacks + HUD %.1f ( %u callbacks ) | net_Destroy + "
        "Destroy %.1f",
        n[0], all, double(t[1] - t[0]) * k, n[1], double(t[2] - t[1]) * k, n[2], double(t[3] - t[2]) * k,
        double(t[4] - t[3]) * k, n[3], double(end - t[4]) * k);
    Msg("~   slowest relcase over the queue: %s ( %s ) %.2f ms | %s ( %s ) %.2f ms | %s ( %s ) %.2f ms",
        name[0].size() ? name[0].c_str() : "-", sect[0].size() ? sect[0].c_str() : "-", double(top_t[0]) * k,
        name[1].size() ? name[1].c_str() : "-", sect[1].size() ? sect[1].c_str() : "-", double(top_t[1]) * k,
        name[2].size() ? name[2].c_str() : "-", sect[2].size() ? sect[2].c_str() : "-", double(top_t[2]) * k);
}

void CObjectList::Update(bool bForce) {
    if (!Device.Paused() || bForce) {
        // Clients
        if (Device.fTimeDelta > EPS_S || bForce) {
            // Select Crow-Mode
            Device.Statistic->UpdateClient_updated = 0;

            Objects& crows = m_crows[0];

            {
                Objects& crows1 = m_crows[1];
                crows.insert(crows.end(), crows1.begin(), crows1.end());
                crows1.clear();
            }

#if 0
			std::sort					(crows.begin(), crows.end());
			crows.erase					(
				std::unique(
					crows.begin(),
					crows.end()
				),
				crows.end()
			);
#else
#ifdef DEBUG
            std::sort(crows.begin(), crows.end());
            VERIFY(std::unique(crows.begin(), crows.end()) == crows.end());
#endif // ifdef DEBUG
#endif

            Device.Statistic->UpdateClient_crows = crows.size();
            Objects* workload = 0;
            if (!psDeviceFlags.test(rsDisableObjectsAsCrows))
                workload = &crows;
            else {
                workload = &objects_active;
                clear_crow_vec(crows);
            }

            Device.Statistic->UpdateClient.Begin();
            Device.Statistic->UpdateClient_active = objects_active.size();
            Device.Statistic->UpdateClient_total = objects_active.size() + objects_sleeping.size();

            u32 const objects_count = workload->size();
            CObject** objects = (CObject**)_alloca(objects_count * sizeof(CObject*));
            std::copy(workload->begin(), workload->end(), objects);

            crows.clear();

            CObject** b = objects;
            CObject** e = objects + objects_count;
            for (CObject** i = b; i != e; ++i) {
                (*i)->IAmNotACrowAnyMore();
                (*i)->dwFrame_AsCrow = u32(-1);
            }

            // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the objects' update as a part,
            // each object's time for the slowest one of the frame
            // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - оновлення об'єктів як частина,
            // час кожного об'єкта для найповільнішого за кадр
            if (ps_cpu_frame_stats) {
                frame_part_scope fp_objects(FP_OBJECTS);
                for (CObject** i = b; i != e; ++i) {
                    const u64 fp_object_start = frame_part_now();
                    SingleUpdate(*i);
                    frame_stats_object(1, frame_part_now() - fp_object_start, *(*i)->cName());
                }
            } else {
                for (CObject** i = b; i != e; ++i)
                    SingleUpdate(*i);
            }

            Device.Statistic->UpdateClient.End();
        }
    }

    // Destroy
    if (!destroy_queue.empty()) {
        // Written by Ivan Danko, 2026-12-11: ruler C-7 "the destroy queue" ( c7_* above; only while
        // "cpu_frame_stats 1" ) - the time of each part below, the counts and the 3 objects whose net_Relcase over
        // the whole queue took the longest, printed when the queue took 5 ms or more ( the freezes when NPCs die:
        // the death scripts destroy the items of the bodies ). The work below is unchanged.
        // Створено (Ivan Danko, 2026-12-11): замір C-7 "черга знищення" ( c7_* вище; лише поки "cpu_frame_stats 1" )
        // - час кожної частини нижче, кількості й 3 об'єкти, чий net_Relcase по всій черзі тривав найдовше;
        // друкується, коли черга забрала 5 мс або більше ( фризи, коли гинуть NPC: скрипти смерті знищують предмети
        // тіл ). Робота нижче не змінюється.
        const bool c7_on = ps_cpu_frame_stats != 0;
        u64 c7_t[5] = {};
        u64 c7_top_t[3] = {};
        CObject* c7_top_o[3] = {};
        const u32 c7_n[4] = {u32(destroy_queue.size()), u32(objects_active.size()), u32(objects_sleeping.size()),
                             u32(m_relcase_callbacks.size())};
        if (c7_on)
            c7_t[0] = frame_part_now();
        // Info
        for (Objects::iterator oit = objects_active.begin(); oit != objects_active.end(); oit++) {
            const u64 c7_o = c7_on ? frame_part_now() : 0;
            for (int it = destroy_queue.size() - 1; it >= 0; it--) {
                (*oit)->net_Relcase(destroy_queue[it]);
            }
            if (c7_on)
                c7_top(c7_top_t, c7_top_o, frame_part_now() - c7_o, *oit);
        }
        if (c7_on)
            c7_t[1] = frame_part_now();
        for (Objects::iterator oit = objects_sleeping.begin(); oit != objects_sleeping.end(); oit++) {
            const u64 c7_o = c7_on ? frame_part_now() : 0;
            for (int it = destroy_queue.size() - 1; it >= 0; it--)
                (*oit)->net_Relcase(destroy_queue[it]);
            if (c7_on)
                c7_top(c7_top_t, c7_top_o, frame_part_now() - c7_o, *oit);
        }
        if (c7_on)
            c7_t[2] = frame_part_now();

        for (int it = destroy_queue.size() - 1; it >= 0; it--)
            Sound->object_relcase(destroy_queue[it]);
        if (c7_on)
            c7_t[3] = frame_part_now();

        RELCASE_CALLBACK_VEC::iterator It = m_relcase_callbacks.begin();
        RELCASE_CALLBACK_VEC::iterator Ite = m_relcase_callbacks.end();
        for (; It != Ite; ++It) {
            VERIFY(*(*It).m_ID == (It - m_relcase_callbacks.begin()));
            Objects::iterator dIt = destroy_queue.begin();
            Objects::iterator dIte = destroy_queue.end();
            for (; dIt != dIte; ++dIt) {
                (*It).m_Callback(*dIt);
                g_hud->net_Relcase(*dIt);
            }
        }

        // Written by Ivan Danko, 2026-12-11: ruler C-7 - the names of the 3 slowest are read here, before the
        // destroy below ( one of them can be in the queue )
        // Створено (Ivan Danko, 2026-12-11): замір C-7 - імена 3 найповільніших читаються тут, до знищення нижче
        // ( один з них може бути в черзі )
        shared_str c7_name[3], c7_sect[3];
        if (c7_on) {
            c7_t[4] = frame_part_now();
            for (int i = 0; i < 3; i++)
                if (c7_top_o[i]) {
                    c7_name[i] = c7_top_o[i]->cName();
                    c7_sect[i] = c7_top_o[i]->cNameSect();
                }
        }

        // Destroy
        for (int it = destroy_queue.size() - 1; it >= 0; it--) {
            CObject* O = destroy_queue[it];
//			Msg				("Object [%x]", O);
#ifdef DEBUG
            if (debug_destroy)
                Msg("Destroying object[%x][%x] [%d][%s] frame[%d]", dynamic_cast<void*>(O), O,
                    O->ID(), *O->cName(), Device.dwFrame);
#endif // DEBUG
            O->net_Destroy();
            Destroy(O);
        }
        destroy_queue.clear();
        if (c7_on)
            c7_print(c7_t, frame_part_now(), c7_n, c7_top_t, c7_name, c7_sect);
    }
}

void CObjectList::net_Register(CObject* O) {
    R_ASSERT(O);
    R_ASSERT(O->ID() < 0xffff);

    map_NETID[O->ID()] = O;

    //.	map_NETID.insert(std::make_pair(O->ID(),O));
    // Msg			("-------------------------------- Register: %s",O->cName());
}

void CObjectList::net_Unregister(CObject* O) {
    // R_ASSERT		(O->ID() < 0xffff);
    if (O->ID() < 0xffff) // demo_spectator can have 0xffff
        map_NETID[O->ID()] = NULL;
    /*
            xr_map<u32,CObject*>::iterator	it = map_NETID.find(O->ID());
            if ((it!=map_NETID.end()) && (it->second == O))	{
                    // Msg			("-------------------------------- Unregster:
       %s",O->cName()); map_NETID.erase(it);
            }
    */
}

int g_Dump_Export_Obj = 0;

u32 CObjectList::net_Export(NET_Packet* _Packet, u32 start, u32 max_object_size) {
    if (g_Dump_Export_Obj)
        Msg("---- net_export --- ");

    NET_Packet& Packet = *_Packet;
    for (; start < objects_active.size() + objects_sleeping.size(); start++) {
        CObject* P = (start < objects_active.size())
                         ? objects_active[start]
                         : objects_sleeping[start - objects_active.size()];
        if (P->net_Relevant() && !P->getDestroy()) {
            Packet.w_u16(u16(P->ID()));
            u32 position;
            Packet.w_chunk_open8(position);
            // Msg						("cl_export: %d
            // '%s'",P->ID(),*P->cName());
            P->net_Export(Packet);

#ifdef DEBUG
            u32 size = u32(Packet.w_tell() - position) - sizeof(u8);
            if (size >= 256) {
                Debug.fatal(
                    DEBUG_INFO,
                    "Object [%s][%d] exceed network-data limit\n size=%d, Pend=%d, Pstart=%d",
                    *P->cName(), P->ID(), size, Packet.w_tell(), position);
            }
#endif
            if (g_Dump_Export_Obj) {
                u32 size = u32(Packet.w_tell() - position) - sizeof(u8);
                Msg("* %s : %d", *(P->cNameSect()), size);
            }
            Packet.w_chunk_close8(position);
            //			if (0==(--count))
            //				break;
            if (max_object_size >= (NET_PacketSizeLimit - Packet.w_tell()))
                break;
        }
    }
    if (g_Dump_Export_Obj)
        Msg("------------------- ");
    return start + 1;
}

int g_Dump_Import_Obj = 0;

void CObjectList::net_Import(NET_Packet* Packet) {
    if (g_Dump_Import_Obj)
        Msg("---- net_import --- ");

    while (!Packet->r_eof()) {
        u16 ID;
        Packet->r_u16(ID);
        u8 size;
        Packet->r_u8(size);
        CObject* P = net_Find(ID);
        if (P) {

            u32 rsize = Packet->r_tell();

            P->net_Import(*Packet);

            if (g_Dump_Import_Obj)
                Msg("* %s : %d - %d", *(P->cNameSect()), size, Packet->r_tell() - rsize);

        } else
            Packet->r_advance(size);
    }

    if (g_Dump_Import_Obj)
        Msg("------------------- ");
}

/*
CObject* CObjectList::net_Find(u16 ID)
{

        xr_map<u32,CObject*>::iterator	it = map_NETID.find(ID);
        return (it==map_NETID.end())?0:it->second;
}
*/
void CObjectList::Load() {
    R_ASSERT(/*map_NETID.empty() &&*/ objects_active.empty() && destroy_queue.empty() &&
             objects_sleeping.empty());
}

void CObjectList::Unload() {
    if (objects_sleeping.size() || objects_active.size())
        Msg("! objects-leaked: %d", objects_sleeping.size() + objects_active.size());

    // Destroy objects
    while (objects_sleeping.size()) {
        CObject* O = objects_sleeping.back();
        Msg("! [%x] s[%4d]-[%s]-[%s]", O, O->ID(), *O->cNameSect(), *O->cName());
        O->setDestroy(true);

#ifdef DEBUG
        if (debug_destroy)
            Msg("Destroying object [%d][%s]", O->ID(), *O->cName());
#endif
        O->net_Destroy();
        Destroy(O);
    }
    while (objects_active.size()) {
        CObject* O = objects_active.back();
        Msg("! [%x] a[%4d]-[%s]-[%s]", O, O->ID(), *O->cNameSect(), *O->cName());
        O->setDestroy(true);

#ifdef DEBUG
        if (debug_destroy)
            Msg("Destroying object [%d][%s]", O->ID(), *O->cName());
#endif
        O->net_Destroy();
        Destroy(O);
    }
}

CObject* CObjectList::Create(LPCSTR name) {
    CObject* O = g_pGamePersistent->ObjectPool.create(name);
    //	Msg("CObjectList::Create [%x]%s", O, name);
    objects_sleeping.push_back(O);
    return O;
}

void CObjectList::Destroy(CObject* O) {
    if (0 == O)
        return;
    net_Unregister(O);

    if (!Device.Paused()) {
        if (!m_crows[1].empty()) {
            Msg("assertion !m_crows[1].empty() failed: %d", m_crows[1].size());

            Objects::const_iterator i = m_crows[1].begin();
            Objects::const_iterator const e = m_crows[1].end();
            for (u32 j = 0; i != e; ++i, ++j)
                Msg("%d %s", j, (*i)->cName().c_str());
            VERIFY(Device.Paused() || m_crows[1].empty());
            m_crows[1].clear();
        }
    } else {
        Objects& crows = m_crows[1];
        Objects::iterator const i = std::find(crows.begin(), crows.end(), O);
        if (i != crows.end()) {
            crows.erase(i);
            VERIFY(std::find(crows.begin(), crows.end(), O) == crows.end());
        }
    }

    Objects& crows = m_crows[0];
    Objects::iterator _i0 = std::find(crows.begin(), crows.end(), O);
    if (_i0 != crows.end()) {
        crows.erase(_i0);
        VERIFY(std::find(crows.begin(), crows.end(), O) == crows.end());
    }

    // active/inactive
    Objects::iterator _i = std::find(objects_active.begin(), objects_active.end(), O);
    if (_i != objects_active.end()) {
        objects_active.erase(_i);
        VERIFY(std::find(objects_active.begin(), objects_active.end(), O) == objects_active.end());
        VERIFY(std::find(objects_sleeping.begin(), objects_sleeping.end(), O) ==
               objects_sleeping.end());
    } else {
        Objects::iterator _ii = std::find(objects_sleeping.begin(), objects_sleeping.end(), O);
        if (_ii != objects_sleeping.end()) {
            objects_sleeping.erase(_ii);
            VERIFY(std::find(objects_sleeping.begin(), objects_sleeping.end(), O) ==
                   objects_sleeping.end());
        } else
            FATAL("! Unregistered object being destroyed");
    }

    g_pGamePersistent->ObjectPool.destroy(O);
}

void CObjectList::relcase_register(RELCASE_CALLBACK cb, int* ID) {
#ifdef DEBUG
    RELCASE_CALLBACK_VEC::iterator It =
        std::find(m_relcase_callbacks.begin(), m_relcase_callbacks.end(), cb);
    VERIFY(It == m_relcase_callbacks.end());
#endif
    *ID = m_relcase_callbacks.size();
    m_relcase_callbacks.push_back(SRelcasePair(ID, cb));
}

void CObjectList::relcase_unregister(int* ID) {
    VERIFY(m_relcase_callbacks[*ID].m_ID == ID);
    m_relcase_callbacks[*ID] = m_relcase_callbacks.back();
    *m_relcase_callbacks.back().m_ID = *ID;
    m_relcase_callbacks.pop_back();
}

void CObjectList::dump_list(Objects& v, LPCSTR reason) {
    Objects::iterator it = v.begin();
    Objects::iterator it_e = v.end();
#ifdef DEBUG
    Msg("----------------dump_list [%s]", reason);
    for (; it != it_e; ++it)
        Msg("%x - name [%s] ID[%d] parent[%s] getDestroy()=[%s]", (*it), (*it)->cName().c_str(),
            (*it)->ID(), ((*it)->H_Parent()) ? (*it)->H_Parent()->cName().c_str() : "",
            ((*it)->getDestroy()) ? "yes" : "no");
#endif // #ifdef DEBUG
}

bool CObjectList::dump_all_objects() {
    dump_list(destroy_queue, "destroy_queue");
    dump_list(objects_active, "objects_active");
    dump_list(objects_sleeping, "objects_sleeping");
    dump_list(m_crows[0], "m_crows[0]");
    dump_list(m_crows[1], "m_crows[1]");
    return false;
}

void CObjectList::register_object_to_destroy(CObject* object_to_destroy) {
    VERIFY(!registered_object_to_destroy(object_to_destroy));
    //	Msg("CObjectList::register_object_to_destroy [%x]", object_to_destroy);
    destroy_queue.push_back(object_to_destroy);

    Objects::iterator it = objects_active.begin();
    Objects::iterator it_e = objects_active.end();
    for (; it != it_e; ++it) {
        CObject* O = *it;
        if (!O->getDestroy() && O->H_Parent() == object_to_destroy) {
            Msg("setDestroy called, but not-destroyed child found parent[%d] child[%d]",
                object_to_destroy->ID(), O->ID(), Device.dwFrame);
            O->setDestroy(TRUE);
        }
    }

    it = objects_sleeping.begin();
    it_e = objects_sleeping.end();
    for (; it != it_e; ++it) {
        CObject* O = *it;
        if (!O->getDestroy() && O->H_Parent() == object_to_destroy) {
            Msg("setDestroy called, but not-destroyed child found parent[%d] child[%d]",
                object_to_destroy->ID(), O->ID(), Device.dwFrame);
            O->setDestroy(TRUE);
        }
    }
}

#ifdef DEBUG
bool CObjectList::registered_object_to_destroy(const CObject* object_to_destroy) const {
    return (std::find(destroy_queue.begin(), destroy_queue.end(), object_to_destroy) !=
            destroy_queue.end());
}
#endif // DEBUG