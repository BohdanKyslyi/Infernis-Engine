#include "pch_script.h"
#include "xrServer_Objects_ALife_All.h"
#include "level.h"
#include "game_cl_base.h"
#include "net_queue.h"
#include "ai_space.h"
#include "game_level_cross_table.h"
#include "level_graph.h"
#include "client_spawn_manager.h"
#include "../xrEngine/xr_object.h"
#include "../xrEngine/IGame_Persistent.h"
// Written by Ivan Danko, 2026-12-09: ruler N-0 - the frame parts ( spawn_ruler_scope below )
// Створено (Ivan Danko, 2026-12-09): замір N-0 - частини кадру ( spawn_ruler_scope нижче )
#include "../xrEngine/frame_parts.h"

void CLevel::cl_Process_Spawn(NET_Packet& P) {
    // Begin analysis
    shared_str s_name;
    P.r_stringZ(s_name);

    // Create DC (xrSE)
    CSE_Abstract* E = F_entity_Create(*s_name);
    R_ASSERT2(E, *s_name);

    E->Spawn_Read(P);
    if (E->s_flags.is(M_SPAWN_UPDATE))
        E->UPDATE_Read(P);

    if (!E->match_configuration()) {
        F_entity_Destroy(E);
        return;
    }
    //-------------------------------------------------
    //.	Msg ("M_SPAWN - %s[%d][%x] - %d %d", *s_name,  E->ID, E,E->ID_Parent, Device.dwFrame);
    //-------------------------------------------------
    // force object to be local for server client
    if (OnServer()) {
        E->s_flags.set(M_SPAWN_OBJECT_LOCAL, TRUE);
    };

    /*
    game_spawn_queue.push_back(E);
    if (g_bDebugEvents)		ProcessGameSpawns();
    /*/
    g_sv_Spawn(E);

    F_entity_Destroy(E);
    //*/
};

void CLevel::g_cl_Spawn(LPCSTR name, u8 rp, u16 flags, Fvector pos) {
    // Create
    CSE_Abstract* E = F_entity_Create(name);
    VERIFY(E);

    // Fill
    E->s_name = name;
    E->set_name_replace("");
    //.	E->s_gameid			=	u8(GameID());
    E->s_RP = rp;
    E->ID = 0xffff;
    E->ID_Parent = 0xffff;
    E->ID_Phantom = 0xffff;
    E->s_flags.assign(flags);
    E->RespawnTime = 0;
    E->o_Position = pos;

    // Send
    NET_Packet P;
    E->Spawn_Write(P, TRUE);
    Send(P, net_flags(TRUE));

    // Destroy
    F_entity_Destroy(E);
}

#ifdef DEBUG
extern Flags32 psAI_Flags;
extern float debug_on_frame_gather_stats_frequency;
#include "ai_debug.h"
#endif // DEBUG

