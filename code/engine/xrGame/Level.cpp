#include "pch_script.h"
#include "ui/LuaWorkbench.h"
#include "../xrEngine/fdemorecord.h"
#include "../xrEngine/fdemoplay.h"
#include "../xrEngine/environment.h"
#include "../xrEngine/igame_persistent.h"
#include "ParticlesObject.h"
#include "Level.h"
#include "hudmanager.h"
#include "xrServer.h"
#include "net_queue.h"
#include "game_cl_base.h"
#include "entity_alive.h"
#include "ai_space.h"
#include "ai_debug.h"
#include "ShootingObject.h"
#include "GameTaskManager.h"
#include "Level_Bullet_Manager.h"
#include "script_process.h"
#include "script_engine.h"
#include "script_engine_space.h"
#include "team_base_zone.h"
#include "infoportion.h"
#include "patrol_path_storage.h"
#include "date_time.h"
#include "space_restriction_manager.h"
#include "seniority_hierarchy_holder.h"
#include "space_restrictor.h"
#include "client_spawn_manager.h"
#include "autosave_manager.h"
#include "ClimableObject.h"
#include "level_graph.h"
#include "mt_config.h"
#include "phcommander.h"
#include "map_manager.h"
#include "../xrEngine/CameraManager.h"
#include "level_sounds.h"
#include "car.h"
#include "trade_parameters.h"
#include "game_cl_base_weapon_usage_statistic.h"
#include "MainMenu.h"
#include "../xrEngine/XR_IOConsole.h"
#include "actor.h"
#include "actor_memory.h"
#include "Inventory.h"
#include "Weapon.h"
#include "WeaponMagazined.h"
#include "player_hud.h"
#include "UI/UIGameTutorial.h"
#include "message_filter.h"
#include "demoplay_control.h"
#include "demoinfo.h"
#include "CustomDetector.h"
#include "visual_memory_manager.h"
// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the frame parts
// Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини кадру
#include "../xrEngine/frame_parts.h"
// Written by Ivan Danko, 2026-12-09: ruler N-0 - the frame's spawns into the log ( Level_network_spawn.cpp )
// Створено (Ivan Danko, 2026-12-09): замір N-0 - появи кадру до журналу ( Level_network_spawn.cpp )
void spawn_ruler_print();
// Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 ( plan step 3c, the FPS with many NPC ) - the NPC update split
// into the log every 5 s ( ai\stalker\ai_stalker.cpp )
// Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 ( крок 3в плану, FPS з багатьма NPC ) - розклад оновлення NPC
// до журналу кожні 5 с ( ai\stalker\ai_stalker.cpp )
void crowd_npc_print();

#include "../xrphysics/iphworld.h"
#include "../xrphysics/console_vars.h"

#ifdef DEBUG
#include "level_debug.h"
#include "ai/stalker/ai_stalker.h"
#include "debug_renderer.h"
#include "physicobject.h"
#include "phdebug.h"
#include "debug_text_tree.h"
#endif

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

float g_cl_lvInterp = 0.1f;
u32 lvInterpSteps = 0;
BOOL g_bDebugEvents = FALSE;

extern CAI_Space* g_ai_space;
int psLUA_GCSTEP = 10;

// Item 9 stage C3 ( multithreading ): the Lua collector runs on the secondary thread while the
// frame is drawn ( xrEngine\device.cpp, "lua_parallel_gc" ); the level gives it one step of its
// Lua state ( from the constructor to the destructor ) and stands its own step down ( script_gc ).
extern ENGINE_API BOOL ps_lua_parallel_gc;
extern ENGINE_API int (*g_lua_parallel_gc)(int step);
static int level_lua_parallel_gc(int step) {
    return lua_gc(ai().script_engine().lua(), LUA_GCSTEP, step);
}

// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the level gives the frame measurement
// the memory of its Lua state ( "* Memory", xrEngine\device.cpp; read while the secondary thread
// waits ), from the constructor to the destructor.
// Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - рівень дає заміру кадру пам'ять свого
// стану Lua ( "* Memory", xrEngine\device.cpp; читається, поки другий потік чекає ), від
// конструктора до деструктора.
extern ENGINE_API int (*g_lua_memory_kb)();
static int level_lua_memory_kb() { return lua_gc(ai().script_engine().lua(), LUA_GCCOUNT, 0); }

#ifdef DEBUG
extern Flags32 dbg_net_Draw_Flags;
#endif
extern void draw_wnds_rects();

//=============================================================================
// Construction/Destruction
//=============================================================================

CLevel::CLevel() : IPureClient(Device.GetTimerGlobal()) 
{
    g_bDebugEvents = strstr(Core.Params, "-debug_ge") ? TRUE : FALSE;

    Server = nullptr;
    game = nullptr;
    game_events = xr_new<NET_Queue_Event>();

    game_configured = FALSE;
    m_bGameConfigStarted = FALSE;
    m_connect_server_err = xrServer::ErrNoError;

    eChangeRP   = Engine.Event.Handler_Attach("LEVEL:ChangeRP", this);
    eDemoPlay   = Engine.Event.Handler_Attach("LEVEL:PlayDEMO", this);
    eChangeTrack= Engine.Event.Handler_Attach("LEVEL:PlayMusic", this);
    eEnvironment= Engine.Event.Handler_Attach("LEVEL:Environment", this);
    eEntitySpawn= Engine.Event.Handler_Attach("LEVEL:spawn", this);

    m_pBulletManager = xr_new<CBulletManager>();
    m_map_manager    = xr_new<CMapManager>();
    m_game_task_manager = xr_new<CGameTaskManager>();

    m_bNeed_CrPr = false;
    m_bIn_CrPr = false;
    m_dwNumSteps = 0;
    m_dwDeltaUpdate = u32(fixed_step * 1000);
    m_dwLastNetUpdateTime = 0;
    
    m_seniority_hierarchy_holder = xr_new<CSeniorityHierarchyHolder>();
    m_level_sound_manager = xr_new<CLevelSoundManager>();
    m_space_restriction_manager = xr_new<CSpaceRestrictionManager>();
    m_client_spawn_manager = xr_new<CClientSpawnManager>();
    m_autosave_manager = xr_new<CAutosaveManager>();

#ifdef DEBUG
    m_debug_renderer = xr_new<CDebugRenderer>();
    m_level_debug = xr_new<CLevelDebug>();
    m_bEnvPaused = false;
    m_bSynchronization = false;
#endif

    m_ph_commander = xr_new<CPHCommander>();
    m_ph_commander_scripts = xr_new<CPHCommander>();
    m_ph_commander_physics_worldstep = nullptr; 

    pStatGraphR = nullptr;
    pStatGraphS = nullptr;
    pCurrentControlEntity = nullptr;

    m_dwCL_PingLastSendTime = 0;
    m_dwCL_PingDeltaSend = 1000;
    m_dwRealPing = 0;

    m_writer = nullptr;
    m_reader = nullptr;
    
    m_DemoPlay = FALSE;
    m_DemoPlayStarted = FALSE;
    m_DemoPlayStoped = FALSE;
    m_DemoSave = FALSE;
    m_DemoSaveStarted = FALSE;
    
    m_current_spectator = nullptr;
    m_msg_filter = nullptr;
    m_demoplay_control = nullptr;
    m_demo_info = nullptr;

    R_ASSERT(nullptr == g_player_hud);
    g_player_hud = xr_new<player_hud>();
    g_player_hud->load_default();

    hud_zones_list = nullptr;

    Msg("%s", Core.Params);

    m_lzo_working_memory = nullptr;
    m_lzo_working_buffer = nullptr;

    g_lua_parallel_gc = &level_lua_parallel_gc; // item 9 stage C3: the secondary thread's step
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the Lua memory for the measurement
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - пам'ять Lua для заміру
    g_lua_memory_kb = &level_lua_memory_kb;
}

