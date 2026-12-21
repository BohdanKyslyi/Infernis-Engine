#ifndef XRSHEDULER_H_INCLUDED
#define XRSHEDULER_H_INCLUDED

#include "ISheduled.h"
// Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - the locks of the queues ( std::mutex )
// Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - замки черг ( std::mutex )
#include <mutex>

class ENGINE_API CSheduler {
private:
    struct Item {
        u32 dwTimeForExecute;
        u32 dwTimeOfLastExecute;
        shared_str scheduled_name;
        ISheduled* Object;
        u32 dwPadding; // for align-issues

        IC bool operator<(Item& I) { return dwTimeForExecute > I.dwTimeForExecute; }
    };
    struct ItemReg {
        BOOL OP;
        BOOL RT;
        ISheduled* Object;
    };

private:
    xr_vector<Item> ItemsRT;
    xr_vector<Item> Items;
    xr_vector<Item> ItemsProcessed;
    xr_vector<ItemReg> Registration;
    ISheduled* m_current_step_obj;
    bool m_processing_now;

    IC void Push(Item& I);
    IC void Pop();
    IC Item& Top() { return Items.front(); }
    void internal_Register(ISheduled* A, BOOL RT = FALSE);
    bool internal_Unregister(ISheduled* A, BOOL RT, bool warn_on_not_found = true);
    void internal_Registration();

public:
    u64 cycles_start;
    u64 cycles_limit;

public:
    void ProcessStep();
    void Process();
    void Update();

#ifdef DEBUG
    bool Registered(ISheduled* object) const;
#endif // DEBUG
    void Register(ISheduled* A, BOOL RT = FALSE);
    void Unregister(ISheduled* A);
    void EnsureOrder(ISheduled* Before, ISheduled* After);

    void Initialize();
    void Destroy();

    // Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - the NPC scheduler on the secondary thread
    // ( xrSheduler.cpp; the command: xr_ioc_cmd.cpp ). The new members are only here, at the end of the class:
    // CSheduler is the last member of CEngine ( Engine.h ), so no older member moves. ItemsMain: the objects that
    // stay on the main thread ( ISheduled.h b_main ) with 1 / 2. m_reg_lock: Registration. m_items_lock: the queues,
    // m_current_step_obj, m_processing_now, m_step_thread ( the thread of the pass that runs now ). m_mt_mode: the
    // mode of this frame ( -1 before the first frame ). m_window_*: the secondary thread runs beside the render.
    // Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - планувальник NPC у другому потоці
    // ( xrSheduler.cpp; команда: xr_ioc_cmd.cpp ). Нові члени лише тут, у кінці класу: CSheduler - останній член
    // CEngine ( Engine.h ), тож жоден старіший член не зсувається. ItemsMain: об'єкти, що з 1 / 2 лишаються в
    // головному потоці ( ISheduled.h b_main ). m_reg_lock: Registration. m_items_lock: черги, m_current_step_obj,
    // m_processing_now, m_step_thread ( потік проходу, що йде зараз ). m_mt_mode: режим цього кадру ( -1 до першого
    // кадру ). m_window_*: другий потік працює поруч із рендером.
    bool mt_Update();
    void mt_DeferredRun();
    void mt_OtherDone(u64 start);
    void mt_WindowOpen();
    void mt_WindowDrawn();
    void mt_WindowClose();
    bool mt_skip_bones() const { return m_mt_mode > 0 && m_window_open; }

private:
    void mt_RegistrationLocked();
    void mt_SwitchMode(int mode);
    void mt_Step(xr_vector<Item>& heap, u64 limit, bool deferred);
    void mt_Unregister(ISheduled* A);
    void mt_HeapPush(xr_vector<Item>& heap, Item& I);

    xr_vector<Item> ItemsMain;
    xr_vector<ItemReg> m_reg_work;
    std::mutex m_reg_lock;
    std::mutex m_items_lock;
    u32 m_step_thread = 0;
    int m_mt_mode = -1;
    bool m_deferred_pending = false;
    volatile bool m_window_open = false;
    float m_deferred_budget_ms = 3.f;
    u64 m_window_start = 0;
    u64 m_window_ticks = 0;
    u64 m_other_ticks = 0;
};

#endif // XRSHEDULER_H_INCLUDED