// Written by Ivan Danko, 2026-12-09: ruler N-0 "the spawn split" ( plan "3+": the FPS drop when NPCs and monsters appear ). While
// "cpu_frame_stats 1" each spawn ( g_sv_Spawn ) is measured with its parts: the object made ( Objects.Create: its class
// and its Load ), its visual ( GameObject.cpp ), its script binder's net_spawn ( script_binder.cpp ), and the loads it
// caused - models, textures, shaders ( the DX11 render ), sounds ( xrSound ) - read from the frame parts before and after
// it ( xrEngine\frame_parts.h ). Once a frame ( CLevel::OnFrame, after the events ) a frame whose spawns took 5 ms or
// more gets its lines: "~ Spawns this frame" ( the sum by part ) and "~   slowest spawn N" ( the three slowest, each
// with its parts ). Only measured: the same game.
// Створено (Ivan Danko, 2026-12-09): замір N-0 "розклад появи" ( план "3+": просідання FPS, коли з'являються NPC і монстри ). Поки
// "cpu_frame_stats 1", кожна поява ( g_sv_Spawn ) вимірюється з її частинами: створення об'єкта ( Objects.Create: його
// клас і його Load ), його візуал ( GameObject.cpp ), net_spawn його скриптового біндера ( script_binder.cpp ), і
// завантаження, які вона спричинила, - моделі, текстури, шейдери ( рендер DX11 ), звуки ( xrSound ) - прочитані з
// частин кадру до і після неї ( xrEngine\frame_parts.h ). Раз на кадр ( CLevel::OnFrame, після подій ) кадр, у якому
// поява забрала 5 мс або більше, дає свої рядки: "~ Spawns this frame" ( сума за частинами ) і "~   slowest spawn N"
// ( три найповільніші, кожна з її частинами ). Лише замір: та сама гра.
namespace {
const u32 sr_parts[] = {FP_SPAWN_CREATE, FP_SPAWN_VISUAL, FP_SPAWN_SCRIPT, FP_LOAD_MODEL,
                        FP_LOAD_TEXTURE, FP_LOAD_SHADER,  FP_SOUND_CREATE, FP_SOUND_LOAD};
enum : u32 { SR_CREATE, SR_VISUAL, SR_SCRIPT, SR_MODEL, SR_TEXTURE, SR_SHADER, SR_SOUND, SR_SOUND_NEW, SR_COUNT };
static_assert(sizeof(sr_parts) / sizeof(sr_parts[0]) == SR_COUNT, "ruler N-0: one index a part");

struct spawn_ruler_rec {
    string256 name;
    u64 total;
    u64 ticks[SR_COUNT];
    u32 calls[SR_COUNT];
};

struct spawn_ruler_frame {
    u32 spawns;
    spawn_ruler_rec sum;
    spawn_ruler_rec top[3]; // the slowest first / найповільніша перша
    u32 top_count;
};

spawn_ruler_frame sr_frame = {};
u32 sr_depth = 0; // a spawn inside a spawn is a part of the outer one / поява всередині появи - частина зовнішньої

// one spawn: the parts before it, and at its end its record into this frame's
// одна поява: частини до неї, а в її кінці її запис до записів цього кадру
struct spawn_ruler_scope {
    CSE_Abstract* E;
    u64 start;
    u64 ticks[SR_COUNT];
    u32 calls[SR_COUNT];
    explicit spawn_ruler_scope(CSE_Abstract* e) : E(e), start(frame_part_begin()) {
        ++sr_depth;
        if (start)
            for (u32 i = 0; i < SR_COUNT; ++i)
                frame_part_read(sr_parts[i], ticks[i], calls[i]);
    }
    ~spawn_ruler_scope() {
        --sr_depth;
        if (!start)
            return;
        // Written by Ivan Danko, 2026-12-09: ruler N-0 - only the outer spawn adds its time ( an inner one is a part of it ); a spawn
        // may come without its names ( s_name_replace = 0, xrServer_Object_Base.cpp:84 )
        // Створено (Ivan Danko, 2026-12-09): замір N-0 - лише зовнішня поява додає свій час ( внутрішня - його частина ); поява
        // може прийти без своїх імен ( s_name_replace = 0, xrServer_Object_Base.cpp:84 )
        if (sr_depth)
            return;
        const u64 now = frame_part_now();
        frame_part_add(FP_SPAWN, now - start);
        spawn_ruler_rec r;
        const char* section = *E->s_name;
        const char* replace = E->name_replace();
        xr_sprintf(r.name, "%.100s%s%.100s", section ? section : "?", replace && replace[0] ? " " : "",
                   replace ? replace : "");
        r.total = now - start;
        for (u32 i = 0; i < SR_COUNT; ++i) {
            u64 tk = 0;
            u32 cl = 0;
            frame_part_read(sr_parts[i], tk, cl);
            r.ticks[i] = tk >= ticks[i] ? tk - ticks[i] : 0;
            r.calls[i] = cl >= calls[i] ? cl - calls[i] : 0;
        }
        spawn_ruler_frame& f = sr_frame;
        f.spawns++;
        f.sum.total += r.total;
        for (u32 i = 0; i < SR_COUNT; ++i) {
            f.sum.ticks[i] += r.ticks[i];
            f.sum.calls[i] += r.calls[i];
        }
        u32 at = f.top_count;
        while (at && f.top[at - 1].total < r.total)
            --at;
        if (at >= 3)
            return;
        for (u32 i = (f.top_count < 3 ? f.top_count : 2); i > at; --i)
            f.top[i] = f.top[i - 1];
        f.top[at] = r;
        if (f.top_count < 3)
            f.top_count++;
    }
    spawn_ruler_scope(const spawn_ruler_scope&) = delete;
    spawn_ruler_scope& operator=(const spawn_ruler_scope&) = delete;
};

double sr_ms(u64 ticks) { return CPU::qpc_freq ? double(ticks) * 1000.0 / double(CPU::qpc_freq) : 0.0; }

// a record: the time, the parts made / visual / script and the rest, the loads ( count, ms )
// запис: час, частини створення / візуал / скрипт і решта, завантаження ( кількість, мс )
void sr_print(LPCSTR head, const spawn_ruler_rec& r) {
    const u64 known = r.ticks[SR_CREATE] + r.ticks[SR_VISUAL] + r.ticks[SR_SCRIPT];
    Msg("%s %.1f ms: create %.1f | visual %.1f | script %.1f | rest %.1f || loads: models %u, %.1f ms | textures %u, "
        "%.1f ms | shaders %u, %.1f ms | sounds %u, %.1f ms, new %u, %.1f ms",
        head, sr_ms(r.total), sr_ms(r.ticks[SR_CREATE]), sr_ms(r.ticks[SR_VISUAL]), sr_ms(r.ticks[SR_SCRIPT]),
        sr_ms(r.total > known ? r.total - known : 0), r.calls[SR_MODEL], sr_ms(r.ticks[SR_MODEL]),
        r.calls[SR_TEXTURE], sr_ms(r.ticks[SR_TEXTURE]), r.calls[SR_SHADER], sr_ms(r.ticks[SR_SHADER]),
        r.calls[SR_SOUND], sr_ms(r.ticks[SR_SOUND]), r.calls[SR_SOUND_NEW], sr_ms(r.ticks[SR_SOUND_NEW]));
}
} // namespace

