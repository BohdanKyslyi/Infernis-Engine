#pragma once

struct XRPHYSICS_API ph_console {
    static BOOL g_bDebugDumpPhysicsStep;    //= 0;
    static float ph_tri_query_ex_aabb_rate; //= 1.3f;
    static int ph_tri_clear_disable_count;  //= 10;
    static float phBreakCommonFactor;       //= 0.01f;
    static float phRigidBreakWeaponFactor;  //= 1.f;
    static float ph_step_time;              //=fixed_step;
    // Written by Ivan Danko, 2026-12-12: step 1.5 (b) - 1 = the active islands of each physics step run on the task
    // system ( PHWorld.cpp, CPHWorld::Step ); 0 = the old loop on the main thread. Console: ph_mt_islands
    // Створено (Ivan Danko, 2026-12-12): крок 1.5 (b) - 1 = активні острови кожного кроку фізики обчислюються на
    // системі задач ( PHWorld.cpp, CPHWorld::Step ); 0 = старий цикл в основному потоці. Консоль: ph_mt_islands
    static int ph_mt_islands;               //= 0;
};