CLevel::~CLevel() 
{
    g_lua_parallel_gc = nullptr; // item 9 stage C3: the step goes with the level
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the Lua memory goes with the level
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - пам'ять Lua йде разом із рівнем
    g_lua_memory_kb = nullptr;
    xr_delete(g_player_hud);
    delete_data(hud_zones_list);
    hud_zones_list = nullptr;

    Msg("- Destroying level");

    Engine.Event.Handler_Detach(eEntitySpawn, this);
    Engine.Event.Handler_Detach(eEnvironment, this);
    Engine.Event.Handler_Detach(eChangeTrack, this);
    Engine.Event.Handler_Detach(eDemoPlay, this);
    Engine.Event.Handler_Detach(eChangeRP, this);

    if (physics_world()) {
        destroy_physics_world();
        xr_delete(m_ph_commander_physics_worldstep);
    }

    // Destroy Particle Systems via range-based for loop
    for (auto* particle : m_StaticParticles) {
        CParticlesObject::Destroy(particle);
    }
    m_StaticParticles.clear();

    sound_registry.clear();

    // Destroy static sounds
    for (auto* snd : static_Sounds) {
        snd->destroy();
        xr_delete(snd);
    }
    static_Sounds.clear();

    xr_delete(m_level_sound_manager);
    xr_delete(m_space_restriction_manager);
    xr_delete(m_seniority_hierarchy_holder);
    xr_delete(m_client_spawn_manager);
    xr_delete(m_autosave_manager);

#ifdef DEBUG
    xr_delete(m_debug_renderer);
    xr_delete(m_level_debug);
#endif

    ai().script_engine().remove_script_process(ScriptEngine::eScriptProcessorLevel);

    xr_delete(game);
    xr_delete(game_events);
    xr_delete(m_pBulletManager);
    
    xr_delete(pStatGraphR);
    xr_delete(pStatGraphS);

    xr_delete(m_ph_commander);
    xr_delete(m_ph_commander_scripts);
    
    pObjects4CrPr.clear();
    pActors4CrPr.clear();

    ai().unload();

    xr_delete(m_map_manager);
    delete_data(m_game_task_manager);

    CTradeParameters::clean();

    if (g_tutorial && g_tutorial->m_pStoredInputReceiver == this)
        g_tutorial->m_pStoredInputReceiver = nullptr;

    if (g_tutorial2 && g_tutorial2->m_pStoredInputReceiver == this)
        g_tutorial2->m_pStoredInputReceiver = nullptr;

    if (IsDemoPlay()) {
        StopPlayDemo();
        if (m_reader) {
            FS.r_close(m_reader);
            m_reader = nullptr;
        }
    }
    
    xr_delete(m_msg_filter);
    xr_delete(m_demoplay_control);
    xr_delete(m_demo_info);
    
    if (IsDemoSave()) {
        StopSaveDemo();
    }
    
    deinit_compression();
}

const std::string& CLevel::name() const { return map_data.m_name; }

void CLevel::GetLevelInfo(CServerInfo* si) 
{
    if (Server && game) {
        Server->GetServerInfo(si);
    }
}

void CLevel::PrefetchSound(LPCSTR name) 
{
    string_path tmp;
    xr_strcpy(tmp, name);
    xr_strlwr(tmp);
    if (strext(tmp))
        *strext(tmp) = 0;
        
    shared_str snd_name = tmp;
    
    // C++17 init-statement for cleaner scoping
    if (auto it = sound_registry.find(snd_name); it == sound_registry.end()) {
        sound_registry[snd_name].create(snd_name.c_str(), st_Effect, sg_SourceType);
    }
}

int CLevel::get_RPID(LPCSTR /*name*/) {
    return -1;
}

void CLevel::cl_Process_Event(u16 dest, u16 type, NET_Packet& P) 
{
    // C++17 Init-statement to tightly scope the objects
    if (CObject* O = Objects.net_Find(dest); !O) {
#ifdef DEBUG
        Msg("* WARNING: c_EVENT[%d] to [%d]: unknown dest", type, dest);
#endif
        return;
    } else if (CGameObject* GO = smart_cast<CGameObject*>(O); !GO) {
#ifndef MASTER_GOLD
        Msg("! ERROR: c_EVENT[%d] : non-game-object", dest);
#endif
        return;
    } else {
        if (type != GE_DESTROY_REJECT) {
            if (type == GE_DESTROY) {
                Game().OnDestroy(GO);
            }
            GO->OnEvent(P, type);
        } else { 
            // Handle GE_DESTROY_REJECT
            u32 pos = P.r_tell();
            u16 id = P.r_u16();
            P.r_seek(pos);

            bool ok = true;
            CObject* D = Objects.net_Find(id);
            if (!D) {
#ifndef MASTER_GOLD
                Msg("! ERROR: c_EVENT[%d] : unknown dest", id);
#endif
                ok = false;
            }

            CGameObject* GD = smart_cast<CGameObject*>(D);
            if (!GD) {
#ifndef MASTER_GOLD
                Msg("! ERROR: c_EVENT[%d] : non-game-object", id);
#endif
                ok = false;
            }

            GO->OnEvent(P, GE_OWNERSHIP_REJECT);
            if (ok) {
                Game().OnDestroy(GD);
                GD->OnEvent(P, GE_DESTROY);
            }
        }
    }
}

