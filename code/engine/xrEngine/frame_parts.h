#pragma once
// Written by Ivan Danko, 2026-11-14: item 9 "full measurement" - the named parts of the frame update
// and of the secondary thread for "cpu_frame_stats 1" ( xrEngine\device.cpp prints them ). A part
// takes its time from the performance counter and adds it to the slot of the thread that ran it - the
// main one or the secondary one; the main thread reads and clears the sums once a frame while the
// secondary thread waits. Nothing is measured while the command is off ( one check a part ).
// Створено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - іменовані частини оновлення кадру і
// другого потоку для "cpu_frame_stats 1" ( їх виводить xrEngine\device.cpp ). Частина бере свій час
// із лічильника продуктивності й додає його до комірки потоку, що її виконав, - головного або
// другого; головний потік читає й обнуляє суми раз на кадр, поки другий потік чекає. Поки команду
// вимкнено, нічого не вимірюється ( одна перевірка на частину ).

enum frame_part : u32 {
    FP_SCHEDULER,      // the scheduler ( xrSheduler.cpp )
    FP_OBJECTS,        // the objects' update ( xr_object_list.cpp )
    FP_EVENTS,         // spawns and events ( xrGame\Level.cpp )
    FP_TASKS,          // the tasks ( xrGame\Level.cpp )
    FP_LEVEL_SCRIPTS,  // the level scripts ( xrGame\Level.cpp )
    FP_BULLETS,        // the bullets ( xrGame\Level.cpp )
    FP_NET_RECEIVE,    // the network receive ( xrGame\Level.cpp )
    FP_SOUND,          // the sound ( x_ray.cpp )
    FP_NET_UPDATE,     // the network update ( xrGame\Level_network.cpp )
    FP_ALIFE,          // A-Life ( xrGame\alife_update_manager.cpp )
    FP_OBJECT_SCRIPTS, // the objects' scripts, inside the scheduler ( xrGame\script_binder.cpp )
    FP_NPC_MOVE,       // the NPC movement, inside other parts ( xrGame\movement_manager_physic.cpp )
    FP_PARTICLES,      // the particles, inside other parts and the render ( xrGame\ParticlesObject.cpp )
    FP_LUA_GC,         // the Lua collector ( device.cpp, xrGame\Level.cpp )
    // Written by Ivan Danko, 2026-11-18: FPS plan step 3 "grass on all cores" - the DX11 render's grass
    // on the main thread, all its passes ( the main view, the 3D scope lens, the shadow maps )
    // Створено (Ivan Danko, 2026-11-18): крок 3 плану FPS "трава на всіх ядрах" - трава рендера DX11
    // в основному потоці, усі її проходи ( основний вид, лінза 3D-прицілу, карти тіней )
    FP_GRASS_WAIT, // the wait for the grass calculation ( xrRenderCommon\DetailManager.cpp )
    FP_GRASS_PREP, // the blades worked out on all cores; calls = the blades drawn ( dx10DetailManager_VS.cpp )
    FP_GRASS_DRAW, // the drawing; calls = the draw calls ( xrRenderDX10\dx10DetailManager_VS.cpp )
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8c - the grass time ( the blades on all cores + the drawing )
    // by the pass; calls = the blades it drew ( xrRenderDX10\dx10DetailManager_VS.cpp )
    // Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - час трави ( травинки на всіх ядрах + малювання ) за
    // проходом; виклики = травинки, які він намалював ( xrRenderDX10\dx10DetailManager_VS.cpp )
    FP_GRASS_MAIN,  // the main view
    FP_GRASS_SUN,   // the sun cascades
    FP_GRASS_LAMPS, // the lamps' shadow maps
    FP_GRASS_LENS,  // the 3D scope lens, all its passes
    // Written by Ivan Danko, 2026-12-09: ruler N-0 "the spawn split" ( plan "3+": the FPS drop when NPCs and monsters appear ) -
    // the spawns and the loads they cause; all of them run inside other parts ( FP_EVENTS, the scheduler, the render )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 "розклад появи" ( план "3+": просідання FPS, коли з'являються NPC і монстри ) -
    // появи і завантаження, які вони спричиняють; усі вони йдуть усередині інших частин ( FP_EVENTS, планувальник, рендер )
    FP_SPAWN,        // one object's spawn; calls = the spawns ( xrGame\Level_network_spawn.cpp g_sv_Spawn )
    FP_SPAWN_CREATE, // of it: the object made, Objects.Create ( its class and its Load )
    FP_SPAWN_VISUAL, // of it: its visual ( xrGame\GameObject.cpp net_Spawn )
    FP_SPAWN_SCRIPT, // of it: its script binder's net_spawn ( xrGame\script_binder.cpp )
    FP_LOAD_MODEL,   // a model loaded from its file ( the outer load only ), with its textures and shaders ( DX11: xrRenderCommon\ModelPool.cpp )
    FP_LOAD_TEXTURE, // a texture loaded ( DX11: xrRenderDX10\dx10SH_Texture.cpp )
    FP_LOAD_SHADER,  // a shader made, from the cache or compiled ( DX11: xrRenderPC_R4\r4.cpp shader_compile )
    FP_SOUND_CREATE, // a sound's source found or loaded ( xrSound i_create_source, through xrSound\snd_source_hook.h )
    FP_SOUND_LOAD,   // of it: a new source loaded from its file
    // Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the AI vision's ray tests as tasks ( Feel_Vision.cpp
    // o_trace ), measured by the thread that hands them out, in its slot
    // Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - перевірки променями зору ШІ як задачі
    // ( Feel_Vision.cpp o_trace ), заміряні потоком, що їх роздає, у його комірці
    FP_AI_VISION,         // its time in such traces; calls = the traces
    FP_AI_VISION_OWN,     // of it: the pieces it ran itself; calls = their objects
    FP_AI_VISION_WAIT,    // of it: the hand-out of the pieces and the wait for them; calls = the traces
    FP_AI_VISION_WORKERS, // the pieces the workers ran, their times summed; calls = their objects
    FP_COUNT
};

