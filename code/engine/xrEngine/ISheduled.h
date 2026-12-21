#ifndef XRENGINE_ISHEDULED_H_INCLUDED
#define XRENGINE_ISHEDULED_H_INCLUDED

class ENGINE_API ISheduled {
public:
    struct {
        u32 t_min : 14; // minimal bound of update time (sample: 20ms)
        u32 t_max : 14; // maximal bound of update time (sample: 200ms)
        u32 b_RT : 1;
        u32 b_locked : 1;
        // Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - the object updates on the main thread only,
        // with "mt_scheduler 1 / 2" too ( the particles, PS_instance.cpp ); a spare bit ( 30 ) of the same u32
        // Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - об'єкт оновлюється лише в головному
        // потоці, з "mt_scheduler 1 / 2" теж ( частинки, PS_instance.cpp ); вільний біт ( 30 ) того самого u32
        u32 b_main : 1;
    } shedule;

#ifdef DEBUG
    u32 dbg_startframe;
    u32 dbg_update_shedule;
#endif

    ISheduled();
    virtual ~ISheduled();

    void shedule_register();
    void shedule_unregister();

    virtual float shedule_Scale() = 0;
    virtual void shedule_Update(u32 dt);
    virtual shared_str shedule_Name() const { return shared_str("unknown"); };
    virtual bool shedule_Needed() = 0;
};

#endif // #ifndef XRENGINE_ISHEDULED_H_INCLUDED