// Written by Ivan Danko, 2026-12-10: Crowd ruler C-1 ( plan step 3c, the FPS with many NPC ) - the split of the frame's
// messages ( his test of 2026-12-10 19:22: a frame of 298.9 ms had "spawns+events" 259.7 ms, of it the spawns of the
// ruler N-0 ( g_sv_Spawn ) only 14.2 ms ). While "cpu_frame_stats 1" ProcessGameEvents measures each message of the
// queue by its kind: a spawn ( all of cl_Process_Spawn; of it g_sv_Spawn from the frame part FP_SPAWN, the rest = the
// server entity made, read and destroyed ), an event ( cl_Process_Event: by its type, and the three slowest with the
// object they went to ), the other messages. A message inside a message is a part of the outer one ( g_sv_Spawn gives
// GE_OWNERSHIP_TAKE straight to cl_Process_Event ). Once a frame ( CLevel::OnFrame, after the ruler N-0 ) a frame whose
// events took 5 ms or more, or whose spawns took 5 ms or more outside g_sv_Spawn, gets its lines "~ Events this frame".
// Only measured: the same game.
// Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-1 ( крок 3в плану, FPS з багатьма NPC ) - розклад повідомлень
// кадру ( його тест 2026-12-10 19:22: кадр 298.9 мс мав "spawns+events" 259.7 мс, з них появи заміру N-0
// ( g_sv_Spawn ) лише 14.2 мс ). Поки "cpu_frame_stats 1", ProcessGameEvents вимірює кожне повідомлення черги за його
// видом: поява ( увесь cl_Process_Spawn; з нього g_sv_Spawn - з частини кадру FP_SPAWN, решта - серверний об'єкт
// створено, прочитано й знищено ), подія ( cl_Process_Event: за її типом, і три найповільніші з об'єктом, якому вони
// йшли ), інші повідомлення. Повідомлення всередині повідомлення - частина зовнішнього ( g_sv_Spawn дає
// GE_OWNERSHIP_TAKE прямо до cl_Process_Event ). Раз на кадр ( CLevel::OnFrame, після заміру N-0 ) кадр, у якому події
// забрали 5 мс або більше, або поява забрала 5 мс або більше поза g_sv_Spawn, дає свої рядки "~ Events this frame".
// Лише замір: та сама гра.
namespace {
enum : u32 { CROWD_EV_SPAWN, CROWD_EV_EVENT, CROWD_EV_OTHER, CROWD_EV_KINDS };
const u32 CROWD_EV_TYPES = 64; // the types counted one by one, one slot more for the rest / ще одна комірка для решти

struct crowd_event_slow {
    u16 type;
    u64 ticks;
    string256 to; // the object it went to: its name ( its section ) / об'єкт, якому вона йшла: ім'я ( секція )
};

struct crowd_event_frame {
    u32 count[CROWD_EV_KINDS];
    u64 ticks[CROWD_EV_KINDS];
    u64 spawn_sv; // of the spawns: g_sv_Spawn ( FP_SPAWN ) / з появ: g_sv_Spawn ( FP_SPAWN )
    u32 type_count[CROWD_EV_TYPES + 1];
    u64 type_ticks[CROWD_EV_TYPES + 1];
    crowd_event_slow slow[3]; // the slowest first / найповільніша перша
    u32 slow_count;
};

crowd_event_frame ce_frame = {};
bool ce_busy = false; // an outer message is measured / вимірюється зовнішнє повідомлення

double ce_ms(u64 ticks) { return CPU::qpc_freq ? double(ticks) * 1000.0 / double(CPU::qpc_freq) : 0.0; }

// the names of the event types ( xrServerEntities\xrMessages.h ) / імена типів подій ( xrServerEntities\xrMessages.h )
struct crowd_event_name {
    u32 type;
    LPCSTR name;
};
#define CROWD_EV_NAME(n) {u32(n), #n}
const crowd_event_name ce_type_names[] = {
    CROWD_EV_NAME(GE_RESPAWN), CROWD_EV_NAME(GE_OWNERSHIP_TAKE), CROWD_EV_NAME(GE_OWNERSHIP_TAKE_MP_FORCED),
    CROWD_EV_NAME(GE_OWNERSHIP_REJECT), CROWD_EV_NAME(GE_TRANSFER_AMMO), CROWD_EV_NAME(GE_HIT), CROWD_EV_NAME(GE_DIE),
    CROWD_EV_NAME(GE_ASSIGN_KILLER), CROWD_EV_NAME(GE_DESTROY), CROWD_EV_NAME(GE_DESTROY_REJECT),
    CROWD_EV_NAME(GE_TELEPORT_OBJECT), CROWD_EV_NAME(GE_ADD_RESTRICTION), CROWD_EV_NAME(GE_REMOVE_RESTRICTION),
    CROWD_EV_NAME(GE_REMOVE_ALL_RESTRICTIONS), CROWD_EV_NAME(GE_BUY), CROWD_EV_NAME(GE_INFO_TRANSFER),
    CROWD_EV_NAME(GE_TRADE_SELL), CROWD_EV_NAME(GE_TRADE_BUY), CROWD_EV_NAME(GE_WPN_AMMO_ADD),
    CROWD_EV_NAME(GE_WPN_STATE_CHANGE), CROWD_EV_NAME(GE_ADDON_ATTACH), CROWD_EV_NAME(GE_ADDON_DETACH),
    CROWD_EV_NAME(GE_ADDON_CHANGE), CROWD_EV_NAME(GE_INSTALL_UPGRADE), CROWD_EV_NAME(GE_GRENADE_EXPLODE),
    CROWD_EV_NAME(GE_INV_ACTION), CROWD_EV_NAME(GE_INV_BOX_STATUS), CROWD_EV_NAME(GE_INV_OWNER_STATUS),
    CROWD_EV_NAME(GE_ZONE_STATE_CHANGE), CROWD_EV_NAME(GE_MOVE_ACTOR), CROWD_EV_NAME(GE_ACTOR_JUMPING),
    CROWD_EV_NAME(GE_ACTOR_MAX_POWER), CROWD_EV_NAME(GE_ACTOR_MAX_HEALTH), CROWD_EV_NAME(GE_CHANGE_POS),
    CROWD_EV_NAME(GE_GAME_EVENT), CROWD_EV_NAME(GE_CHANGE_VISUAL), CROWD_EV_NAME(GE_MONEY),
    CROWD_EV_NAME(GEG_PLAYER_ACTIVATE_SLOT), CROWD_EV_NAME(GEG_PLAYER_ITEM2SLOT), CROWD_EV_NAME(GEG_PLAYER_ITEM2BELT),
    CROWD_EV_NAME(GEG_PLAYER_ITEM2RUCK), CROWD_EV_NAME(GEG_PLAYER_ITEM_EAT), CROWD_EV_NAME(GEG_PLAYER_ITEM_SELL),
    CROWD_EV_NAME(GEG_PLAYER_ACTIVATEARTEFACT), CROWD_EV_NAME(GEG_PLAYER_WEAPON_HIDE_STATE),
    CROWD_EV_NAME(GEG_PLAYER_DISABLE_SPRINT), CROWD_EV_NAME(GEG_PLAYER_ATTACH_HOLDER),
    CROWD_EV_NAME(GEG_PLAYER_DETACH_HOLDER), CROWD_EV_NAME(GEG_PLAYER_PLAY_HEADSHOT_PARTICLE),
    CROWD_EV_NAME(GE_HIT_STATISTIC), CROWD_EV_NAME(GE_KILL_SOMEONE), CROWD_EV_NAME(GE_FREEZE_OBJECT),
    CROWD_EV_NAME(GE_LAUNCH_ROCKET), CROWD_EV_NAME(GEG_PLAYER_USE_BOOSTER), CROWD_EV_NAME(GE_REQUEST_PLAYERS_INFO),
};
#undef CROWD_EV_NAME

// a type without a name gives "?" / тип без імені дає "?"
LPCSTR ce_type_name(u32 type) {
    for (const crowd_event_name& n : ce_type_names)
        if (n.type == type)
            return n.name;
    return "?";
}

// one message of the queue: its time by its kind, at its end into this frame's record
// одне повідомлення черги: його час за його видом, у його кінці - до запису цього кадру
struct crowd_event_scope {
    u64 start;
    u32 kind;
    u16 type;
    u64 sv;       // a spawn: FP_SPAWN before it / поява: FP_SPAWN до неї
    string256 to; // an event: its object, read before the event / подія: її об'єкт, прочитаний до події
    crowd_event_scope(u16 id, u16 event_type, u16 dest, const CObjectList& objects) : start(frame_part_begin()) {
        if (!start)
            return;
        // a message inside a message is a part of the outer one / повідомлення всередині повідомлення - частина зовнішнього
        if (ce_busy) {
            start = 0;
            return;
        }
        ce_busy = true;
        const u32 message = id;
        kind = message == M_SPAWN ? CROWD_EV_SPAWN : (message == M_EVENT ? CROWD_EV_EVENT : CROWD_EV_OTHER);
        type = event_type;
        sv = 0;
        if (kind == CROWD_EV_SPAWN) {
            u32 calls = 0;
            frame_part_read(FP_SPAWN, sv, calls);
        } else if (kind == CROWD_EV_EVENT) {
            const CObject* O = objects.net_Find(dest);
            const shared_str name = O ? O->cName() : shared_str();
            const shared_str section = O ? O->cNameSect() : shared_str();
            xr_sprintf(to, "%.100s ( %.100s )", name.c_str() ? name.c_str() : "?",
                       section.c_str() ? section.c_str() : "?");
        }
        // the message's time from here, without the reads above / час повідомлення звідси, без читань вище
        start = frame_part_now();
    }
    ~crowd_event_scope() {
        if (!start)
            return;
        const u64 ticks = frame_part_now() - start;
        ce_busy = false;
        crowd_event_frame& f = ce_frame;
        f.count[kind]++;
        f.ticks[kind] += ticks;
        if (kind == CROWD_EV_SPAWN) {
            u64 sv_now = 0;
            u32 calls = 0;
            frame_part_read(FP_SPAWN, sv_now, calls);
            f.spawn_sv += sv_now >= sv ? sv_now - sv : 0;
        }
        if (kind != CROWD_EV_EVENT)
            return;
        const u32 event_type = type;
        const u32 slot = event_type < CROWD_EV_TYPES ? event_type : CROWD_EV_TYPES;
        f.type_count[slot]++;
        f.type_ticks[slot] += ticks;
        u32 at = f.slow_count;
        while (at && f.slow[at - 1].ticks < ticks)
            --at;
        if (at >= 3)
            return;
        for (u32 i = (f.slow_count < 3 ? f.slow_count : 2); i > at; --i)
            f.slow[i] = f.slow[i - 1];
        f.slow[at].type = type;
        f.slow[at].ticks = ticks;
        xr_strcpy(f.slow[at].to, to);
        if (f.slow_count < 3)
            f.slow_count++;
    }
    crowd_event_scope(const crowd_event_scope&) = delete;
    crowd_event_scope& operator=(const crowd_event_scope&) = delete;
};

// CLevel::OnFrame, once a frame after the ruler N-0: the lines of a frame whose events took 5 ms or more, or whose
// spawns took 5 ms or more outside g_sv_Spawn; then from zero
// CLevel::OnFrame, раз на кадр після заміру N-0: рядки кадру, у якому події забрали 5 мс або більше, або поява
// забрала 5 мс або більше поза g_sv_Spawn; потім з нуля
void crowd_events_print() {
    crowd_event_frame& f = ce_frame;
    const u32 messages = f.count[CROWD_EV_SPAWN] + f.count[CROWD_EV_EVENT] + f.count[CROWD_EV_OTHER];
    if (!messages)
        return;
    const u64 spawn_rest = f.ticks[CROWD_EV_SPAWN] > f.spawn_sv ? f.ticks[CROWD_EV_SPAWN] - f.spawn_sv : 0;
    if (ce_ms(f.ticks[CROWD_EV_EVENT]) >= 5.0 || ce_ms(spawn_rest) >= 5.0) {
        Msg("~ Events this frame ( Crowd C-1 ): %u messages, %.1f ms | spawns %u, %.1f ms ( g_sv_Spawn %.1f ms, the rest "
            "%.1f ms ) | events %u, %.1f ms | other %u, %.1f ms",
            messages, ce_ms(f.ticks[CROWD_EV_SPAWN] + f.ticks[CROWD_EV_EVENT] + f.ticks[CROWD_EV_OTHER]),
            f.count[CROWD_EV_SPAWN], ce_ms(f.ticks[CROWD_EV_SPAWN]), ce_ms(f.spawn_sv), ce_ms(spawn_rest),
            f.count[CROWD_EV_EVENT], ce_ms(f.ticks[CROWD_EV_EVENT]), f.count[CROWD_EV_OTHER],
            ce_ms(f.ticks[CROWD_EV_OTHER]));
        if (f.count[CROWD_EV_EVENT]) {
            // up to 6 types, the slowest first / до 6 типів, найповільніший перший
            string1024 line;
            xr_strcpy(line, "~   events by type:");
            bool shown[CROWD_EV_TYPES + 1] = {};
            for (u32 n = 0; n < 6; ++n) {
                u32 best = CROWD_EV_TYPES + 1;
                for (u32 i = 0; i <= CROWD_EV_TYPES; ++i)
                    if (f.type_count[i] && !shown[i] && (best > CROWD_EV_TYPES || f.type_ticks[i] > f.type_ticks[best]))
                        best = i;
                if (best > CROWD_EV_TYPES)
                    break;
                shown[best] = true;
                string128 item;
                if (best < CROWD_EV_TYPES)
                    xr_sprintf(item, "%s %s ( %u ) %u, %.1f ms", n ? " |" : "", ce_type_name(best), best,
                               f.type_count[best], ce_ms(f.type_ticks[best]));
                else
                    xr_sprintf(item, "%s ? ( %u and more ) %u, %.1f ms", n ? " |" : "", CROWD_EV_TYPES,
                               f.type_count[best], ce_ms(f.type_ticks[best]));
                xr_strcat(line, item);
            }
            Msg("%s", line);
        }
        for (u32 i = 0; i < f.slow_count; ++i)
            Msg("~   slowest event %u: %s ( %u ) to %s, %.1f ms", i + 1, ce_type_name(f.slow[i].type),
                u32(f.slow[i].type), f.slow[i].to, ce_ms(f.slow[i].ticks));
    }
    f = crowd_event_frame();
}
} // namespace

