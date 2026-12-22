#include "stdafx.h"
#include "xrSheduler.h"
#include "xr_object.h"

// Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - b_main took a spare bit ( ISheduled.h ): the
// scheduler's data of an object stays one u32, so no object grows and no offset moves
// Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - b_main зайняв вільний біт ( ISheduled.h ): дані
// планувальника в об'єкті лишаються одним u32, тож жоден об'єкт не росте й жоден зсув не змінюється
static_assert(sizeof(ISheduled::shedule) == sizeof(u32), "ISheduled::shedule must stay one u32");

ISheduled::ISheduled() {
    shedule.t_min = 20;
    shedule.t_max = 1000;
    shedule.b_locked = FALSE;
    // Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - any thread may update the object, unless the
    // object says otherwise ( PS_instance.cpp )
    // Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - будь-який потік може оновлювати об'єкт, якщо
    // об'єкт не каже інакше ( PS_instance.cpp )
    shedule.b_main = FALSE;
#ifdef DEBUG
    dbg_startframe = 1;
    dbg_update_shedule = 0;
#endif
}

extern BOOL g_bSheduleInProgress;
ISheduled::~ISheduled() {
    VERIFY2(!Engine.Sheduler.Registered(this), make_string("0x%08x : %s", this, *shedule_Name()));

// sad, but true
// we need this to become MASTER_GOLD
#ifndef DEBUG
    Engine.Sheduler.Unregister(this);
#endif // DEBUG
}

void ISheduled::shedule_register() { Engine.Sheduler.Register(this); }

void ISheduled::shedule_unregister() { Engine.Sheduler.Unregister(this); }

void ISheduled::shedule_Update(u32 dt) {
#ifdef DEBUG
    if (dbg_startframe == dbg_update_shedule) {
        LPCSTR name = "unknown";
        CObject* O = dynamic_cast<CObject*>(this);
        if (O)
            name = *O->cName();
        Debug.fatal(DEBUG_INFO, "'shedule_Update' called twice per frame for %s", name);
    }
    dbg_update_shedule = dbg_startframe;
#endif
}