// Level.cpp, once a frame after the events: the lines of a frame whose spawns took 5 ms or more, then from zero
// Level.cpp, раз на кадр після подій: рядки кадру, у якому поява забрала 5 мс або більше, потім з нуля
void spawn_ruler_print() {
    spawn_ruler_frame& f = sr_frame;
    if (f.spawns && sr_ms(f.sum.total) >= 5.0) {
        string512 head;
        xr_sprintf(head, "~ Spawns this frame: %u objects,", f.spawns);
        sr_print(head, f.sum);
        for (u32 i = 0; i < f.top_count; ++i) {
            xr_sprintf(head, "~   slowest spawn %u: %s,", i + 1, f.top[i].name);
            sr_print(head, f.top[i]);
        }
    }
    f = spawn_ruler_frame();
}

void CLevel::g_sv_Spawn(CSE_Abstract* E) {
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - this spawn measured ( spawn_ruler_scope above; "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - ця поява вимірюється ( spawn_ruler_scope вище; лише "cpu_frame_stats 1" )
    const spawn_ruler_scope spawn_ruler(E);
       //-----------------------------------------------------------------
//	CTimer		T(false);

#ifdef DEBUG
//	Msg					("* CLIENT: Spawn: %s, ID=%d", *E->s_name, E->ID);
#endif

    // Optimization for single-player only	- minimize traffic between client and server
    if (GameID() == eGameIDSingle)
        psNET_Flags.set(NETFLAG_MINIMIZEUPDATES, TRUE);
    else
        psNET_Flags.set(NETFLAG_MINIMIZEUPDATES, FALSE);

    // Client spawn
    //	T.Start		();
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - the object made: its class and its Load ( FP_SPAWN_CREATE )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - створення об'єкта: його клас і його Load ( FP_SPAWN_CREATE )
    const u64 fp_create = frame_part_begin();
    CObject* O = Objects.Create(*E->s_name);
    frame_part_end(FP_SPAWN_CREATE, fp_create);
// Msg				("--spawn--CREATE: %f ms",1000.f*T.GetAsync());

//	T.Start		();
    if (0 == O || (!O->net_Spawn(E))) {
        O->net_Destroy();
        client_spawn_manager().clear(O->ID());
        Objects.Destroy(O);
        Msg("! Failed to spawn entity '%s'", *E->s_name);
    } else {
        client_spawn_manager().callback(O);
        // Msg			("--spawn--SPAWN: %f ms",1000.f*T.GetAsync());

        if ((E->s_flags.is(M_SPAWN_OBJECT_LOCAL)) && (E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER))) {
            if (IsDemoPlayStarted()) {
                if (E->s_flags.is(M_SPAWN_OBJECT_PHANTOM)) {
                    SetControlEntity(O);
                    SetEntity(O); // do not switch !!!
                    SetDemoSpectator(O);
                }
            } else {
                if (CurrentEntity() != NULL) {
                    CGameObject* pGO = smart_cast<CGameObject*>(CurrentEntity());
                    if (pGO)
                        pGO->On_B_NotCurrentEntity();
                }
                SetControlEntity(O);
                SetEntity(O); // do not switch !!!
            }
        }

        if (0xffff != E->ID_Parent) {
            /*
            // Generate ownership-event
            NET_Packet			GEN;
            GEN.w_begin			(M_EVENT);
            GEN.w_u32			(E->m_dwSpawnTime);//-NET_Latency);
            GEN.w_u16			(GE_OWNERSHIP_TAKE);
            GEN.w_u16			(E->ID_Parent);
            GEN.w_u16			(u16(O->ID()));
            game_events->insert	(GEN);
            /*/
            NET_Packet GEN;
            GEN.write_start();
            GEN.read_start();
            GEN.w_u16(u16(O->ID()));
            cl_Process_Event(E->ID_Parent, GE_OWNERSHIP_TAKE, GEN);
            //*/
        }
    }

    /*if (E->s_flags.is(M_SPAWN_UPDATE)) {
		NET_Packet				temp;
		temp.B.count			= 0;
		E->UPDATE_Write			(temp);
		if (temp.B.count > 0)
		{
			temp.r_seek				(0);
			O->net_Import			(temp);
		}
		}*/ //:(

    //---------------------------------------------------------
    Game().OnSpawn(O);
//---------------------------------------------------------
}