// Written by Ivan Danko, 2026-12-09: plan "3+" step 1 - the spawn spread. A squad that comes online sends all its objects to the
// client at once, and one frame spawned them all ( ruler N-0, run 39: 26..42 objects in one frame, 21..53 ms, 60..69 %
// of it the NPC script binders' net_spawn ). Now the call of CLevel::OnFrame gives the events of one frame
// "g_spawn_spread_ms" ms: when they took it, a spawn without a parent and all events after it stay in the queue, in
// their order, for the next frame. Objects with a parent ( an NPC's items ) and events go on, so an NPC comes with its
// items in one frame, as before; the first event of a frame always goes. Not in the level's precache frames ( the level
// load spawns everything at once, as before ) and not in the other callers ( remove_objects, ClearAllObjects,
// g_bDebugEvents ). 0 = all in one frame, as before.
// Написано (Ivan Danko, 2026-12-09): план "3+" крок 1 - розподіл появи об'єктів. Загін, що виходить онлайн, надсилає клієнту
// всі свої об'єкти одразу, і один кадр створював їх усі ( замір N-0, прогін 39: 26..42 об'єкти в одному кадрі,
// 21..53 мс, з них 60..69 % - net_spawn скриптових біндерів NPC ). Тепер виклик з CLevel::OnFrame дає подіям одного
// кадру "g_spawn_spread_ms" мс: коли їх витрачено, поява без батька й усі події після неї лишаються в черзі, у своєму
// порядку, до наступного кадру. Об'єкти з батьком ( речі NPC ) і події йдуть далі, тож NPC з'являється разом зі
// своїми речами в одному кадрі, як раніше; перша подія кадру йде завжди. Не діє в кадрах передкешування рівня
// ( завантаження рівня створює все одразу, як раніше ) та в інших викликах ( remove_objects, ClearAllObjects,
// g_bDebugEvents ). 0 = усе в одному кадрі, як раніше.
float g_spawn_spread_ms = 2.f;

namespace {
bool spawn_spread_frame = false; // set only around the call of CLevel::OnFrame / лише навколо виклику з CLevel::OnFrame
u32 spawn_spread_waiting = 0;    // spawns left for the next frames ( the log line ) / появи, лишені на наступні кадри

// a spawn without a parent ( an object of its own, not an item of another one ); the packet as Spawn_Write writes it
// ( xrServer_Object_Base.cpp ): the section, the name, u8 game id, u8 RP, the position, the angle, u16 RespawnTime,
// u16 ID, u16 ID_Parent
// поява без батька ( окремий об'єкт, а не річ іншого ); пакет такий, як його пише Spawn_Write
// ( xrServer_Object_Base.cpp ): секція, ім'я, u8 game id, u8 RP, позиція, кут, u16 RespawnTime, u16 ID, u16 ID_Parent
bool spawn_without_parent(const NET_Event& E) {
    if (E.ID != M_SPAWN)
        return false;
    NET_Packet P;
    E.implication(P);
    u16 head;
    P.r_begin(head);
    P.skip_stringZ();
    P.skip_stringZ();
    P.r_advance(sizeof(u8) + sizeof(u8) + 2 * sizeof(Fvector) + sizeof(u16) + sizeof(u16));
    return P.r_u16() == 0xffff;
}
} // namespace