extern ENGINE_API int ps_cpu_frame_stats;
ENGINE_API void frame_part_add(u32 part, u64 ticks);
// Written by Ivan Danko, 2026-11-17: FPS plan step 2b - a part measured once for many calls ( the DX11
// render's batch of particle updates: its whole time and the number of effects it updated )
// Створено (Ivan Danko, 2026-11-17): крок 2б плану FPS - частина, заміряна один раз за багато викликів
// ( пачка оновлень частинок рендера DX11: увесь її час і число оновлених ефектів )
ENGINE_API void frame_part_add_n(u32 part, u64 ticks, u32 calls);
// Written by Ivan Danko, 2026-12-09: ruler N-0 - this frame's sum of one part so far, in the calling thread's slot
// ( xrGame\Level_network_spawn.cpp reads the parts before and after one spawn )
// Створено (Ivan Danko, 2026-12-09): замір N-0 - сума однієї частини цього кадру на цю мить, у комірці потоку, що викликає
// ( xrGame\Level_network_spawn.cpp читає частини до і після однієї появи )
ENGINE_API void frame_part_read(u32 part, u64& ticks, u32& calls);
// the slowest object of the frame: kind 0 = the scheduler, 1 = the objects' update
ENGINE_API void frame_stats_object(u32 kind, u64 ticks, const char* name);
// the main menu opened ( xrGame\MainMenu.cpp ): all of it, the UI build, the memory report
ENGINE_API void frame_stats_menu_open(u64 ticks, u64 ui_ticks, u64 memory_ticks);

inline u64 frame_part_now() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return u64(t.QuadPart);
}

// 0 while the measurement is off
inline u64 frame_part_begin() { return ps_cpu_frame_stats ? frame_part_now() : 0; }

inline void frame_part_end(u32 part, u64 start) {
    if (start)
        frame_part_add(part, frame_part_now() - start);
}

// the part from here to the end of the block
struct frame_part_scope {
    u64 start;
    u32 part;
    explicit frame_part_scope(u32 p) : start(frame_part_begin()), part(p) {}
    ~frame_part_scope() { frame_part_end(part, start); }
    frame_part_scope(const frame_part_scope&) = delete;
    frame_part_scope& operator=(const frame_part_scope&) = delete;
};

// Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the blocks of CLevel::OnFrame ( xrGame\Level.cpp ) and
// IGame_Level::OnFrame ( IGame_Level.cpp ) that have no frame part: which of them makes the update "other" of
// the C-5 line. Their time goes to C-6 sums of their own, never to the frame parts, so no older number changes
// ( device.cpp prints them: a long frame after its C-5 line, and one line of the 5 s window ). Nothing is
// measured while "cpu_frame_stats" is off ( the check of frame_part_begin ); the main thread only.
// Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блоки CLevel::OnFrame ( xrGame\Level.cpp ) і
// IGame_Level::OnFrame ( IGame_Level.cpp ), що не мають частини кадру: який із них складає "інше" оновлення
// рядка C-5. Їхній час іде до власних сум C-6, ніколи до частин кадру, тож жодне старе число не змінюється
// ( їх друкує device.cpp: довгий кадр - після його рядка C-5, і один рядок вікна 5 с ). Поки "cpu_frame_stats"
// вимкнено, нічого не вимірюється ( перевірка frame_part_begin ); лише головний потік.
enum frame_c6_block : u32 {
    FC6_FEEL_TOUCH,     // the electronics + m_feel_deny.feel_touch_update ( xrGame\Level.cpp )
    FC6_RULER_PRINTS,   // the ruler prints: N-0, C-1, C-2 and the "Spawn spread" line
    FC6_NET_CORRECTION, // make_NetCorrectionPrediction
    FC6_MAP,            // the map: MapManager().Update or its push to Device.seqParallel
    FC6_LEVEL_BASE,     // a reference: inherited::OnFrame as a whole ( IGame_Level::OnFrame: the next 4 in it )
    FC6_OBJECTS_CALL,   // a reference: Objects.Update(false) as a whole ( IGame_Level.cpp; FP_OBJECTS in it )
    FC6_ACOUSTICS,      // the sound acoustics, every 8th frame ( calls = its runs )
    FC6_HUD,            // g_hud->OnFrame
    FC6_AMBIENCE,       // the ambience sounds
    FC6_GAME_TIME,      // Environment().SetGameTime ( xrGame\Level.cpp )
    FC6_PH_COMMANDS,    // the physics commands: m_ph_commander and m_ph_commander_scripts update
    FC6_LEVEL_SOUNDS,   // the level sounds: their update or its push to Device.seqParallel
    FC6_STAT_GRAPH,     // the pStatGraphR block
    // Written by Ivan Danko, 2026-12-11: night plan step 1.4 ruler - the level's sound events given to the objects
    // that hear them ( IGame_Level::SoundEvent_Dispatch, x_ray.cpp CApplication::OnFrame ); added last, so the
    // blocks above keep their numbers ( xrGame passes them )
    // Створено (Ivan Danko, 2026-12-11): замір кроку 1.4 нічного плану - звукові події рівня, віддані об'єктам, які
    // їх чують ( IGame_Level::SoundEvent_Dispatch, x_ray.cpp CApplication::OnFrame ); додано останнім, тож блоки
    // вище зберігають свої номери ( xrGame передає їх )
    FC6_SOUND_EVENTS,   // the sound events dispatch ( x_ray.cpp )
    FC6_COUNT
};

// one run of a block: its time into this frame's C-6 sums ( device.cpp; the main thread only )
ENGINE_API void frame_c6_add(u32 block, u64 ticks);

// 0 while the measurement is off ( the same check as frame_part_begin )
inline u64 frame_c6_begin() { return ps_cpu_frame_stats ? frame_part_now() : 0; }

inline void frame_c6_end(u32 block, u64 start) {
    if (start)
        frame_c6_add(block, frame_part_now() - start);
}

// the block from here to the end of the scope
struct frame_c6_scope {
    u64 start;
    u32 block;
    explicit frame_c6_scope(u32 b) : start(frame_c6_begin()), block(b) {}
    ~frame_c6_scope() { frame_c6_end(block, start); }
    frame_c6_scope(const frame_c6_scope&) = delete;
    frame_c6_scope& operator=(const frame_c6_scope&) = delete;
};