CSE_Abstract* CLevel::spawn_item(LPCSTR section, const Fvector& position, u32 level_vertex_id,
                                 u16 parent_id, bool return_item) {
    CSE_Abstract* abstract = F_entity_Create(section);
    R_ASSERT3(abstract, "Cannot find item with section", section);
    CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(abstract);
    if (dynamic_object && ai().get_level_graph()) {
        dynamic_object->m_tNodeID = level_vertex_id;
        if (ai().level_graph().valid_vertex_id(level_vertex_id) && ai().get_game_graph() &&
            ai().get_cross_table())
            dynamic_object->m_tGraphID =
                ai().cross_table().vertex(level_vertex_id).game_vertex_id();
    }

    //оружие спавним с полным магазинои
    CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(abstract);
    if (weapon)
        weapon->a_elapsed = weapon->get_ammo_magsize();

    // Fill
    abstract->s_name = section;
    abstract->set_name_replace(section);
    //.	abstract->s_gameid		= u8(GameID());
    abstract->o_Position = position;
    abstract->s_RP = 0xff;
    abstract->ID = 0xffff;
    abstract->ID_Parent = parent_id;
    abstract->ID_Phantom = 0xffff;
    abstract->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
    abstract->RespawnTime = 0;

    if (!return_item) {
        NET_Packet P;
        abstract->Spawn_Write(P, TRUE);
        Send(P, net_flags(TRUE));
        F_entity_Destroy(abstract);
        return (0);
    } else
        return (abstract);
}

void CLevel::ProcessGameSpawns() {
    while (!game_spawn_queue.empty()) {
        CSE_Abstract* E = game_spawn_queue.front();

        g_sv_Spawn(E);

        F_entity_Destroy(E);

        game_spawn_queue.pop_front();
    }
}