void CLevel::ProcessGameEvents() 
{
    NET_Packet P;
    u32 svT = timeServer() - NET_Latency;
    // Written by Ivan Danko, 2026-12-09: plan "3+" step 1 - the spawn spread ( above ): the budget of this call
    // Написано (Ivan Danko, 2026-12-09): план "3+" крок 1 - розподіл появи ( вище ): бюджет цього виклику
    const bool spread = spawn_spread_frame && g_spawn_spread_ms > 0.f;
    const u64 spread_start = spread ? CPU::QPC() : 0;
    const u64 spread_budget = spread ? u64(double(g_spawn_spread_ms) * double(CPU::qpc_freq) / 1000.0) : 0;
    spawn_spread_waiting = 0;

    while (game_events->available(svT)) {
        // the budget is spent: this spawn without a parent and all after it wait for the next frame
        // бюджет витрачено: ця поява без батька й усе після неї чекають наступного кадру
        if (spread && CPU::QPC() - spread_start >= spread_budget &&
            spawn_without_parent(game_events->queue.front())) {
            spawn_spread_waiting = u32(std::count_if(game_events->queue.begin(), game_events->queue.end(),
                                                     [](const NET_Event& E) { return E.ID == M_SPAWN; }));
            break;
        }
        u16 ID, dest, type;
        game_events->get(ID, dest, type, P);
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-1 - this message measured by its kind ( crowd_event_scope
        // above; only while "cpu_frame_stats 1" )
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-1 - це повідомлення вимірюється за його видом
        // ( crowd_event_scope вище; лише поки "cpu_frame_stats 1" )
        const crowd_event_scope crowd_event(ID, type, dest, Objects);

        switch (ID) {
        case M_SPAWN: {
            u16 dummy16;
            P.r_begin(dummy16);
            cl_Process_Spawn(P);
            break;
        }
        case M_EVENT: {
            cl_Process_Event(dest, type, P);
            break;
        }
        case M_MOVE_PLAYERS: {
            u8 Count = P.r_u8();
            for (u8 i = 0; i < Count; i++) {
                u16 NetID = P.r_u16();
                Fvector NewPos, NewDir;
                P.r_vec3(NewPos);
                P.r_vec3(NewDir);

                if (CActor* OActor = smart_cast<CActor*>(Objects.net_Find(NetID)); OActor) {
                    OActor->MoveActor(NewPos, NewDir);
                } else {
                    break; 
                }
            }
            NET_Packet PRespond;
            PRespond.w_begin(M_MOVE_PLAYERS_RESPOND);
            Send(PRespond, net_flags(TRUE, TRUE));
            break;
        }
        case M_STATISTIC_UPDATE: {
            if (GameID() != eGameIDSingle)
                Game().m_WeaponUsageStatistic->OnUpdateRequest(&P);
            break;
        }
        case M_FILE_TRANSFER:
            break;
        case M_GAMEMESSAGE: {
            Game().OnGameMessage(P);
            break;
        }
        default: 
            VERIFY(0); 
            break;
        }
    }

    if (OnServer() && GameID() != eGameIDSingle) {
        Game().m_WeaponUsageStatistic->Send_Check_Respond();
    }
}

void CLevel::MakeReconnect() 
{
    if (!Engine.Event.Peek("KERNEL:disconnect")) {
        Engine.Event.Defer("KERNEL:disconnect");
        
        char const* server_options = m_caServerOptions.c_str() ? xr_strdup(*m_caServerOptions) : xr_strdup("");
        char const* client_options = m_caClientOptions.c_str() ? xr_strdup(*m_caClientOptions) : xr_strdup("");
        
        Engine.Event.Defer("KERNEL:start", size_t(server_options), size_t(client_options));
    }
}

void CLevel::OnFrame() 
{
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the blocks of this function that have no frame part are
    // timed one by one ( frame_parts.h FC6_*; "cpu_frame_stats 1" only; device.cpp prints them ). This one: the
    // electronics and the feel touch update
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блоки цієї функції, що не мають частини кадру,
    // вимірюються кожен окремо ( frame_parts.h FC6_*; лише "cpu_frame_stats 1"; їх друкує device.cpp ). Цей:
    // електроніка й оновлення feel touch
    const u64 c6_feel_touch = frame_c6_begin();
    const float electronics_step = std::max(0.f, Device.fTimeDelta) * 0.5f;
    m_electronics_problems += clampr(m_electronics_target - m_electronics_problems,
                                    -electronics_step, electronics_step);
#ifdef DEBUG
    DBG_RenderUpdate();
#endif 

    Fvector temp_vector;
    m_feel_deny.feel_touch_update(temp_vector, 0.f);
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "feel touch"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "feel touch"
    frame_c6_end(FC6_FEEL_TOUCH, c6_feel_touch);

    psDeviceFlags.set(rsDisableObjectsAsCrows, GameID() != eGameIDSingle);

    Device.Statistic->TEST0.Begin();
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the bullets as a part
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - кулі як частина
    const u64 fp_bullets = frame_part_begin();
    BulletManager().CommitEvents();
    frame_part_end(FP_BULLETS, fp_bullets);
    Device.Statistic->TEST0.End();

    if (net_isDisconnected()) {
        if (OnClient() && GameID() != eGameIDSingle) {
#ifdef DEBUG
            Msg("--- I'm disconnected, so clear all objects...");
#endif
            ClearAllObjects();
        }
        Engine.Event.Defer("kernel:disconnect");
        return;
    } else {
        Device.Statistic->netClient1.Begin();
        // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the network receive as a part
        // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - приймання мережі як частина
        const u64 fp_net_receive = frame_part_begin();
        ClientReceive();
        frame_part_end(FP_NET_RECEIVE, fp_net_receive);
        Device.Statistic->netClient1.End();
    }

    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - spawns and events as a part
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - появи й події як частина
    const u64 fp_events = frame_part_begin();
    // Written by Ivan Danko, 2026-12-09: plan "3+" step 1 - the spawn spread: only this call has the budget, and not in the level's
    // precache frames
    // Написано (Ivan Danko, 2026-12-09): план "3+" крок 1 - розподіл появи: бюджет має лише цей виклик, і не в кадрах передкешування
    // рівня
    spawn_spread_frame = Device.dwPrecacheFrame == 0;
    ProcessGameEvents();
    spawn_spread_frame = false;
    frame_part_end(FP_EVENTS, fp_events);
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the block "ruler prints": the lines of N-0, C-1, C-2 and
    // the "Spawn spread" line below
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блок "ruler prints": рядки N-0, C-1, C-2 і рядок
    // "Spawn spread" нижче
    const u64 c6_ruler_prints = frame_c6_begin();
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - a frame whose spawns took 5 ms or more: its lines ( "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - кадр, у якому поява забрала 5 мс або більше: його рядки ( лише "cpu_frame_stats 1" )
    spawn_ruler_print();
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-1 - a frame whose events took 5 ms or more, or whose spawns took
    // 5 ms or more outside g_sv_Spawn: its lines ( "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-1 - кадр, у якому події забрали 5 мс або більше, або поява
    // забрала 5 мс або більше поза g_sv_Spawn: його рядки ( лише "cpu_frame_stats 1" )
    crowd_events_print();
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - every 5 s the lines of the NPC update split
    // ( "cpu_frame_stats 1" only; ai\stalker\ai_stalker.cpp )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - кожні 5 с рядки розкладу оновлення NPC
    // ( лише "cpu_frame_stats 1"; ai\stalker\ai_stalker.cpp )
    crowd_npc_print();
    // Written by Ivan Danko, 2026-12-09: plan "3+" step 1 - with "cpu_frame_stats 1" a frame that left spawns for the next frames
    // says how many
    // Написано (Ivan Danko, 2026-12-09): план "3+" крок 1 - з "cpu_frame_stats 1" кадр, що лишив появи на наступні кадри, каже,
    // скільки
    if (ps_cpu_frame_stats && spawn_spread_waiting)
        Msg("~ Spawn spread: %u spawns wait for the next frames ( g_spawn_spread_ms %.1f )", spawn_spread_waiting,
            g_spawn_spread_ms);
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "ruler prints", then the block
    // "net correction"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "ruler prints", потім блок "net correction"
    frame_c6_end(FC6_RULER_PRINTS, c6_ruler_prints);
    const u64 c6_net_correction = frame_c6_begin();

    if (m_bNeed_CrPr)
        make_NetCorrectionPrediction();
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "net correction", then the block "map"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "net correction", потім блок "map"
    frame_c6_end(FC6_NET_CORRECTION, c6_net_correction);
    const u64 c6_map = frame_c6_begin();

    if (g_mt_config.test(mtMap))
        Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(m_map_manager, &CMapManager::Update));
    else
        MapManager().Update();
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "map"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "map"
    frame_c6_end(FC6_MAP, c6_map);

    if (IsGameTypeSingle() && Device.dwPrecacheFrame == 0) {
        // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the tasks as a part
        // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - завдання як частина
        const u64 fp_tasks = frame_part_begin();
        GameTaskManager().UpdateTasks();
        frame_part_end(FP_TASKS, fp_tasks);
    }

    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the block "level base call": IGame_Level::OnFrame as a
    // whole, a reference ( the objects call, the sound acoustics, the HUD and the ambience in it are timed there )
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блок "level base call": IGame_Level::OnFrame повністю,
    // довідковий ( виклик об'єктів, акустика звуку, HUD і ambience у ньому мають свій час там )
    const u64 c6_level_base = frame_c6_begin();
    inherited::OnFrame();
    m_hand_clock.Update(*this);
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "level base call"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "level base call"
    frame_c6_end(FC6_LEVEL_BASE, c6_level_base);

    if (!psDeviceFlags.test(rsStatistic)) {
#ifdef DEBUG
        if (pStatGraphR)
            xr_delete(pStatGraphR);
#endif
    }
#ifdef DEBUG
    g_pGamePersistent->Environment().m_paused = m_bEnvPaused;
#endif

    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the block "game time"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блок "game time"
    const u64 c6_game_time = frame_c6_begin();
    g_pGamePersistent->Environment().SetGameTime(GetEnvironmentGameDayTimeSec(), game->GetEnvironmentGameTimeFactor());
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "game time"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "game time"
    frame_c6_end(FC6_GAME_TIME, c6_game_time);

    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the level scripts as a part
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - скрипти рівня як частина
    const u64 fp_level_scripts = frame_part_begin();
    ai().script_engine().script_process(ScriptEngine::eScriptProcessorLevel)->update();
    frame_part_end(FP_LEVEL_SCRIPTS, fp_level_scripts);
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the block "physics commands"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блок "physics commands"
    const u64 c6_ph_commands = frame_c6_begin();
    m_ph_commander->update();
    m_ph_commander_scripts->update();
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "physics commands"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "physics commands"
    frame_c6_end(FC6_PH_COMMANDS, c6_ph_commands);

    Device.Statistic->TEST0.Begin();
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the bullets as a part
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - кулі як частина
    const u64 fp_bullets_render = frame_part_begin();
    BulletManager().CommitRenderSet();
    frame_part_end(FP_BULLETS, fp_bullets_render);
    Device.Statistic->TEST0.End();

    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the block "level sounds"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блок "level sounds"
    const u64 c6_level_sounds = frame_c6_begin();
    if (g_mt_config.test(mtLevelSounds))
        Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(m_level_sound_manager, &CLevelSoundManager::Update));
    else
        m_level_sound_manager->Update();
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "level sounds"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "level sounds"
    frame_c6_end(FC6_LEVEL_SOUNDS, c6_level_sounds);
        
    if (g_mt_config.test(mtLUA_GC) && !lua_workbench::Live().Attached())
        Device.seqParallel.push_back(fastdelegate::FastDelegate0<>(this, &CLevel::script_gc));
    else
        script_gc();

    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the block "stat graph"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - блок "stat graph"
    const u64 c6_stat_graph = frame_c6_begin();
    if (pStatGraphR) {
        static constexpr float fRPC_Mult = 10.0f;
        static constexpr float fRPS_Mult = 1.0f;

        pStatGraphR->AppendItem(float(m_dwRPC) * fRPC_Mult, 0xffff0000, 1);
        pStatGraphR->AppendItem(float(m_dwRPS) * fRPS_Mult, 0xff00ff00, 0);
    }
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-6 - the end of the block "stat graph"
    // Створено (Ivan Danko, 2026-12-10): замір Crowd C-6 - кінець блоку "stat graph"
    frame_c6_end(FC6_STAT_GRAPH, c6_stat_graph);
}

void CLevel::script_gc() { 
    if (ps_lua_parallel_gc) // item 9 stage C3: the secondary thread collects ( device.cpp )
        return;
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the collector step as a part
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - крок збирача як частина
    frame_part_scope fp_lua_gc(FP_LUA_GC);
    lua_gc(ai().script_engine().lua(), LUA_GCSTEP, psLUA_GCSTEP); 
}

float CLevel::ScopeLensFov() const
{
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return 0.f;

    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    if (!weapon || !weapon->ScopeLensShouldRender())
        return 0.f;

    return weapon->ScopeLensFov();
}

float CLevel::ScopeLensBlend() const
{
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return 0.f;

    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    return weapon && weapon->ScopeLensShouldRender() ? weapon->ScopeLensBlend() : 0.f;
}

u8 CLevel::ScopeLensMode() const
{
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return 0;
    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    return weapon && weapon->ScopeLensShouldRender() ? weapon->ScopeLensMode() : 0;
}

void CLevel::ScopeLensGlass(float* params) const
{
    IGame_Level::ScopeLensGlass(params);
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return;
    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    if (weapon && weapon->ScopeLensShouldRender())
        weapon->ScopeLensGlass(params);
}

void CLevel::ScopeLensElectronics(float* params) const
{
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return;
    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    if (weapon && weapon->ScopeLensShouldRender())
        weapon->ScopeLensElectronics(params);
}

void CLevel::WeaponComputerDisplay(float* params) const
{
    const auto* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return;

    const auto* weapon = smart_cast<const CWeaponMagazined*>(actor->inventory().ActiveItem());
    if (weapon && !weapon->IsHidden()) {
        params[0] = weapon->RechargeProgress();
        params[1] = clampr(m_electronics_problems * 0.1f, 0.f, 1.f);
        params[2] = clampr(weapon->GetCondition(), 0.f, 1.f);
    }
}

void CLevel::ScopeLensGauss(float* params) const
{
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return;
    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    if (weapon && weapon->ScopeLensShouldRender()) {
        params[0] = weapon->ScopeLensAberration();
        params[1] = m_electronics_problems * 0.1f;
    }
}

bool CLevel::ChangeElectronicsProblems(int delta)
{
    if (delta < 0 && m_electronics_target <= 0.f)
        return false;
    m_electronics_target = std::max(0.f, m_electronics_target + float(delta));
    return true;
}

bool CLevel::ResetElectronicsProblems()
{
    m_electronics_target = 0.f;
    return true;
}

bool CLevel::ApplyElectronicsProblems()
{
    m_electronics_problems = m_electronics_target;
    return true;
}

bool CLevel::ScopeLensHasDetector() const
{
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return false;
    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    return weapon && weapon->HasScopeDetector();
}

u32 CLevel::ScopeLensTargets(float* targets, u32 capacity) const
{
    if (!capacity)
        return 0;
    const CActor* actor = smart_cast<const CActor*>(CurrentViewEntity());
    if (!actor || actor->cam_Active() != actor->cam_FirstEye())
        return 0;
    const CWeapon* weapon = smart_cast<const CWeapon*>(actor->inventory().ActiveItem());
    if (!weapon || !weapon->HasScopeDetector())
        return 0;

    Fmatrix lens_projection, lens_full;
    lens_projection.build_projection(deg2rad(weapon->ScopeLensFov()), Device.fASPECT,
        VIEWPORT_NEAR, g_pGamePersistent->Environment().CurrentEnv->far_plane);
    lens_full.mul(lens_projection, Device.mView);

    u32 count = 0;
    const CVisualMemoryManager::VISIBLES& visible = actor->memory().visual().objects();
    for (const auto& entry : visible) {
        const CGameObject* object = smart_cast<const CGameObject*>(entry.m_object);
        const CEntityAlive* alive = smart_cast<const CEntityAlive*>(entry.m_object);
        if (!object || !alive || !alive->g_Alive() || !object->Visual() ||
            !actor->memory().visual().visible_now(object))
            continue;

        Fvector camera_pos;
        Device.mView.transform_tiny(camera_pos, object->Position());
        if (camera_pos.z <= VIEWPORT_NEAR)
            continue;

        Fmatrix xform;
        xform.mul(lens_full, object->XFORM());
        const Fbox& box = object->Visual()->getVisData().box;
        float left = 1.f, top = 1.f, right = 0.f, bottom = 0.f;
        for (u32 corner = 0; corner < 8; ++corner) {
            Fvector point;
            box.getpoint(corner, point);
            xform.transform(point);
            left = std::min(left, (1.f + point.x) * 0.5f);
            right = std::max(right, (1.f + point.x) * 0.5f);
            top = std::min(top, (1.f - point.y) * 0.5f);
            bottom = std::max(bottom, (1.f - point.y) * 0.5f);
        }
        if (left >= right || top >= bottom || right <= 0.f || left >= 1.f ||
            bottom <= 0.f || top >= 1.f)
            continue;
        targets[count * 4 + 0] = std::max(0.f, left);
        targets[count * 4 + 1] = std::max(0.f, top);
        targets[count * 4 + 2] = std::min(1.f, right);
        targets[count * 4 + 3] = std::min(1.f, bottom);
        if (++count == capacity)
            break;
    }
    return count;
}

void CLevel::OnRender() 
{
    inherited::OnRender();

    if (!game)
        return;

    Game().OnRender();
    BulletManager().Render();
    HUD().RenderUI();

#ifdef DEBUG
    draw_wnds_rects();
    physics_world()->OnRender();

    if (ai().get_level_graph())
        ai().level_graph().render();

#ifdef DEBUG_PRECISE_PATH
    test_precise_path();
#endif

    if (CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(Level().CurrentEntity()); stalker)
        stalker->OnRender();

    if (bDebug) {
        for (u32 I = 0; I < Level().Objects.o_count(); I++) {
            CObject* _O = Level().Objects.o_get_by_iterator(I);

            if (auto* stalker = smart_cast<CAI_Stalker*>(_O)) stalker->OnRender();
            if (auto* monster = smart_cast<CCustomMonster*>(_O)) monster->OnRender();
            if (auto* physic_object = smart_cast<CPhysicObject*>(_O)) physic_object->OnRender();
            if (auto* space_restrictor = smart_cast<CSpaceRestrictor*>(_O)) space_restrictor->OnRender();
            if (auto* climable = smart_cast<CClimableObject*>(_O)) climable->OnRender();
            if (auto* team_base_zone = smart_cast<CTeamBaseZone*>(_O)) team_base_zone->OnRender();

            if (GameID() != eGameIDSingle) {
                if (auto* pIItem = smart_cast<CInventoryItem*>(_O)) pIItem->OnRender();
            }

            if (dbg_net_Draw_Flags.test(dbg_draw_skeleton)) {
                if (CGameObject* pGO = smart_cast<CGameObject*>(_O); pGO && pGO != Level().CurrentViewEntity() && !pGO->H_Parent()) {
                    if (pGO->Position().distance_to_sqr(Device.vCameraPosition) < 400.0f) {
                        pGO->dbg_DrawSkeleton();
                    }
                }
            }
        }
        
        if (Server && Server->game)
            Server->game->OnRender();
            
        ObjectSpace.dbgRender();

        UI().Font().pFontStat->OutSet(170, 630);
        UI().Font().pFontStat->SetHeight(16.0f);
        UI().Font().pFontStat->SetColor(0xffff0000);

        if (Server) UI().Font().pFontStat->OutNext("Client Objects:      [%d]", Server->GetEntitiesNum());
        UI().Font().pFontStat->OutNext("Server Objects:      [%d]", Objects.o_count());
        UI().Font().pFontStat->OutNext("Interpolation Steps: [%d]", Level().GetInterpolationSteps());
        if (Server) UI().Font().pFontStat->OutNext("Server updates size: [%d]", Server->GetLastUpdatesSize());
        
        UI().Font().pFontStat->SetHeight(8.0f);
    }
    
    if (bDebug) {
        DBG().draw_object_info();
        DBG().draw_text();
        DBG().draw_level_info();
    }

    debug_renderer().render();
    DBG().draw_debug_text();

    if (psAI_Flags.is(aiVision)) {
        for (u32 I = 0; I < Level().Objects.o_count(); I++) {
            if (auto* stalker = smart_cast<CAI_Stalker*>(Objects.o_get_by_iterator(I)))
                stalker->dbg_draw_vision();
        }
    }

    if (psAI_Flags.test(aiDrawVisibilityRays)) {
        for (u32 I = 0; I < Level().Objects.o_count(); I++) {
            if (auto* stalker = smart_cast<CAI_Stalker*>(Objects.o_get_by_iterator(I)))
                stalker->dbg_draw_visibility_rays();
        }
    }
#endif
}

void CLevel::OnEvent(EVENT E, u64 P1, u64 /*P2*/) 
{
    if (E == eEntitySpawn) {
        char Name[128] = {0};
        sscanf(LPCSTR(P1), "%s", Name);
        Level().g_cl_Spawn(Name, 0xff, M_SPAWN_OBJECT_LOCAL, Fvector().set(0, 0, 0));
    } else if (E == eChangeRP && P1) {
    } else if (E == eDemoPlay && P1) {
        char* name = (char*)P1;
        string_path RealName;
        xr_strcpy(RealName, name);
        xr_strcat(RealName, ".xrdemo");
        Cameras().AddCamEffector(xr_new<CDemoPlay>(RealName, 1.3f, 0));
    } else if (E == eChangeTrack && P1) {
    } else if (E == eEnvironment) {
    }
}

void CLevel::AddObject_To_Objects4CrPr(CGameObject* pObj) 
{
    if (!pObj) return;
    if (std::find(pObjects4CrPr.begin(), pObjects4CrPr.end(), pObj) == pObjects4CrPr.end()) {
        pObjects4CrPr.push_back(pObj);
    }
}

void CLevel::AddActor_To_Actors4CrPr(CGameObject* pActor) 
{
    if (!pActor || !smart_cast<CActor*>(pActor)) return;
    if (std::find(pActors4CrPr.begin(), pActors4CrPr.end(), pActor) == pActors4CrPr.end()) {
        pActors4CrPr.push_back(pActor);
    }
}

void CLevel::RemoveObject_From_4CrPr(CGameObject* pObj) 
{
    if (!pObj) return;

    if (auto it = std::find(pObjects4CrPr.begin(), pObjects4CrPr.end(), pObj); it != pObjects4CrPr.end()) {
        pObjects4CrPr.erase(it);
    }

    if (auto it = std::find(pActors4CrPr.begin(), pActors4CrPr.end(), pObj); it != pActors4CrPr.end()) {
        pActors4CrPr.erase(it);
    }
}

void CLevel::make_NetCorrectionPrediction() 
{
    m_bNeed_CrPr = false;
    m_bIn_CrPr = true;
    u64 NumPhSteps = physics_world()->StepsNum();
    physics_world()->StepsNum() -= m_dwNumSteps;
    
    if (ph_console::g_bDebugDumpPhysicsStep && m_dwNumSteps > 10) {
        Msg("!!!TOO MANY PHYSICS STEPS FOR CORRECTION PREDICTION = %d !!!", m_dwNumSteps);
        m_dwNumSteps = 10;
    }
    
    physics_world()->Freeze();

    for (auto* pObj : pObjects4CrPr) {
        if (pObj) pObj->PH_B_CrPr();
    }

    for (u32 i = 0; i < m_dwNumSteps; i++) {
        physics_world()->Step();
        for (auto* pActor : pActors4CrPr) {
            if (pActor && !pActor->CrPr_IsActivated()) {
                pActor->PH_B_CrPr();
            }
        }
    }

    for (auto* pObj : pObjects4CrPr) {
        if (pObj) pObj->PH_I_CrPr();
    }

    if (!InterpolationDisabled()) {
        for (u32 i = 0; i < lvInterpSteps; i++) {
            physics_world()->Step();
        }
        for (auto* pObj : pObjects4CrPr) {
            if (pObj) pObj->PH_A_CrPr();
        }
    }
    
    physics_world()->UnFreeze();

    physics_world()->StepsNum() = NumPhSteps;
    m_dwNumSteps = 0;
    m_bIn_CrPr = false;

    pObjects4CrPr.clear();
    pActors4CrPr.clear();
}

u32 CLevel::GetInterpolationSteps() const { return lvInterpSteps; }

void CLevel::UpdateDeltaUpd(u32 LastTime) 
{
    u32 CurrentDelta = LastTime - m_dwLastNetUpdateTime;
    if (CurrentDelta < m_dwDeltaUpdate)
        CurrentDelta = iFloor(float(m_dwDeltaUpdate * 10 + CurrentDelta) / 11);

    m_dwLastNetUpdateTime = LastTime;
    m_dwDeltaUpdate = CurrentDelta;

    if (0 == g_cl_lvInterp)
        ReculcInterpolationSteps();
    else if (g_cl_lvInterp > 0)
        lvInterpSteps = iCeil(g_cl_lvInterp / fixed_step);
}

void CLevel::ReculcInterpolationSteps() const 
{
    lvInterpSteps = std::clamp(iFloor(float(m_dwDeltaUpdate) / (fixed_step * 1000)), 3, 60);
}

bool CLevel::InterpolationDisabled() { return g_cl_lvInterp < 0; }

void CLevel::PhisStepsCallback(u32 Time0, u32 Time1) 
{
    if (!Level().game || GameID() == eGameIDSingle)
        return;
}

void CLevel::SetNumCrSteps(u32 NumSteps) 
{
    m_bNeed_CrPr = true;
    if (m_dwNumSteps > NumSteps)
        return;
    m_dwNumSteps = NumSteps;
    if (m_dwNumSteps > 1000000) {
        VERIFY(0);
    }
}

ALife::_TIME_ID CLevel::GetStartGameTime() { return game->GetStartGameTime(); }
ALife::_TIME_ID CLevel::GetGameTime() { return game->GetGameTime(); }
ALife::_TIME_ID CLevel::GetEnvironmentGameTime() { return game->GetEnvironmentGameTime(); }

u8 CLevel::GetDayTime() 
{
    u32 dummy32, hours;
    GetGameDateTime(dummy32, dummy32, dummy32, hours, dummy32, dummy32, dummy32);
    VERIFY(hours < 256);
    return u8(hours);
}

float CLevel::GetGameDayTimeSec() {
    return (float(s64(GetGameTime() % (24 * 60 * 60 * 1000))) / 1000.f);
}

u32 CLevel::GetGameDayTimeMS() { 
    return (u32(s64(GetGameTime() % (24 * 60 * 60 * 1000)))); 
}

float CLevel::GetEnvironmentGameDayTimeSec() {
    return (float(s64(GetEnvironmentGameTime() % (24 * 60 * 60 * 1000))) / 1000.f);
}

void CLevel::GetGameDateTime(u32& year, u32& month, u32& day, u32& hours, u32& mins, u32& secs, u32& milisecs) 
{
    split_time(GetGameTime(), year, month, day, hours, mins, secs, milisecs);
}

float CLevel::GetGameTimeFactor() { return game->GetGameTimeFactor(); }
void CLevel::SetGameTimeFactor(const float fTimeFactor) { game->SetGameTimeFactor(fTimeFactor); }
void CLevel::SetGameTimeFactor(ALife::_TIME_ID GameTime, const float fTimeFactor) {
    game->SetGameTimeFactor(GameTime, fTimeFactor);
}

void CLevel::SetEnvironmentGameTimeFactor(u64 const& GameTime, float const& fTimeFactor) 
{
    if (game) game->SetEnvironmentGameTimeFactor(GameTime, fTimeFactor);
}

bool CLevel::IsServer() const
{
    if (!Server || IsDemoPlayStarted()) return false;
    return true;
}

bool CLevel::IsClient() const
{
    if (IsDemoPlayStarted()) return true;
    if (Server) return false;
    return true;
}

void CLevel::OnAlifeSimulatorUnLoaded() 
{
    MapManager().ResetStorage();
    GameTaskManager().ResetStorage();
}

void CLevel::OnAlifeSimulatorLoaded() 
{
    MapManager().ResetStorage();
    GameTaskManager().ResetStorage();
}

void CLevel::OnSessionTerminate(LPCSTR reason) { MainMenu()->OnSessionTerminate(reason); }

u32 GameID() { return Game().Type(); }

CZoneList* CLevel::create_hud_zones_list() 
{
    hud_zones_list = xr_new<CZoneList>();
    hud_zones_list->clear();
    return hud_zones_list;
}

//-------------------------------------------------------------------------------------------------

BOOL CZoneList::feel_touch_contact(CObject* O) 
{
    bool res = m_TypesMap.find(O->cNameSect()) != m_TypesMap.end();
    if (CCustomZone* pZone = smart_cast<CCustomZone*>(O); pZone && !pZone->IsEnabled()) {
        res = false;
    }
    return res;
}

CZoneList::CZoneList() {}

CZoneList::~CZoneList() 
{
    clear();
    destroy();
}
