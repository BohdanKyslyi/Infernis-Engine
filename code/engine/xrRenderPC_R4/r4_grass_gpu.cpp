// Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" ( console r__grass_gpu 0/1 and
// r__grass_gpu_hiz 0/1, both 1 by default; the members: xrRenderCommon\DetailManager.h; the shaders:
// gamedata\shaders\r3\grass_gpu*.cs, grass_gpu_common.h, grass_gpu.h, deffer_*_gpu.vs ).
// Before: MT_CALC worked out on the CPU, a slot every 15 .. 30 frames, which blades of the grass cache the main view
// takes ( DetailManager.cpp::UpdateVisibleM: the view, the old occluder test, the size by the distance, the far
// thinning ), and every pass of the frame ( the 3D scope lens, the main view, the sun cascades, the lamps ) copied
// every taken blade into the constant buffer, 61 blades a draw ( dx10DetailManager_VS.cpp::hw_Render_dump ).
// Now: the blades of the cache live in GPU memory, uploaded once when a slot is unpacked ( upload ). Each pass runs
// three compute passes over all of them ( compute ): the slots this pass draws ( its own view, the main view, the
// grass radius, in the main view the depth of this very frame as a Hi-Z pyramid ), the blades with the old code's
// formulas ( the same size, cut, thinning, variant, opacity and shadow shrink ), and the draw arguments; then one
// indirect draw a grass type and variant ( gpu_Dump ). The same blades with the same values. DirectX 11 ( feature
// level 11_0 ) only. The old way, unchanged: "r__grass_gpu 0" at the level load, no DirectX 11, a missing shader
// file, a failed check of the shader twins, or more video memory than the limit ( 1/8 of the video card's memory ).
// Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" ( консоль r__grass_gpu 0/1 і
// r__grass_gpu_hiz 0/1, обидві 1 за замовчуванням; члени: xrRenderCommon\DetailManager.h; шейдери:
// gamedata\shaders\r3\grass_gpu*.cs, grass_gpu_common.h, grass_gpu.h, deffer_*_gpu.vs ).
// Раніше: MT_CALC на CPU рахував, комірку раз на 15 .. 30 кадрів, які травинки кешу трави бере основний вид
// ( DetailManager.cpp::UpdateVisibleM: вид, стара перевірка затулянь, розмір за відстанню, проріджування далекої
// трави ), а кожен прохід кадру ( лінза 3D-прицілу, основний вид, каскади сонця, лампи ) копіював кожну взяту травинку
// в буфер констант, по 61 травинці на виклик ( dx10DetailManager_VS.cpp::hw_Render_dump ).
// Тепер: травинки кешу живуть у пам'яті GPU, завантажуються один раз, коли комірку розпаковано ( upload ). Кожен
// прохід запускає три обчислювальні проходи по всіх них ( compute ): комірки, які малює цей прохід ( його власний вид,
// основний вид, радіус трави, в основному виді - глибина саме цього кадру як піраміда Hi-Z ), травинки за формулами
// старого коду ( той самий розмір, відкидання, проріджування, варіант, непрозорість і зменшення в тіні ) та аргументи
// малювання; далі один непрямий виклик на тип трави й варіант ( gpu_Dump ). Ті самі травинки з тими самими значеннями.
// Лише DirectX 11 ( рівень можливостей 11_0 ). Старий шлях без змін: "r__grass_gpu 0" під час завантаження рівня, немає
// DirectX 11, бракує файлу шейдера, не пройшла перевірка двійників шейдерів або потрібно більше відеопам'яті, ніж
// межа ( 1/8 пам'яті відеокарти ).
#include "stdafx.h"
#include "xrRenderCommon/DetailManager.h"
#include "xrRenderCommon/dxRenderDeviceRender.h"
#include "xrEngine/igame_persistent.h"
#include "xrEngine/ssfx_console_vars.h"
#include "xrEngine/frame_parts.h"
#include "r4_grass_gpu.h"
// Written by Ivan Danko, 2026-12-08: r4_gpu_sub_mark - the GPU sub-parts of the grass ( gpu_Cull, gpu_Dump )
// Створено (Ivan Danko, 2026-12-08): r4_gpu_sub_mark - підчастини трави на GPU ( gpu_Cull, gpu_Dump )
#include "r4_frame_parts.h"
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( r4_occ_ruler.h )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( r4_occ_ruler.h )
#include "r4_occ_ruler.h"
#include "xrRenderCommon/FBasicVisual.h"
#include <algorithm>

extern ECORE_API float r_ssaDISCARD;
extern ECORE_API float ps_r__Detail_radius;
extern ECORE_API float ps_r__detail_far_start;
extern ECORE_API float ps_r__detail_far_density;
extern ECORE_API float ps_r__detail_far_comp;
extern ECORE_API int ps_r__grass_gpu;     // xrRender_console.cpp
extern ECORE_API int ps_r__grass_gpu_hiz; // xrRender_console.cpp
// Written by Ivan Danko, 2026-12-08: the measurement switch of the main view's draws ( gpu_Dump )
// Створено (Ivan Danko, 2026-12-08): перемикач заміру малювання основного виду ( gpu_Dump )
extern ECORE_API int ps_r__grass_gpu_probe; // xrRender_console.cpp

namespace {
constexpr u32 kSlots = dm_cache_size;   // the slots of the grass cache / комірки кешу трави
constexpr u32 kObjects = dm_max_objects; // the grass types / типи трави
constexpr u32 kLists = 3 * kObjects;     // variant * 64 + grass type / варіант * 64 + тип трави
constexpr u32 kUnit = 32;                // the blades of one place unit / травинки одиниці місця
constexpr u32 kClasses = 128;            // the free lists: blocks of 1 .. 128 units / вільні списки
constexpr u32 kMinUnits = 2048;          // the first blade buffer: 65536 blades / перший буфер травинок
constexpr u32 kChunk = 65536;            // the blades one upload of a full layout takes / травинки одного завантаження
// Written by Ivan Danko, 2026-12-10: over the video memory limit the GPU side tries again this often ( gpu_Mode )
// Написано (Ivan Danko, 2026-12-10): понад межу відеопам'яті частина на GPU пробує знову так часто ( gpu_Mode )
constexpr u32 kRetryMs = 5000;
// Edited by Ivan Danko, 2026-12-08: design G1 - 34 -> 67: gg[34] and the bender table gg[35 .. 66] ( gpu_Cull )
// Змінено (Ivan Danko, 2026-12-08): проєкт G1 - 34 -> 67: gg[34] і таблиця згиначів gg[35 .. 66] ( gpu_Cull )
constexpr u32 kCb = 67;                  // float4 constants ( grass_gpu_common.h ) / константи float4
constexpr u32 kHizMax = 12;              // the Hi-Z levels at most / рівні Hi-Z щонайбільше
constexpr u32 kRing = 3;                 // the read-back copies of the counts / копії лічильників для читання
constexpr u32 kNoId = 0xff;              // no grass type / немає типу трави
constexpr u32 kBlade = 64, kRecord = 64, kInst = 16, kState = 16, kObj = 32, kArgs = 20; // bytes / байти

// grass_gpu_common.h
constexpr u32 GGF_SSS = 1, GGF_NOSCALE = 2, GGF_FAR = 4, GGF_HIZ = 8, GGF_STATE = 16, GGF_NEED_MAIN = 32,
              GGF_MAIN = 64, GGF_LAMP = 128;
constexpr u32 GGO_WAVING = 1, GGO_E0 = 2, GGO_E1 = 4;

// gpu_Load makes the shader twins / gpu_Load робить двійників шейдерів
thread_local bool g_twin = false;
// Written by Ivan Danko, 2026-12-07: gpu_Load makes the shadow twins ( grass_gpu_twin_ps )
// Створено (Ivan Danko, 2026-12-07): gpu_Load робить тіньових двійників ( grass_gpu_twin_ps )
thread_local bool g_twin_shadow = false;

inline u32 f2u(float f) {
    u32 u;
    memcpy(&u, &f, 4);
    return u;
}
inline float u2f(u32 u) {
    float f;
    memcpy(&f, &u, 4);
    return f;
}

template <class T>
inline void rel(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

// a raw buffer ( ByteAddressBuffer in the shaders ) with its views
// сирий буфер ( ByteAddressBuffer у шейдерах ) з його видами
bool raw_buffer(u32 bytes, bool srv, bool uav, u32 misc, const void* init, ID3D11Buffer** b,
                ID3D11ShaderResourceView** s, ID3D11UnorderedAccessView** u) {
    D3D11_BUFFER_DESC d = {};
    d.ByteWidth = bytes;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = (srv ? D3D11_BIND_SHADER_RESOURCE : 0) | (uav ? D3D11_BIND_UNORDERED_ACCESS : 0);
    d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS | misc;
    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = init;
    if (FAILED(HW.pDevice->CreateBuffer(&d, init ? &data : nullptr, b)))
        return false;
    if (srv) {
        D3D11_SHADER_RESOURCE_VIEW_DESC v = {};
        v.Format = DXGI_FORMAT_R32_TYPELESS;
        v.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        v.BufferEx.FirstElement = 0;
        v.BufferEx.NumElements = bytes / 4;
        v.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        if (FAILED(HW.pDevice->CreateShaderResourceView(*b, &v, s)))
            return false;
    }
    if (uav) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC v = {};
        v.Format = DXGI_FORMAT_R32_TYPELESS;
        v.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        v.Buffer.FirstElement = 0;
        v.Buffer.NumElements = bytes / 4;
        v.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        if (FAILED(HW.pDevice->CreateUnorderedAccessView(*b, &v, u)))
            return false;
    }
    return true;
}

// the depth formats the Hi-Z copy takes: the copy's format ( the same family ) and the view's format
// формати глибини, які бере копія для Hi-Z: формат копії ( та сама родина ) і формат виду
bool depth_formats(DXGI_FORMAT f, DXGI_FORMAT& copy, DXGI_FORMAT& view) {
    switch (f) {
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        copy = DXGI_FORMAT_R24G8_TYPELESS;
        view = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        return true;
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_FLOAT:
        copy = DXGI_FORMAT_R32_TYPELESS;
        view = DXGI_FORMAT_R32_FLOAT;
        return true;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        copy = DXGI_FORMAT_R32G8X24_TYPELESS;
        view = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        return true;
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_UNORM:
        copy = DXGI_FORMAT_R16_TYPELESS;
        view = DXGI_FORMAT_R16_UNORM;
        return true;
    default:
        return false;
    }
}

bool same_desc(const D3D11_TEXTURE2D_DESC& a, const D3D11_TEXTURE2D_DESC& b) {
    return a.Width == b.Width && a.Height == b.Height && a.Format == b.Format && a.MipLevels == b.MipLevels &&
           a.ArraySize == b.ArraySize && a.SampleDesc.Count == b.SampleDesc.Count;
}

// The part of the compute stage the grass passes change ( the shader, t0 .. t7, u0 .. u7, b0 ): saved before them and
// set back after them, as r4_fsr3.cpp::SavedState does, so the engine's state cache ( CBackend ) stays true.
// Частина обчислювального етапу, яку змінюють проходи трави ( шейдер, t0 .. t7, u0 .. u7, b0 ): зберігається перед
// ними й повертається після них, як це робить r4_fsr3.cpp::SavedState, тож кеш стану рушія ( CBackend ) лишається вірним.
class cs_state {
public:
    cs_state() {
        ID3D11DeviceContext* c = HW.pContext;
        c->CSGetShader(&cs, nullptr, nullptr);
        c->CSGetShaderResources(0, kSrv, srv);
        c->CSGetUnorderedAccessViews(0, kUav, uav);
        c->CSGetConstantBuffers(0, 1, &cb);
    }
    ~cs_state() {
        ID3D11DeviceContext* c = HW.pContext;
        UINT keep[kUav];
        for (u32 i = 0; i < kUav; ++i)
            keep[i] = 0xFFFFFFFFu; // -1 = keep the hidden counters / -1 = лишити приховані лічильники
        c->CSSetUnorderedAccessViews(0, kUav, uav, keep);
        c->CSSetShaderResources(0, kSrv, srv);
        c->CSSetConstantBuffers(0, 1, &cb);
        c->CSSetShader(cs, nullptr, 0);
        rel(cs);
        rel(cb);
        for (u32 i = 0; i < kSrv; ++i)
            rel(srv[i]);
        for (u32 i = 0; i < kUav; ++i)
            rel(uav[i]);
    }
    cs_state(const cs_state&) = delete;
    cs_state& operator=(const cs_state&) = delete;

private:
    static constexpr u32 kSrv = 8;
    static constexpr u32 kUav = 8;
    ID3D11ComputeShader* cs = nullptr;
    ID3D11ShaderResourceView* srv[kSrv] = {};
    ID3D11UnorderedAccessView* uav[kUav] = {};
    ID3D11Buffer* cb = nullptr;
};
} // namespace

// the name of the GPU copy of a grass vertex shader ( r4_grass_gpu.h )
// ім'я GPU-копії вершинного шейдера трави ( r4_grass_gpu.h )
LPCSTR grass_gpu_twin_vs(LPCSTR vs) {
    // Edited by Ivan Danko, 2026-12-07: the shadow twins take the GPU copies too ( g_twin_shadow )
    // Змінено (Ivan Danko, 2026-12-07): тіньові двійники теж беруть GPU-копії ( g_twin_shadow )
    if (!(g_twin || g_twin_shadow) || !vs)
        return vs;
    static const char* const names[] = {"deffer_grass", "deffer_detail_w_flat", "deffer_detail_s_flat"};
    const size_t base = strcspn(vs, "(");
    for (const char* name : names) {
        if (base == strlen(name) && !_strnicmp(vs, name, base)) {
            thread_local string_path out;
            xr_sprintf(out, "%.*s_gpu%s", int(base), vs, vs + base);
            return out;
        }
    }
    return vs;
}

// Written by Ivan Danko, 2026-12-07: the kind of a grass pass while the shadow twins are made ( r4_grass_gpu.h ): 0 =
// the Screen Space Shaders grass ( deffer_grass + deffer_grass ), 1 = the game's own grass ( deffer_detail_w_flat or
// deffer_detail_s_flat + deffer_base_aref_flat ); -1 = any other pass, or no shadow twin is being made. Only these exact
// pairs: grass_gpu_shadow.ps / grass_gpu_shadow_flat.ps cut a blade as these pixel shaders cut it.
// Створено (Ivan Danko, 2026-12-07): вид проходу трави, поки робляться тіньові двійники ( r4_grass_gpu.h ): 0 = трава
// Screen Space Shaders ( deffer_grass + deffer_grass ), 1 = власна трава гри ( deffer_detail_w_flat або
// deffer_detail_s_flat + deffer_base_aref_flat ); -1 = будь-який інший прохід або тіньовий двійник зараз не робиться.
// Лише ці точні пари: grass_gpu_shadow.ps / grass_gpu_shadow_flat.ps вирізають травинку так, як її вирізають ці
// піксельні шейдери.
static int grass_gpu_shadow_kind(LPCSTR vs, LPCSTR ps) {
    if (!g_twin_shadow || !vs || !ps)
        return -1;
    if (!_stricmp(vs, "deffer_grass") && !_stricmp(ps, "deffer_grass"))
        return 0;
    if ((!_stricmp(vs, "deffer_detail_w_flat") || !_stricmp(vs, "deffer_detail_s_flat")) &&
        !_stricmp(ps, "deffer_base_aref_flat"))
        return 1;
    return -1;
}

// the shadow pixel shader of a grass pass ( r4_grass_gpu.h )
// тіньовий піксельний шейдер проходу трави ( r4_grass_gpu.h )
LPCSTR grass_gpu_twin_ps(LPCSTR ps, LPCSTR vs) {
    // Written by Ivan Danko, 2026-12-08: design G2 - the twin of the Screen Space Shaders grass ( deffer_grass +
    // deffer_grass ) takes deffer_grass_gpu.ps: deffer_grass_gpu.vs hands its values packed ( grass_gpu_io.h ), and
    // deffer_grass_gpu.ps puts them back and runs deffer_grass.ps as it is. The shadow twins keep their own shaders.
    // Створено (Ivan Danko, 2026-12-08): проєкт G2 - двійник трави Screen Space Shaders ( deffer_grass +
    // deffer_grass ) бере deffer_grass_gpu.ps: deffer_grass_gpu.vs передає свої значення упакованими
    // ( grass_gpu_io.h ), а deffer_grass_gpu.ps повертає їх і виконує deffer_grass.ps як є. Тіньові двійники лишають
    // свої шейдери.
    if (g_twin && vs && ps && !_stricmp(vs, "deffer_grass") && !_stricmp(ps, "deffer_grass"))
        return "deffer_grass_gpu";
    const int kind = grass_gpu_shadow_kind(vs, ps);
    if (kind < 0)
        return ps;
    return kind == 0 ? "grass_gpu_shadow" : "grass_gpu_shadow_flat";
}

// a pass that writes no colour ( r4_grass_gpu.h ) / прохід, що не пише колір ( r4_grass_gpu.h )
bool grass_gpu_twin_shadow(LPCSTR vs, LPCSTR ps) { return grass_gpu_shadow_kind(vs, ps) >= 0; }

// The GPU side of the grass ( CDetailManager::m_gpu ). Slot = a cache slot ( cache_pool, its index is its place in
// every per-slot buffer ). A slot's blades lie side by side in the blade buffer, in units of 32; a slot that changes
// gets a new block ( exact-size free lists, else the top of the buffer; the buffer doubles when full ), and a full
// layout ( relayout ) puts every slot again from its start.
// Частина трави на GPU ( CDetailManager::m_gpu ). Комірка = комірка кешу ( cache_pool, її номер - її місце в кожному
// буфері комірок ). Травинки комірки лежать поруч у буфері травинок, одиницями по 32; комірка, що змінилася, отримує
// новий блок ( вільні списки точного розміру, інакше верх буфера; повний буфер подвоюється ), а повне розкладання
// ( relayout ) кладе всі комірки заново від його початку.
// Edited by Ivan Danko, 2026-12-10: the video memory of the grass ( his session 2026-12-10: 1231 MB held for 0.96 M
// blades after 9.74 M ). A full buffer grows to the need + 25 % ( was: doubles, grow ); a full layout makes the blade
// buffer again at the need + 25 % when the need is under half of it ( relayout ), flush_bases the instance buffer the
// same way; over the limit the buffers are freed and gpu_Mode tries again every 5 s ( drop, fits; was: the old way
// until the next level load ); the GPU way comes back only when the grass fits with 25 % of room for growth ( fits ),
// else at the edge of the limit it would lay every slot out and fail again every 5 s. The limit stays 1/8 of each
// video card's own memory ( init ).
// Змінено (Ivan Danko, 2026-12-10): відеопам'ять трави ( його сесія 2026-12-10: 1231 МБ на 0,96 млн травинок після
// 9,74 млн ). Повний буфер росте до потреби + 25 % ( було: подвоюється, grow ); повне розкладання робить буфер
// травинок заново на потребу + 25 %, коли потреба менша за його половину ( relayout ), flush_bases - буфер
// екземплярів так само; понад межу буфери звільняються, і gpu_Mode пробує знову кожні 5 с ( drop, fits; було:
// старий шлях до наступного завантаження рівня ); шлях GPU повертається лише тоді, коли трава вміщується із
// запасом 25 % на ріст ( fits ), інакше на краю межі вона розкладала б кожну комірку й падала знову кожні 5 с.
// Межа лишається 1/8 власної пам'яті кожної відеокарти ( init ).
struct CDetailManager::grass_gpu {
    // a slot as the GPU has it / комірка, якою її має GPU
    struct slot_m {
        u32 first = 0;                                       // its first unit / її перша одиниця
        u32 units = 0;                                       // its units / її одиниці
        u32 ids[dm_obj_in_slot] = {kNoId, kNoId, kNoId, kNoId}; // the grass type of each part / тип трави частини
        u32 n[dm_obj_in_slot] = {};                          // the blades of each part / травинки частини
        u32 v1[dm_obj_in_slot] = {};                         // of them wave variant 1 / з них варіант хвилі 1
        u32 v2[dm_obj_in_slot] = {};                         // of them wave variant 2 / з них варіант хвилі 2
    };

    bool ok = false;        // ready; false = the old way / готова; false = старий шлях
    bool all_dirty = true;  // the next upload lays every slot out again / наступне завантаження - повне розкладання
    u32 upload_frame = 0;   // the frame of the last upload / кадр останнього завантаження
    u64 vram_cap = 0;       // the video memory limit / межа відеопам'яті
    // Written by Ivan Danko, 2026-12-10: over = the grass was over the limit: its buffers are freed, the old way draws
    // it, and gpu_Mode measures it again at retry_at ( Device.dwTimeContinual ); resized = a buffer was made again
    // since the last video memory line of upload
    // Написано (Ivan Danko, 2026-12-10): over = трава була понад межу: її буфери звільнено, її малює старий шлях, і
    // gpu_Mode міряє її знову в retry_at ( Device.dwTimeContinual ); resized = буфер зроблено заново після
    // останнього рядка відеопам'яті в upload
    bool over = false;
    u32 retry_at = 0;
    bool resized = false;
    float blade_reach = 0;  // the largest blade: its radius times its largest scale / найбільша травинка
    // Written by Ivan Danko, 2026-12-08: design G1 - the farthest vertex of a grass type from its blade's origin times
    // its largest scale, the largest of all the types ( gpu_Cull: how far a vertex can be from its blade )
    // Створено (Ivan Danko, 2026-12-08): проєкт G1 - найдальша вершина типу трави від початку травинки, помножена на
    // його найбільший масштаб, найбільша з усіх типів ( gpu_Cull: як далеко вершина може бути від своєї травинки )
    float vertex_reach = 0;
    u32 obj_count = 0;
    u32 obj_flags[kObjects] = {}; // GGO_*

    // the buffers ( grass_gpu_common.h, grass_gpu.h ) / буфери
    ID3D11Buffer* b_records = nullptr;
    ID3D11ShaderResourceView* s_records = nullptr;
    ID3D11Buffer* b_blades = nullptr;
    ID3D11ShaderResourceView* s_blades = nullptr;
    ID3D11Buffer* b_alpha = nullptr;
    ID3D11ShaderResourceView* s_alpha = nullptr;
    ID3D11UnorderedAccessView* u_alpha = nullptr;
    ID3D11Buffer* b_inst = nullptr;
    ID3D11ShaderResourceView* s_inst = nullptr;
    ID3D11UnorderedAccessView* u_inst = nullptr;
    ID3D11Buffer* b_bases = nullptr;
    ID3D11ShaderResourceView* s_bases = nullptr;
    ID3D11Buffer* b_objs = nullptr;
    ID3D11ShaderResourceView* s_objs = nullptr;
    ID3D11Buffer* b_state = nullptr;
    ID3D11UnorderedAccessView* u_state = nullptr;
    ID3D11Buffer* b_vis = nullptr;
    ID3D11UnorderedAccessView* u_vis = nullptr;
    ID3D11Buffer* b_disp = nullptr;
    ID3D11UnorderedAccessView* u_disp = nullptr;
    ID3D11Buffer* b_cursors = nullptr;
    ID3D11UnorderedAccessView* u_cursors = nullptr;
    ID3D11Buffer* b_args = nullptr;
    ID3D11UnorderedAccessView* u_args = nullptr;
    ID3D11Buffer* b_stats = nullptr;
    ID3D11UnorderedAccessView* u_stats = nullptr;
    ID3D11Buffer* ring[kRing] = {};
    bool ring_full[kRing] = {};
    u32 ring_at = 0;
    ID3D11Buffer* b_cb = nullptr;

    // the Hi-Z pyramid of the main view / піраміда Hi-Z основного виду
    ID3D11Texture2D* t_depth = nullptr;
    ID3D11ShaderResourceView* s_depth = nullptr;
    D3D11_TEXTURE2D_DESC depth_desc = {};
    ID3D11Texture2D* t_hiz = nullptr;
    ID3D11ShaderResourceView* s_hiz = nullptr;
    ID3D11UnorderedAccessView* u_hiz = nullptr;
    u32 hiz_w = 0, hiz_h = 0, levels = 0;
    u32 rects[kHizMax][4] = {};
    bool bad = false;                 // this depth buffer cannot be copied / цей буфер глибини не копіюється
    D3D11_TEXTURE2D_DESC bad_desc = {};

    ref_cs cs_slots, cs_blades, cs_args, cs_hiz0, cs_hizn;
    xr_vector<ref_shader> twins; // the GPU twin of each grass type's shader / GPU-двійник шейдера типу трави
    // Written by Ivan Danko, 2026-12-07: the shadow twin of each grass type's shader ( grass_gpu_twin_ps ); empty = the
    // shadow passes draw with the twins
    // Створено (Ivan Danko, 2026-12-07): тіньовий двійник шейдера кожного типу трави ( grass_gpu_twin_ps ); порожньо =
    // проходи тіні малюють двійниками
    xr_vector<ref_shader> shadow_twins;

    // Written by Ivan Danko, 2026-12-08: the measurement of the grass on the GPU ( his «Пиши дальше код. По плану.»
    // 2026-12-08 ~05:56; the plan's rule of 2026-12-07 ~08:50: "GPU sync wait" > 0 -> the GPU work first, the biggest
    // part first = the main view's grass, 4.3-4.8 ms in his test 4 ). pass_kind = the pass gpu_Cull prepared last
    // ( 0 main view, 1 sun, 2 lamp, 3 lens ): it names the sub-part marks of gpu_Dump. q_pipe = the pipeline statistics
    // of the main view's draws while "cpu_frame_stats 1" is on ( gpu_Dump begins and ends one query, gpu_FrameEnd reads
    // them back without waiting and puts one line into the log every 5 s ): the vertex shader runs, the triangles before
    // and after clipping, the pixel shader runs = how many times a pixel of the depth buffer is shaded.
    // Створено (Ivan Danko, 2026-12-08): вимір трави на GPU ( його «Пиши дальше код. По плану.» 2026-12-08 ~05:56;
    // правило плану від 2026-12-07 ~08:50: "GPU sync wait" > 0 -> спершу робота GPU, найбільша частина першою = трава
    // основного виду, 4,3-4,8 мс у його тесті 4 ). pass_kind = прохід, який gpu_Cull підготував останнім ( 0 основний
    // вид, 1 сонце, 2 лампа, 3 лінза ): він дає назви міткам підчастин у gpu_Dump. q_pipe = статистика конвеєра для
    // малювання основного виду, поки увімкнено "cpu_frame_stats 1" ( gpu_Dump починає й закінчує один запит,
    // gpu_FrameEnd зчитує їх без очікування й кожні 5 с пише один рядок у журнал ): запуски вершинного шейдера,
    // трикутники до й після відсікання, запуски піксельного шейдера = скільки разів зафарбовано піксель буфера глибини.
    static constexpr u32 kPipeRing = 16;
    u32 pass_kind = 0;
    ID3D11Query* q_pipe[kPipeRing] = {};
    bool q_pipe_busy[kPipeRing] = {};
    u32 q_pipe_at = 0;
    // vertex shader runs, triangles, after clipping, pixel shader runs
    // запуски вершинного шейдера, трикутники, після відсікання, запуски піксельного шейдера
    double pipe_sum[4] = {};
    u32 pipe_frames = 0, pipe_last_frame = 0, pipe_missed = 0, pipe_start = 0;

    // gpu_Dump of the main view: a query begins; false = not measured ( "cpu_frame_stats 0", no query, or its result is
    // not read yet )
    // gpu_Dump основного виду: запит починається; false = без виміру ( "cpu_frame_stats 0", немає запиту або його
    // результат ще не прочитано )
    bool pipe_begin() {
        if (!ps_cpu_frame_stats)
            return false;
        const u32 i = q_pipe_at % kPipeRing;
        if (!q_pipe[i]) {
            D3D11_QUERY_DESC d = {D3D11_QUERY_PIPELINE_STATISTICS, 0};
            if (FAILED(HW.pDevice->CreateQuery(&d, &q_pipe[i]))) {
                q_pipe[i] = nullptr;
                return false;
            }
        }
        if (pipe_last_frame != Device.dwFrame) {
            pipe_last_frame = Device.dwFrame;
            ++pipe_frames;
        }
        if (q_pipe_busy[i]) {
            ++pipe_missed;
            return false;
        }
        HW.pContext->Begin(q_pipe[i]);
        return true;
    }

    // gpu_Dump: the query of pipe_begin ends / запит pipe_begin закінчується
    void pipe_end() {
        const u32 i = q_pipe_at % kPipeRing;
        HW.pContext->End(q_pipe[i]);
        q_pipe_busy[i] = true;
        ++q_pipe_at;
    }

    // gpu_FrameEnd: the results that are ready; every 5 s one line into the log, then a new window
    // gpu_FrameEnd: готові результати; кожні 5 с один рядок у журнал, потім нове вікно
    void pipe_frame_end() {
        if (!ps_cpu_frame_stats) {
            for (u32 i = 0; i < kPipeRing; ++i)
                q_pipe_busy[i] = false;
            pipe_sum[0] = pipe_sum[1] = pipe_sum[2] = pipe_sum[3] = 0;
            pipe_frames = pipe_missed = pipe_start = 0;
            return;
        }
        for (u32 i = 0; i < kPipeRing; ++i) {
            if (!q_pipe_busy[i])
                continue;
            D3D11_QUERY_DATA_PIPELINE_STATISTICS s;
            if (HW.pContext->GetData(q_pipe[i], &s, sizeof(s), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
                continue;
            q_pipe_busy[i] = false;
            pipe_sum[0] += double(s.VSInvocations);
            pipe_sum[1] += double(s.CInvocations);
            pipe_sum[2] += double(s.CPrimitives);
            pipe_sum[3] += double(s.PSInvocations);
        }
        if (!pipe_start) {
            pipe_start = Device.dwTimeContinual ? Device.dwTimeContinual : 1;
            return;
        }
        if (Device.dwTimeContinual - pipe_start < 5000)
            return;
        if (pipe_frames) {
            const double n = double(pipe_frames);
            const double px = double(depth_desc.Width) * double(depth_desc.Height);
            Msg("* Grass GPU, main view draws [a frame, %u frames]: vertex shader runs %.0f | triangles %.0f, after "
                "clipping %.0f | pixel shader runs %.0f = %.2f a pixel of the %ux%u depth buffer | draws not measured "
                "%u",
                pipe_frames, pipe_sum[0] / n, pipe_sum[1] / n, pipe_sum[2] / n, pipe_sum[3] / n,
                px > 0 ? pipe_sum[3] / n / px : 0.0, depth_desc.Width, depth_desc.Height, pipe_missed);
        }
        pipe_sum[0] = pipe_sum[1] = pipe_sum[2] = pipe_sum[3] = 0;
        pipe_frames = pipe_missed = 0;
        pipe_start = Device.dwTimeContinual ? Device.dwTimeContinual : 1;
    }

    slot_m slots[kSlots];
    u32 rec[kSlots * 16] = {};   // the records as uploaded / записи, як завантажено
    xr_vector<u32> dirty;        // the slots changed since the last upload / комірки, змінені після завантаження
    xr_vector<u8> marked;        // in "dirty" / у "dirty"
    xr_vector<u32> rec_dirty;    // the records to upload / записи для завантаження
    xr_vector<u32> free_units[kClasses + 1];
    u32 top = 0, cap = 0, live = 0; // in units / в одиницях
    u32 n_all[kObjects] = {}, n_v1[kObjects] = {}, n_v2[kObjects] = {};
    u32 bases[kLists + 1] = {};
    bool bases_dirty = true;
    u32 inst_cap = 0;
    u64 mask_all = 0;  // the grass types with blades / типи трави з травинками
    u64 pass_mask = 0; // the grass types of the pass being drawn / типи трави проходу, що малюється
    float cb[kCb][4] = {};
    xr_vector<float> stage_b, stage_a;
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( r4_occ_ruler.h ): its compute shader and buffers,
    // made at its first use ( state 0 = not made, 1 = made, 2 = failed )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( r4_occ_ruler.h ): його обчислювальний шейдер і буфери,
    // створені під час першого використання ( стан 0 = не створено, 1 = створено, 2 = не вдалося )
    static constexpr u32 kOccBytes = 8192 * 32; // 8192 visuals at most ( r4_occ_items ) / щонайбільше 8192 візуали
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the out buffer = the 24 counts ( 96 bytes ) + a
    // verdict a visual ( 4 bytes; occ_ruler.cs, r4_occ_verdicts )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: буфер виходу = 24 лічильники ( 96 байтів ) +
    // вердикт на візуал ( 4 байти; occ_ruler.cs, r4_occ_verdicts )
    static constexpr u32 kOccOut = 96 + 8192 * 4;
    ref_cs cs_occ;
    ID3D11Buffer* b_occ_items = nullptr;
    ID3D11ShaderResourceView* s_occ_items = nullptr;
    ID3D11Buffer* b_occ_out = nullptr;
    ID3D11UnorderedAccessView* u_occ_out = nullptr;
    ID3D11Buffer* b_occ_read[kRing] = {};
    bool occ_full[kRing] = {};
    u32 occ_at = 0;
    u32 occ_state = 0;

    ~grass_gpu() {
        rel(s_records);
        rel(b_records);
        rel(s_blades);
        rel(b_blades);
        rel(u_alpha);
        rel(s_alpha);
        rel(b_alpha);
        rel(u_inst);
        rel(s_inst);
        rel(b_inst);
        rel(s_bases);
        rel(b_bases);
        rel(s_objs);
        rel(b_objs);
        rel(u_state);
        rel(b_state);
        rel(u_vis);
        rel(b_vis);
        rel(u_disp);
        rel(b_disp);
        rel(u_cursors);
        rel(b_cursors);
        rel(u_args);
        rel(b_args);
        rel(u_stats);
        rel(b_stats);
        for (u32 r = 0; r < kRing; ++r)
            rel(ring[r]);
        rel(b_cb);
        rel(s_depth);
        rel(t_depth);
        rel(u_hiz);
        rel(s_hiz);
        rel(t_hiz);
        // Written by Ivan Danko, 2026-12-08: the pipeline statistics queries
        // Створено (Ivan Danko, 2026-12-08): запити статистики конвеєра
        for (u32 q = 0; q < kPipeRing; ++q)
            rel(q_pipe[q]);
        // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 - its buffers
        // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 - його буфери
        rel(s_occ_items);
        rel(b_occ_items);
        rel(u_occ_out);
        rel(b_occ_out);
        for (u32 r = 0; r < kRing; ++r)
            rel(b_occ_read[r]);
    }

    static bool fail(const char* why) {
        Msg("! [GRASS GPU] %s: the grass is drawn the old way", why);
        return false;
    }

    bool init(CDetailManager& dm) {
        // the compute shaders ( gpu_Load found their files ) / обчислювальні шейдери ( gpu_Load знайшов їхні файли )
        cs_slots = DEV->_CreateCS("grass_gpu_slots");
        cs_blades = DEV->_CreateCS("grass_gpu_blades");
        cs_args = DEV->_CreateCS("grass_gpu_args");
        cs_hiz0 = DEV->_CreateCS("grass_gpu_hiz0");
        cs_hizn = DEV->_CreateCS("grass_gpu_hizn");
        if (!cs_slots || !cs_blades || !cs_args || !cs_hiz0 || !cs_hizn || !cs_slots->sh || !cs_blades->sh ||
            !cs_args->sh || !cs_hiz0->sh || !cs_hizn->sh)
            return fail("a compute shader was not created");

        // The twins: each grass type's shader made again ( the names CDetail::Load read ) while g_twin is on, so
        // CBlender_Compile::r_Pass takes the GPU copies of the grass vertex shaders ( grass_gpu_twin_vs ); every
        // other part of the shader is the same.
        // Двійники: шейдер кожного типу трави створюється ще раз ( імена, які прочитав CDetail::Load ), поки g_twin
        // увімкнено, тож CBlender_Compile::r_Pass бере GPU-копії вершинних шейдерів трави ( grass_gpu_twin_vs );
        // кожна інша частина шейдера та сама.
        obj_count = u32(dm.objects.size());
        IReader* chunk = dm.dtFS->open_chunk(1);
        if (!chunk)
            return fail("level.details has no grass types");
        twins.resize(obj_count);
        // Written by Ivan Danko, 2026-12-07: the shadow twins ( grass_gpu_twin_ps ) are made only without MSAA ( with it
        // the grass pixel shaders cut a blade's edge another way, by alpha to coverage, and the shadow pixel shaders do
        // not repeat it ) and only with both shadow pixel shader files in place; else the shadow passes draw with the
        // twins, as before.
        // Створено (Ivan Danko, 2026-12-07): тіньові двійники ( grass_gpu_twin_ps ) робляться лише без MSAA ( з ним
        // піксельні шейдери трави вирізають край травинки інакше, через alpha to coverage, а тіньові піксельні шейдери
        // цього не повторюють ) і лише з обома файлами тіньових піксельних шейдерів на місці; інакше проходи тіні
        // малюють двійниками, як раніше.
        const char* shadow_off = nullptr;
        if (RImplementation.o.dx10_msaa)
            shadow_off = "MSAA is on";
        else {
            static const char* const shadow_files[] = {"grass_gpu_shadow.ps", "grass_gpu_shadow_flat.ps"};
            for (const char* f : shadow_files) {
                string_path p;
                strconcat(sizeof(p), p, ::Render->getShaderPath(), f);
                if (!FS.exist("$game_shaders$", p)) {
                    Msg("! [GRASS GPU] the shader file '%s' is missing", p);
                    shadow_off = "a shadow pixel shader file is missing";
                }
            }
        }
        if (!shadow_off)
            shadow_twins.resize(obj_count);
        for (u32 o = 0; o < obj_count; ++o) {
            IReader* S = chunk->open_chunk(o);
            if (!S) {
                chunk->close();
                return fail("level.details lacks a grass type");
            }
            string256 fnT, fnS;
            S->r_stringZ(fnS, sizeof(fnS));
            S->r_stringZ(fnT, sizeof(fnT));
            S->close();
            g_twin = true;
            twins[o].create(fnS, fnT);
            g_twin = false;
            // Written by Ivan Danko, 2026-12-07: the shadow twin, the same way ( grass_gpu_twin_ps swaps the pixel shader )
            // Створено (Ivan Danko, 2026-12-07): тіньовий двійник, так само ( grass_gpu_twin_ps замінює піксельний шейдер )
            if (!shadow_off) {
                g_twin_shadow = true;
                shadow_twins[o].create(fnS, fnT);
                g_twin_shadow = false;
            }
        }
        chunk->close();

        // Each twin must be a separate shader with the same passes, and each of its passes must take a GPU copy of
        // a grass vertex shader ( a grass type with another vertex shader cannot be drawn this way ).
        // Кожен двійник має бути окремим шейдером з тими самими проходами, і кожен його прохід має брати GPU-копію
        // вершинного шейдера трави ( тип трави з іншим вершинним шейдером так не намалювати ).
        for (u32 o = 0; o < obj_count; ++o) {
            const Shader* s = dm.objects[o]->shader._get();
            const Shader* t = twins[o]._get();
            if (!s || !t || s == t)
                return fail("a grass shader got no GPU twin");
            for (u32 e = 0; e < 2; ++e) {
                const ShaderElement* se = s->E[e]._get();
                const ShaderElement* te = t->E[e]._get();
                const u32 sn = se ? u32(se->passes.size()) : 0;
                const u32 tn = te ? u32(te->passes.size()) : 0;
                if (sn != tn)
                    return fail("a GPU twin of a grass shader has other passes");
                for (u32 p = 0; p < tn; ++p) {
                    const SPass* pass = te->passes[p]._get();
                    if (!pass || !pass->vs._get() || !strstr(pass->vs->cName.c_str(), "_gpu")) {
                        Msg("! [GRASS GPU] the grass type %u has the vertex shader '%s' without a GPU copy", o,
                            (pass && pass->vs._get()) ? pass->vs->cName.c_str() : "none");
                        return fail("a grass vertex shader has no GPU copy");
                    }
                    // Written by Ivan Danko, 2026-12-08: design G2 - deffer_grass_gpu.vs hands its values packed
                    // ( grass_gpu_io.h ): only deffer_grass_gpu.ps reads them ( grass_gpu_twin_ps ), and both must
                    // have compiled; else the grass is drawn the old way.
                    // Створено (Ivan Danko, 2026-12-08): проєкт G2 - deffer_grass_gpu.vs передає значення
                    // упакованими ( grass_gpu_io.h ): їх читає лише deffer_grass_gpu.ps ( grass_gpu_twin_ps ), і
                    // обидва мають бути скомпільовані; інакше трава малюється по-старому.
                    if (strstr(pass->vs->cName.c_str(), "deffer_grass_gpu") &&
                        (!pass->vs->vs || !pass->ps._get() || !pass->ps->ps ||
                         !strstr(pass->ps->cName.c_str(), "deffer_grass_gpu"))) {
                        Msg("! [GRASS GPU] the grass type %u: the pixel shader '%s' after deffer_grass_gpu", o,
                            pass->ps._get() ? pass->ps->cName.c_str() : "none");
                        return fail("a grass pixel shader does not read the packed values");
                    }
                }
            }
        }

        // Written by Ivan Danko, 2026-12-07: each shadow twin must be a separate shader with the passes of its twin, each
        // pass with a shadow pixel shader and a GPU copy of a grass vertex shader; else no shadow twins at all ( the
        // shadow passes draw with the twins ).
        // Створено (Ivan Danko, 2026-12-07): кожен тіньовий двійник має бути окремим шейдером із проходами свого
        // двійника, кожен прохід - з тіньовим піксельним шейдером і GPU-копією вершинного шейдера трави; інакше тіньових
        // двійників немає зовсім ( проходи тіні малюють двійниками ).
        for (u32 o = 0; o < obj_count && !shadow_off; ++o) {
            const Shader* t = twins[o]._get();
            const Shader* h = shadow_twins[o]._get();
            if (!h || h == t) {
                shadow_off = "a grass shader got no shadow twin";
                break;
            }
            for (u32 e = 0; e < 2 && !shadow_off; ++e) {
                const ShaderElement* te = t->E[e]._get();
                const ShaderElement* he = h->E[e]._get();
                const u32 tn = te ? u32(te->passes.size()) : 0;
                const u32 hn = he ? u32(he->passes.size()) : 0;
                if (tn != hn) {
                    shadow_off = "a shadow twin has other passes";
                    break;
                }
                for (u32 p = 0; p < hn; ++p) {
                    const SPass* pass = he->passes[p]._get();
                    // Edited by Ivan Danko, 2026-12-08: design G2 - + !pass->ps->ps: a shadow pixel shader that did not
                    // compile ( grass_gpu_shadow.ps reads the packed values now ) leaves no shadow twins
                    // Змінено (Ivan Danko, 2026-12-08): проєкт G2 - + !pass->ps->ps: тіньовий піксельний шейдер, що не
                    // скомпілювався ( grass_gpu_shadow.ps тепер читає упаковані значення ), лишає без тіньових
                    // двійників
                    if (!pass || !pass->ps._get() || !pass->ps->ps || !pass->vs._get() ||
                        !strstr(pass->ps->cName.c_str(), "grass_gpu_shadow") ||
                        !strstr(pass->vs->cName.c_str(), "_gpu")) {
                        Msg("! [GRASS GPU] the grass type %u has the shadow pass pixel shader '%s'", o,
                            (pass && pass->ps._get()) ? pass->ps->cName.c_str() : "none");
                        shadow_off = "a grass pass has no shadow pixel shader";
                        break;
                    }
                }
            }
        }
        if (shadow_off) {
            shadow_twins.clear();
            Msg("~ [GRASS GPU] no shadow twins ( %s ): the grass shadow is drawn with the grass shader", shadow_off);
        }
        // the grass types: the radius, the flags and the mesh of each ( hw_Load_Geom: hw_BatchSize copies a type )
        // типи трави: радіус, прапорці й сітка кожного ( hw_Load_Geom: hw_BatchSize копій на тип )
        u32 objs[kObjects * 8] = {};
        u32 vOffset = 0, iOffset = 0;
        for (u32 o = 0; o < obj_count; ++o) {
            const CDetail& D = *dm.objects[o];
            u32 f = 0;
            if (!D.m_Flags.is(DO_NO_WAVING))
                f |= GGO_WAVING;
            if (D.shader->E[0] && D.shader->E[0]->passes.size())
                f |= GGO_E0;
            if (D.shader->E[1] && D.shader->E[1]->passes.size())
                f |= GGO_E1;
            obj_flags[o] = f;
            objs[o * 8 + 0] = f2u(D.bv_sphere.R);
            objs[o * 8 + 1] = f;
            objs[o * 8 + 2] = D.number_indices;
            objs[o * 8 + 3] = iOffset;
            objs[o * 8 + 4] = vOffset;
            blade_reach = std::max(blade_reach, D.bv_sphere.R * D.m_fMaxScale);
            // Written by Ivan Danko, 2026-12-08: design G1 - the vertex reach: the far side of the bounding sphere, or
            // a vertex farther still ( the mesh CDetail::Load read )
            // Створено (Ivan Danko, 2026-12-08): проєкт G1 - досяжність вершини: дальній бік обмежувальної сфери або
            // ще дальша вершина ( сітка, яку прочитав CDetail::Load )
            float vmax = D.bv_sphere.P.magnitude() + D.bv_sphere.R;
            if (D.vertices)
                for (u32 vi = 0; vi < D.number_vertices; ++vi)
                    vmax = std::max(vmax, D.vertices[vi].P.magnitude());
            vertex_reach = std::max(vertex_reach, vmax * D.m_fMaxScale);
            vOffset += dm.hw_BatchSize * D.number_vertices;
            iOffset += dm.hw_BatchSize * D.number_indices;
        }

        xr_vector<u32> zeros(kSlots * 4, 0);
        if (!raw_buffer(kSlots * kRecord, true, false, 0, rec, &b_records, &s_records, nullptr) ||
            !raw_buffer(kObjects * kObj, true, false, 0, objs, &b_objs, &s_objs, nullptr) ||
            !raw_buffer((kLists + 1) * 4, true, false, 0, bases, &b_bases, &s_bases, nullptr) ||
            !raw_buffer(kSlots * kState, false, true, 0, zeros.data(), &b_state, nullptr, &u_state) ||
            !raw_buffer(kSlots * 4, false, true, 0, zeros.data(), &b_vis, nullptr, &u_vis) ||
            !raw_buffer(16, false, true, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, zeros.data(), &b_disp, nullptr,
                        &u_disp) ||
            !raw_buffer(kLists * 4, false, true, 0, zeros.data(), &b_cursors, nullptr, &u_cursors) ||
            !raw_buffer(kLists * kArgs, false, true, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, zeros.data(), &b_args,
                        nullptr, &u_args) ||
            !raw_buffer(16, false, true, 0, zeros.data(), &b_stats, nullptr, &u_stats))
            return fail("a buffer was not created");
        for (u32 r = 0; r < kRing; ++r) {
            D3D11_BUFFER_DESC d = {};
            d.ByteWidth = 16;
            d.Usage = D3D11_USAGE_STAGING;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(HW.pDevice->CreateBuffer(&d, nullptr, &ring[r])))
                return fail("a read-back buffer was not created");
        }
        D3D11_BUFFER_DESC d = {};
        d.ByteWidth = sizeof(cb);
        d.Usage = D3D11_USAGE_DYNAMIC;
        d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(HW.pDevice->CreateBuffer(&d, nullptr, &b_cb)))
            return fail("the constant buffer was not created");

        // the video memory limit: 1/8 of the card's own memory, at least 128 MB
        // межа відеопам'яті: 1/8 власної пам'яті відеокарти, щонайменше 128 МБ
        DXGI_ADAPTER_DESC ad;
        if (HW.m_pAdapter && SUCCEEDED(HW.m_pAdapter->GetDesc(&ad)))
            vram_cap = std::max<u64>(u64(ad.DedicatedVideoMemory) / 8, u64(128) << 20);
        else
            vram_cap = u64(256) << 20;

        marked.assign(kSlots, 0);
        dirty.reserve(256);
        ok = true;
        all_dirty = true;
        return true;
    }

    u64 vram_used(u64 units, u64 insts) const {
        return units * kUnit * (kBlade + 4) + insts * kInst + u64(kSlots) * (kRecord + kState + 4);
    }

    // new blade and opacity buffers of "units" units; keep = the old blades are copied over
    // нові буфери травинок і непрозорості на "units" одиниць; keep = старі травинки копіюються
    bool make_buffers(u32 units, bool keep) {
        ID3D11Buffer* nb = nullptr;
        ID3D11ShaderResourceView* ns = nullptr;
        ID3D11Buffer* na = nullptr;
        ID3D11ShaderResourceView* nas = nullptr;
        ID3D11UnorderedAccessView* nau = nullptr;
        if (!raw_buffer(units * kUnit * kBlade, true, false, 0, nullptr, &nb, &ns, nullptr) ||
            !raw_buffer(units * kUnit * 4, true, true, 0, nullptr, &na, &nas, &nau)) {
            rel(ns);
            rel(nb);
            rel(nau);
            rel(nas);
            rel(na);
            return false;
        }
        if (keep && top && b_blades && b_alpha) {
            D3D11_BOX box = {0, 0, 0, top * kUnit * kBlade, 1, 1};
            HW.pContext->CopySubresourceRegion(nb, 0, 0, 0, 0, b_blades, 0, &box);
            box.right = top * kUnit * 4;
            HW.pContext->CopySubresourceRegion(na, 0, 0, 0, 0, b_alpha, 0, &box);
        }
        rel(s_blades);
        rel(b_blades);
        rel(u_alpha);
        rel(s_alpha);
        rel(b_alpha);
        b_blades = nb;
        s_blades = ns;
        b_alpha = na;
        s_alpha = nas;
        u_alpha = nau;
        cap = units;
        // Written by Ivan Danko, 2026-12-10: for the video memory line of upload
        // Написано (Ivan Danko, 2026-12-10): для рядка відеопам'яті в upload
        resized = true;
        return true;
    }

    // the blade buffer doubles ( or takes "need", the most the limit allows )
    // буфер травинок подвоюється ( або бере "need", найбільше, що дозволяє межа )
    bool grow(u32 need) {
        // Edited by Ivan Danko, 2026-12-10: the need + 25 % ( was: the buffer doubled ) - less video memory held
        // Змінено (Ivan Danko, 2026-12-10): потреба + 25 % ( було: подвоєний буфер ) - менше зайнятої відеопам'яті
        u32 units = std::max(need + need / 4, kMinUnits);
        if (vram_used(units, inst_cap) > vram_cap)
            units = need;
        if (vram_used(units, inst_cap) > vram_cap)
            return false;
        return make_buffers(units, true);
    }

    // what a cache slot holds now: per part its grass type and its blades by variant
    // що комірка кешу має зараз: для кожної частини її тип трави і її травинки за варіантом
    void scan(const CDetailManager& dm, const Slot& S, slot_m& m) const {
        for (u32 p = 0; p < dm_obj_in_slot; ++p) {
            const SlotPart& sp = S.G[p];
            const u32 id = sp.id;
            u32 n = (id != DetailSlot::ID_Empty && id < obj_count) ? u32(sp.items.size()) : 0;
            if (n > 0xffff)
                n = 0xffff; // the record keeps 16 bits a part / запис тримає 16 бітів на частину
            m.ids[p] = n ? id : kNoId;
            m.n[p] = n;
            m.v1[p] = 0;
            m.v2[p] = 0;
            if (n && (obj_flags[id] & GGO_WAVING)) {
                u32 v2 = 0;
                for (u32 i = 0; i < n; ++i)
                    if (sp.items[i]->vis_ID == 2)
                        ++v2;
                m.v2[p] = v2;
                m.v1[p] = n - v2;
            }
        }
    }

    // a slot's blades into ( or out of ) the counts of its grass types / травинки комірки до ( або з ) лічильників
    void count(const slot_m& m, bool add) {
        for (u32 p = 0; p < dm_obj_in_slot; ++p) {
            if (!m.n[p])
                continue;
            const u32 id = m.ids[p];
            if (add) {
                n_all[id] += m.n[p];
                n_v1[id] += m.v1[p];
                n_v2[id] += m.v2[p];
            } else {
                n_all[id] -= m.n[p];
                n_v1[id] -= m.v1[p];
                n_v2[id] -= m.v2[p];
            }
        }
        bases_dirty = true;
    }

    // A slot's blades as the GPU reads them ( grass_gpu.h ): the rows of the blade's matrix as the old code put them
    // into "array" before the scale, the terrain normal, the scale ( negative = wave variant 2 ); and its opacity.
    // Травинки комірки, якими їх читає GPU ( grass_gpu.h ): рядки матриці травинки, як старий код клав їх в "array"
    // до масштабу, нормаль ґрунту, масштаб ( від'ємний = варіант хвилі 2 ); і її непрозорість.
    void put_blades(const Slot& S, const slot_m& m, float* b, float* a) const {
        for (u32 p = 0; p < dm_obj_in_slot; ++p) {
            const u32 n = m.n[p];
            if (!n)
                continue;
            const SlotPart& sp = S.G[p];
            const bool waving = (obj_flags[m.ids[p]] & GGO_WAVING) != 0;
            for (u32 i = 0; i < n; ++i, b += 16, ++a) {
                const SlotItem& I = *sp.items[i];
                const Fmatrix& M = I.mRotY;
                b[0] = M._11;
                b[1] = M._21;
                b[2] = M._31;
                b[3] = M._41;
                b[4] = M._12;
                b[5] = M._22;
                b[6] = M._32;
                b[7] = M._42;
                b[8] = M._13;
                b[9] = M._23;
                b[10] = M._33;
                b[11] = M._43;
                b[12] = I.normal.x;
                b[13] = I.normal.y;
                b[14] = I.normal.z;
                b[15] = (waving && I.vis_ID == 2) ? -I.scale : I.scale;
                *a = I.alpha < 0.f ? 0.f : (I.alpha > 1.f ? 1.f : I.alpha);
            }
        }
    }

    // A slot's record ( grass_gpu_common.h ): its sphere, its box with the sun and sky light of its blades ( the same
    // for every blade of a slot, cache_Decompress ), its first blade, the blade counts and grass types of its parts.
    // Запис комірки ( grass_gpu_common.h ): її сфера, її коробка зі світлом сонця й неба її травинок ( те саме для
    // кожної травинки комірки, cache_Decompress ), її перша травинка, кількість травинок і типи трави її частин.
    void write_record(const Slot& S, u32 idx) {
        const slot_m& m = slots[idx];
        u32* r = rec + idx * 16;
        float sun = 0.f, hemi = 0.f;
        for (u32 p = 0; p < dm_obj_in_slot; ++p) {
            if (m.n[p]) {
                sun = S.G[p].items[0]->c_sun;
                hemi = S.G[p].items[0]->c_hemi;
                break;
            }
        }
        r[0] = f2u(S.vis.sphere.P.x);
        r[1] = f2u(S.vis.sphere.P.y);
        r[2] = f2u(S.vis.sphere.P.z);
        r[3] = f2u(S.vis.sphere.R);
        r[4] = f2u(S.vis.box.min.x);
        r[5] = f2u(S.vis.box.min.y);
        r[6] = f2u(S.vis.box.min.z);
        r[7] = f2u(sun);
        r[8] = f2u(S.vis.box.max.x);
        r[9] = f2u(S.vis.box.max.y);
        r[10] = f2u(S.vis.box.max.z);
        r[11] = f2u(hemi);
        r[12] = m.first * kUnit;
        r[13] = m.n[0] | (m.n[1] << 16);
        r[14] = m.n[2] | (m.n[3] << 16);
        r[15] = (m.ids[0] & 0xff) | ((m.ids[1] & 0xff) << 8) | ((m.ids[2] & 0xff) << 16) | ((m.ids[3] & 0xff) << 24);
        rec_dirty.push_back(idx);
    }

    void upload_range(u32 first_blade, u32 count, const float* b, const float* a) {
        D3D11_BOX box = {first_blade * kBlade, 0, 0, (first_blade + count) * kBlade, 1, 1};
        HW.pContext->UpdateSubresource(b_blades, 0, &box, b, 0, 0);
        box.left = first_blade * 4;
        box.right = (first_blade + count) * 4;
        HW.pContext->UpdateSubresource(b_alpha, 0, &box, a, 0, 0);
    }

    bool alloc(u32 units, u32& first) {
        if (units <= kClasses && !free_units[units].empty()) {
            first = free_units[units].back();
            free_units[units].pop_back();
            live += units;
            return true;
        }
        if (top + units > cap)
            return false;
        first = top;
        top += units;
        live += units;
        return true;
    }

    // a freed block goes to the list of its size ( a larger one waits for the next full layout )
    // звільнений блок іде до списку свого розміру ( більший чекає наступного повного розкладання )
    void release_units(u32 first, u32 units) {
        live -= units;
        if (units <= kClasses)
            free_units[units].push_back(first);
    }

    // one changed slot; false = only a full layout helps / одна змінена комірка; false = допоможе лише повне розкладання
    bool update_slot(const CDetailManager& dm, u32 idx) {
        slot_m& m = slots[idx];
        const Slot& S = dm.cache_pool[idx];
        count(m, false);
        if (m.units)
            release_units(m.first, m.units);
        m.first = 0;
        m.units = 0;
        scan(dm, S, m);
        const u32 total = m.n[0] + m.n[1] + m.n[2] + m.n[3];
        if (total) {
            const u32 units = (total + kUnit - 1) / kUnit;
            u32 first = 0;
            if (!alloc(units, first)) {
                // half of the used part is holes: lay everything out again instead of growing
                // половина зайнятої частини - дірки: розкласти все заново замість росту
                if (top - live > live / 2)
                    return false;
                if (!grow(top + units) || !alloc(units, first))
                    return false;
            }
            m.first = first;
            m.units = units;
            if (stage_b.size() < total * 16)
                stage_b.resize(total * 16);
            if (stage_a.size() < total)
                stage_a.resize(total);
            put_blades(S, m, stage_b.data(), stage_a.data());
            upload_range(first * kUnit, total, stage_b.data(), stage_a.data());
        }
        count(m, true);
        write_record(S, idx);
        return true;
    }

    // every slot again from the start of the blade buffer / кожна комірка заново від початку буфера травинок
    bool relayout(const CDetailManager& dm) {
        u64 need = 0;
        u64 blades = 0;
        // Written by Ivan Danko, 2026-12-10: the instances flush_bases needs: every blade once ( variant 0 ) and each
        // blade of a waving grass type once more ( its wave variant )
        // Написано (Ivan Danko, 2026-12-10): екземпляри, потрібні flush_bases: кожна травинка один раз ( варіант 0 ) і
        // кожна травинка типу трави, що хвилюється, ще раз ( її варіант хвилі )
        u64 inst_need = 0;
        for (u32 idx = 0; idx < kSlots; ++idx) {
            slot_m& m = slots[idx];
            scan(dm, dm.cache_pool[idx], m);
            const u32 total = m.n[0] + m.n[1] + m.n[2] + m.n[3];
            m.units = (total + kUnit - 1) / kUnit;
            need += m.units;
            blades += total;
            // Written by Ivan Danko, 2026-12-10: inst_need ( above )
            // Написано (Ivan Danko, 2026-12-10): inst_need ( вище )
            inst_need += total;
            for (u32 p = 0; p < dm_obj_in_slot; ++p)
                inst_need += m.v1[p] + m.v2[p];
        }
        // Edited by Ivan Danko, 2026-12-10: the limit counts inst_need, not the instance buffer of the last layout
        // ( was inst_cap ): flush_bases makes that buffer again for the need
        // Змінено (Ivan Danko, 2026-12-10): межа рахує inst_need, а не буфер екземплярів останнього розкладання ( було
        // inst_cap ): flush_bases робить цей буфер заново під потребу
        if (vram_used(need, inst_need) > vram_cap) {
            Msg("! [GRASS GPU] the grass cache holds %u blades: %u MB, more than the limit of %u MB", u32(blades),
                u32(vram_used(need, inst_need) >> 20), u32(vram_cap >> 20));
            return false;
        }
        // Edited by Ivan Danko, 2026-12-10: the blade buffer is made again also when the need is under half of it ( it
        // shrinks to the need + 25 % ) or when it and the instances are over the limit ( was: only a need over it )
        // Змінено (Ivan Danko, 2026-12-10): буфер травинок робиться заново також, коли потреба менша за його половину
        // ( він зменшується до потреби + 25 % ) або коли він і екземпляри понад межу ( було: лише потреба понад нього )
        u64 units = std::max<u64>(need + need / 4, kMinUnits);
        if (vram_used(units, inst_need) > vram_cap)
            units = need;
        if (need > cap || (need < cap / 2 && units < cap) || vram_used(cap, inst_need) > vram_cap) {
            if (!make_buffers(u32(units), false))
                return false;
        }
        top = 0;
        live = 0;
        for (auto& list : free_units)
            list.clear();
        memset(n_all, 0, sizeof(n_all));
        memset(n_v1, 0, sizeof(n_v1));
        memset(n_v2, 0, sizeof(n_v2));
        u32 chunk_first = 0, chunk_len = 0;
        for (u32 idx = 0; idx < kSlots; ++idx) {
            slot_m& m = slots[idx];
            const Slot& S = dm.cache_pool[idx];
            m.first = top;
            top += m.units;
            live += m.units;
            count(m, true);
            write_record(S, idx);
            const u32 total = m.n[0] + m.n[1] + m.n[2] + m.n[3];
            if (!total)
                continue;
            const u32 B = m.first * kUnit;
            if (chunk_len && B + total - chunk_first > kChunk) {
                upload_range(chunk_first, chunk_len, stage_b.data(), stage_a.data());
                chunk_len = 0;
            }
            if (!chunk_len)
                chunk_first = B;
            const u32 end = B + total - chunk_first;
            if (stage_b.size() < end * 16)
                stage_b.resize(end * 16);
            if (stage_a.size() < end)
                stage_a.resize(end);
            put_blades(S, m, stage_b.data() + (B - chunk_first) * 16, stage_a.data() + (B - chunk_first));
            chunk_len = end;
        }
        if (chunk_len)
            upload_range(chunk_first, chunk_len, stage_b.data(), stage_a.data());
        HW.pContext->UpdateSubresource(b_records, 0, nullptr, rec, 0, 0);
        rec_dirty.clear();
        std::fill(marked.begin(), marked.end(), u8(0));
        dirty.clear();
        all_dirty = false;
        bases_dirty = true;
        Msg("* [GRASS GPU] the grass cache laid out: %u blades, %u MB of video memory ( limit %u MB )", u32(blades),
            u32(vram_used(cap, inst_cap) >> 20), u32(vram_cap >> 20));
        return true;
    }

    // the changed records, in runs ( holes of up to 8 records go along ) / змінені записи, відрізками
    void flush_records() {
        if (rec_dirty.empty())
            return;
        std::sort(rec_dirty.begin(), rec_dirty.end());
        const u32 n = u32(rec_dirty.size());
        u32 i = 0;
        while (i < n) {
            const u32 a = rec_dirty[i];
            u32 b = a;
            ++i;
            while (i < n && rec_dirty[i] <= b + 8) {
                b = std::max(b, rec_dirty[i]);
                ++i;
            }
            D3D11_BOX box = {a * kRecord, 0, 0, (b + 1) * kRecord, 1, 1};
            HW.pContext->UpdateSubresource(b_records, 0, &box, rec + a * 16, 0, 0);
        }
        rec_dirty.clear();
    }

    // The place of each list in the instance buffer: variant 0 can take any blade of its grass type, variant 1 and
    // 2 only the blades of that wave variant; a list never gets more than that ( one list a blade a pass ).
    // Місце кожного списку в буфері екземплярів: варіант 0 може взяти будь-яку травинку свого типу трави, варіанти 1 і
    // 2 - лише травинки цього варіанта хвилі; список ніколи не отримує більше ( один список на травинку за прохід ).
    bool flush_bases() {
        if (!bases_dirty)
            return true;
        bases_dirty = false;
        u32 b = 0;
        for (u32 L = 0; L < kLists; ++L) {
            const u32 o = L % kObjects;
            const u32 v = L / kObjects;
            bases[L] = b;
            b += v == 0 ? n_all[o] : (v == 1 ? n_v1[o] : n_v2[o]);
        }
        bases[kLists] = b;
        mask_all = 0;
        for (u32 o = 0; o < kObjects; ++o)
            if (n_all[o])
                mask_all |= u64(1) << o;
        HW.pContext->UpdateSubresource(b_bases, 0, nullptr, bases, 0, 0);
        // Edited by Ivan Danko, 2026-12-10: made again also when the need is under half of the buffer ( it shrinks to
        // the need + 25 % ) or when the blade buffer and it are over the limit ( relayout sized the blade buffer
        // for the need: this buffer then fits beside it )
        // Змінено (Ivan Danko, 2026-12-10): робиться заново також, коли потреба менша за половину буфера ( він
        // зменшується до потреби + 25 % ) або коли буфер травинок і він понад межу ( relayout розмірив буфер травинок
        // під потребу: тоді цей буфер вміщується поруч )
        if (b > inst_cap || (inst_cap > 65536u && b < inst_cap / 2) || vram_used(cap, inst_cap) > vram_cap) {
            u32 n = std::max(b + b / 4, 65536u);
            if (vram_used(cap, n) > vram_cap)
                n = b;
            if (vram_used(cap, n) > vram_cap)
                return false;
            rel(u_inst);
            rel(s_inst);
            rel(b_inst);
            inst_cap = 0;
            if (!raw_buffer(n * kInst, true, true, 0, nullptr, &b_inst, &s_inst, &u_inst)) {
                rel(u_inst);
                rel(s_inst);
                rel(b_inst);
                return false;
            }
            inst_cap = n;
            // Written by Ivan Danko, 2026-12-10: for the video memory line of upload
            // Написано (Ivan Danko, 2026-12-10): для рядка відеопам'яті в upload
            resized = true;
        }
        return true;
    }

    // the slots changed since the last upload ( or all of them ) into GPU memory; false = over the limit
    // комірки, змінені після останнього завантаження ( або всі ), - у пам'ять GPU; false = понад межу
    bool upload(const CDetailManager& dm) {
        // Written by Ivan Danko, 2026-12-10: laid = this upload laid every slot out ( relayout sized both buffers )
        // Написано (Ivan Danko, 2026-12-10): laid = це завантаження розклало кожну комірку ( relayout розмірив обидва
        // буфери )
        bool laid = false;
        if (all_dirty || dirty.size() >= kSlots) {
            if (!relayout(dm))
                return false;
            laid = true;
        } else {
            for (u32 i = 0; i < u32(dirty.size()); ++i) {
                if (!update_slot(dm, dirty[i])) {
                    if (!relayout(dm))
                        return false;
                    laid = true;
                    break;
                }
            }
            for (u32 idx : dirty)
                marked[idx] = 0;
            dirty.clear();
        }
        flush_records();
        // Edited by Ivan Danko, 2026-12-10: the instances do not fit beside the blade buffer: one full layout ( it
        // sizes both buffers for the need ) before the old way ( was: the old way at once ); then one line with the
        // video memory when a buffer was made again ( make_buffers, flush_bases )
        // Змінено (Ivan Danko, 2026-12-10): екземпляри не вміщуються поруч із буфером травинок: одне повне розкладання
        // ( воно розмірює обидва буфери під потребу ) перед старим шляхом ( було: старий шлях одразу ); далі один
        // рядок із відеопам'яттю, коли буфер зроблено заново ( make_buffers, flush_bases )
        if (!flush_bases()) {
            if (laid || !relayout(dm) || !flush_bases())
                return false;
        }
        if (resized) {
            resized = false;
            Msg("* [GRASS GPU] video memory: %u MB ( blades %u MB, instances %u MB ), limit %u MB",
                u32(vram_used(cap, inst_cap) >> 20), u32((u64(cap) * kUnit * (kBlade + 4)) >> 20),
                u32((u64(inst_cap) * kInst) >> 20), u32(vram_cap >> 20));
        }
        return true;
    }

    // Written by Ivan Danko, 2026-12-10: over the limit ( gpu_Cull ): the blade, opacity and instance buffers go
    // ( their video memory goes back to the textures ); the next upload lays every slot out again from nothing
    // Написано (Ivan Danko, 2026-12-10): понад межу ( gpu_Cull ): буфери травинок, непрозорості й екземплярів ідуть
    // ( їхня відеопам'ять повертається текстурам ); наступне завантаження розкладає кожну комірку заново з нуля
    void drop() {
        rel(s_blades);
        rel(b_blades);
        rel(u_alpha);
        rel(s_alpha);
        rel(b_alpha);
        rel(u_inst);
        rel(s_inst);
        rel(b_inst);
        top = cap = live = 0;
        inst_cap = 0;
        for (auto& list : free_units)
            list.clear();
        std::fill(marked.begin(), marked.end(), u8(0));
        dirty.clear();
        rec_dirty.clear();
        all_dirty = true;
        resized = false;
    }

    // Written by Ivan Danko, 2026-12-10: does the grass of the cache fit into the limit now? The blade units and the
    // instances relayout counts ( a part of a waving grass type twice: variant 0 + its wave variant ), on the CPU only
    // Написано (Ivan Danko, 2026-12-10): чи вміщується трава кешу в межу зараз? Одиниці травинок і екземпляри, які
    // рахує relayout ( частина типу трави, що хвилюється, двічі: варіант 0 + її варіант хвилі ), лише на CPU
    bool fits(const CDetailManager& dm) const {
        u64 need = 0, inst = 0;
        for (u32 idx = 0; idx < kSlots; ++idx) {
            const Slot& S = dm.cache_pool[idx];
            u32 total = 0;
            for (u32 p = 0; p < dm_obj_in_slot; ++p) {
                const SlotPart& sp = S.G[p];
                const u32 id = sp.id;
                u32 n = (id != DetailSlot::ID_Empty && id < obj_count) ? u32(sp.items.size()) : 0;
                if (n > 0xffff)
                    n = 0xffff;
                total += n;
                inst += (n && (obj_flags[id] & GGO_WAVING)) ? 2 * n : n;
            }
            need += (total + kUnit - 1) / kUnit;
        }
        // Edited by Ivan Danko, 2026-12-10: with the room relayout and flush_bases give both buffers ( the need +
        // 25 % ) ( was: the need alone ): at the edge of the limit the grass would come back, fill the buffers and fail
        // again every kRetryMs, each time with a layout of every slot ( one heavy frame )
        // Змінено (Ivan Danko, 2026-12-10): із запасом, який relayout і flush_bases дають обом буферам ( потреба +
        // 25 % ) ( було: сама потреба ): на краю межі трава поверталася б, заповнювала буфери й падала знову кожні
        // kRetryMs, щоразу з розкладанням кожної комірки ( один важкий кадр )
        const u64 units = std::max<u64>(need + need / 4, kMinUnits);
        const u64 insts = std::max<u64>(inst + inst / 4, 65536u);
        return vram_used(units, insts) <= vram_cap;
    }

    // the grass types of the slots within "reach" metres of ( cx, cz ) / типи трави комірок у межах "reach" метрів
    u64 mask_near(CDetailManager& dm, float cx, float cz, float reach) {
        std::lock_guard<std::recursive_mutex> lock(dm.MT);
        u64 m = 0;
        const int x0 = iFloor((cx - reach) / dm_slot_size), x1 = iFloor((cx + reach) / dm_slot_size);
        const int z0 = iFloor((cz - reach) / dm_slot_size), z1 = iFloor((cz + reach) / dm_slot_size);
        for (int sz = z0; sz <= z1; ++sz) {
            const int gz = dm.cache_cz + dm_size - sz;
            if (gz < 0 || gz >= dm_cache_line)
                continue;
            for (int sx = x0; sx <= x1; ++sx) {
                const int gx = sx - dm.cache_cx + dm_size;
                if (gx < 0 || gx >= dm_cache_line)
                    continue;
                const slot_m& s = slots[u32(dm.cache[gz][gx] - dm.cache_pool)];
                for (u32 p = 0; p < dm_obj_in_slot; ++p)
                    if (s.n[p])
                        m |= u64(1) << s.ids[p];
            }
        }
        return m;
    }

    // The Hi-Z atlas: level 0 = half the screen ( rounded up ) at ( 0, 0 ), each next level half the last one, in a
    // column to its right. The rects go to the constants ( GG_HIZ_RECT ).
    // Атлас Hi-Z: рівень 0 = половина екрана ( з округленням угору ) в ( 0, 0 ), кожен наступний рівень - половина
    // попереднього, стовпцем праворуч від нього. Прямокутники йдуть до констант ( GG_HIZ_RECT ).
    bool make_atlas(u32 W, u32 H) {
        rel(u_hiz);
        rel(s_hiz);
        rel(t_hiz);
        hiz_w = hiz_h = levels = 0;
        u32 w = (W + 1) / 2, h = (H + 1) / 2;
        rects[0][0] = 0;
        rects[0][1] = 0;
        rects[0][2] = w;
        rects[0][3] = h;
        const u32 x = w;
        u32 aw = w, ah = h, y = 0, lv = 1;
        while ((w > 1 || h > 1) && lv < kHizMax) {
            w = (w + 1) / 2;
            h = (h + 1) / 2;
            rects[lv][0] = x;
            rects[lv][1] = y;
            rects[lv][2] = w;
            rects[lv][3] = h;
            y += h;
            aw = std::max(aw, x + w);
            ah = std::max(ah, y);
            ++lv;
        }
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = aw;
        d.Height = ah;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R32_FLOAT;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        if (FAILED(HW.pDevice->CreateTexture2D(&d, nullptr, &t_hiz)) ||
            FAILED(HW.pDevice->CreateShaderResourceView(t_hiz, nullptr, &s_hiz)) ||
            FAILED(HW.pDevice->CreateUnorderedAccessView(t_hiz, nullptr, &u_hiz))) {
            rel(u_hiz);
            rel(s_hiz);
            rel(t_hiz);
            return false;
        }
        hiz_w = W;
        hiz_h = H;
        levels = lv;
        return true;
    }

    // The main view: a copy of the depth buffer the grass is about to be drawn into ( CBackend::get_ZB ), for the
    // Hi-Z pyramid. False = no Hi-Z in this pass ( r__grass_gpu_hiz 0, MSAA, a depth buffer that cannot be copied,
    // a viewport that is not the whole buffer ).
    // Основний вид: копія буфера глибини, у який зараз малюватиметься трава ( CBackend::get_ZB ), для піраміди Hi-Z.
    // False = без Hi-Z у цьому проході ( r__grass_gpu_hiz 0, MSAA, буфер глибини, який не копіюється, вікно
    // виводу не на весь буфер ).
    bool hiz_prepare() {
        if (!ps_r__grass_gpu_hiz || RImplementation.o.dx10_msaa)
            return false;
        ID3D11DepthStencilView* dsv = RCache.get_ZB();
        if (!dsv)
            return false;
        D3D11_DEPTH_STENCIL_VIEW_DESC vd;
        dsv->GetDesc(&vd);
        if (vd.ViewDimension != D3D11_DSV_DIMENSION_TEXTURE2D || vd.Texture2D.MipSlice != 0)
            return false;
        ID3D11Resource* res = nullptr;
        dsv->GetResource(&res);
        if (!res)
            return false;
        ID3D11Texture2D* src = nullptr;
        res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&src));
        res->Release();
        if (!src)
            return false;
        D3D11_TEXTURE2D_DESC sd;
        src->GetDesc(&sd);
        bool ready = false;
        do {
            if (bad && same_desc(sd, bad_desc))
                break;
            DXGI_FORMAT copy_fmt, view_fmt;
            if (sd.SampleDesc.Count != 1 || sd.ArraySize != 1 || !depth_formats(sd.Format, copy_fmt, view_fmt)) {
                bad = true;
                bad_desc = sd;
                Msg("~ [GRASS GPU] the depth buffer ( format %u, %u samples ) cannot be copied: no Hi-Z",
                    u32(sd.Format), sd.SampleDesc.Count);
                break;
            }
            D3D11_VIEWPORT vp;
            UINT nvp = 1;
            HW.pContext->RSGetViewports(&nvp, &vp);
            if (!nvp || vp.TopLeftX != 0.f || vp.TopLeftY != 0.f || vp.Width != float(sd.Width) ||
                vp.Height != float(sd.Height))
                break;
            if (!t_depth || depth_desc.Width != sd.Width || depth_desc.Height != sd.Height ||
                depth_desc.Format != copy_fmt || depth_desc.MipLevels != sd.MipLevels) {
                rel(s_depth);
                rel(t_depth);
                D3D11_TEXTURE2D_DESC cd = sd;
                cd.Format = copy_fmt;
                cd.Usage = D3D11_USAGE_DEFAULT;
                cd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                cd.CPUAccessFlags = 0;
                cd.MiscFlags = 0;
                D3D11_SHADER_RESOURCE_VIEW_DESC sv = {};
                sv.Format = view_fmt;
                sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                sv.Texture2D.MostDetailedMip = 0;
                sv.Texture2D.MipLevels = 1;
                if (FAILED(HW.pDevice->CreateTexture2D(&cd, nullptr, &t_depth)) ||
                    FAILED(HW.pDevice->CreateShaderResourceView(t_depth, &sv, &s_depth))) {
                    rel(s_depth);
                    rel(t_depth);
                    bad = true;
                    bad_desc = sd;
                    Msg("~ [GRASS GPU] the depth copy was not created: no Hi-Z");
                    break;
                }
                depth_desc = cd;
            }
            if ((!t_hiz || hiz_w != sd.Width || hiz_h != sd.Height) && !make_atlas(sd.Width, sd.Height)) {
                bad = true;
                bad_desc = sd;
                Msg("~ [GRASS GPU] the Hi-Z atlas was not created: no Hi-Z");
                break;
            }
            HW.pContext->CopyResource(t_depth, src);
            ready = true;
        } while (false);
        src->Release();
        if (!ready)
            return false;
        cb[20][0] = float(sd.Width);
        cb[20][1] = float(sd.Height);
        for (u32 k = 0; k < kHizMax; ++k)
            for (u32 c = 0; c < 4; ++c)
                cb[21 + k][c] = float(rects[k][c]);
        return true;
    }

    // planes of a view-projection matrix into the constants ( CFrustum: outside when n * p + d > 0 ); the unused
    // ones never cut
    // площини матриці вигляду-проєкції в константи ( CFrustum: зовні, коли n * p + d > 0 ); зайві ніколи не відтинають
    void planes(u32 first, u32 count, const Fmatrix& M, u32 mask) {
        CFrustum F;
        Fmatrix m = M;
        F.CreateFromMatrix(m, mask);
        for (u32 i = 0; i < count; ++i) {
            float* p = cb[first + i];
            if (int(i) < F.p_count) {
                p[0] = F.planes[i].n.x;
                p[1] = F.planes[i].n.y;
                p[2] = F.planes[i].n.z;
                p[3] = F.planes[i].d;
            } else {
                p[0] = p[1] = p[2] = 0.f;
                p[3] = -1e30f;
            }
        }
    }

    void cb_upload() {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(HW.pContext->Map(b_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            memcpy(m.pData, cb, sizeof(cb));
            HW.pContext->Unmap(b_cb, 0);
        }
    }

    // The compute passes of one pass: the Hi-Z pyramid ( the main view ), then the slots, the blades and the draw
    // arguments ( grass_gpu_slots.cs, grass_gpu_blades.cs, grass_gpu_args.cs ).
    // Обчислювальні проходи одного проходу: піраміда Hi-Z ( основний вид ), далі комірки, травинки й аргументи
    // малювання ( grass_gpu_slots.cs, grass_gpu_blades.cs, grass_gpu_args.cs ).
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( r4_occ_ruler.h ): the main view's visuals of this
    // frame against the Hi-Z just built; a ring copy is read 3 dispatches after its write, without a wait
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( r4_occ_ruler.h ): візуали головного виду цього кадру
    // проти щойно побудованого Hi-Z; копія кільця читається через 3 запуски після запису, без очікування
    void occ_dispatch(ID3D11DeviceContext* c) {
        u32 n = 0;
        const void* items = r4_occ_items(n);
        if (!items)
            return;
        if (occ_state == 0) {
            occ_state = 2;
            string_path p;
            strconcat(sizeof(p), p, ::Render->getShaderPath(), "occ_ruler.cs");
            if (!FS.exist("$game_shaders$", p)) {
                Msg("! [OCC RULER] the shader file '%s' is missing: the ruler 8d-0 counts nothing", p);
            } else {
                cs_occ = DEV->_CreateCS("occ_ruler");
                // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: 24 counts = 96 bytes ( occ_ruler.cs ), were 8 = 32
                // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: 24 лічильники = 96 байтів ( occ_ruler.cs ), було 8 = 32
                // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: kOccOut ( was 96 )
                // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: kOccOut ( було 96 )
                bool ok = cs_occ && cs_occ->sh &&
                          raw_buffer(kOccBytes, true, false, 0, nullptr, &b_occ_items, &s_occ_items, nullptr) &&
                          raw_buffer(kOccOut, false, true, 0, nullptr, &b_occ_out, nullptr, &u_occ_out);
                for (u32 r = 0; ok && r < kRing; ++r) {
                    D3D11_BUFFER_DESC d = {};
                    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: kOccOut bytes ( was 96 )
                    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: kOccOut байтів ( було 96 )
                    d.ByteWidth = kOccOut;
                    d.Usage = D3D11_USAGE_STAGING;
                    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                    ok = SUCCEEDED(HW.pDevice->CreateBuffer(&d, nullptr, &b_occ_read[r]));
                }
                if (ok)
                    occ_state = 1;
                else
                    Msg("! [OCC RULER] the compute shader or a buffer was not created: the ruler 8d-0 counts nothing");
            }
        }
        if (occ_state != 1 || n * 32 > kOccBytes) {
            r4_occ_note(2);
            return;
        }
        const u32 r = occ_at;
        if (occ_full[r]) {
            D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(c->Map(b_occ_read[r], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
                r4_occ_result((const u32*)m.pData);
                // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the verdicts after the 24 counts
                // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: вердикти після 24 лічильників
                r4_occ_verdicts(r, (const u32*)m.pData + 24);
                c->Unmap(b_occ_read[r], 0);
            } else
                r4_occ_note(1);
            occ_full[r] = false;
        }
        // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the hidden visuals of this list -> ring
        // copy r ( after the read of its last verdicts )
        // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: сховані візуали цього списку -> копія
        // кільця r ( після читання її останніх вердиктів )
        r4_occ_keep(r);
        const D3D11_BOX box = {0, 0, 0, n * 32, 1, 1};
        c->UpdateSubresource(b_occ_items, 0, &box, items, 0, 0);
        const UINT zeros[4] = {0, 0, 0, 0};
        c->ClearUnorderedAccessViewUint(u_occ_out, zeros);
        ID3D11ShaderResourceView* s[5] = {s_occ_items, nullptr, nullptr, nullptr, s_hiz};
        c->CSSetShaderResources(0, 5, s);
        c->CSSetUnorderedAccessViews(0, 1, &u_occ_out, nullptr);
        c->CSSetShader(cs_occ->sh, nullptr, 0);
        c->Dispatch(n / 64, 1, 1);
        ID3D11ShaderResourceView* none_s[5] = {};
        ID3D11UnorderedAccessView* none_u[1] = {};
        c->CSSetShaderResources(0, 5, none_s);
        c->CSSetUnorderedAccessViews(0, 1, none_u, nullptr);
        c->CopyResource(b_occ_read[r], b_occ_out);
        occ_full[r] = true;
        occ_at = (r + 1) % kRing;
        r4_occ_note(0);
    }

    void compute(bool hiz) {
        ID3D11DeviceContext* c = HW.pContext;
        const cs_state saved;
        ID3D11UnorderedAccessView* none_u[8] = {};
        ID3D11ShaderResourceView* none_s[8] = {};
        const UINT zeros[4] = {0, 0, 0, 0};
        cb_upload();
        c->CSSetConstantBuffers(0, 1, &b_cb);
        if (hiz) {
            c->CSSetShader(cs_hiz0->sh, nullptr, 0);
            c->CSSetShaderResources(5, 1, &s_depth);
            c->CSSetUnorderedAccessViews(0, 1, &u_hiz, nullptr);
            c->Dispatch((rects[0][2] + 7) / 8, (rects[0][3] + 7) / 8, 1);
            c->CSSetShaderResources(5, 1, none_s);
            c->CSSetShader(cs_hizn->sh, nullptr, 0);
            for (u32 k = 1; k < levels; ++k) {
                cb[33][0] = u2f(k);
                cb_upload();
                c->Dispatch((rects[k][2] + 7) / 8, (rects[k][3] + 7) / 8, 1);
            }
            c->CSSetUnorderedAccessViews(0, 1, none_u, nullptr);
            // Written by Ivan Danko, 2026-12-08: a GPU sub-part of the main view ends here: the uploads of this frame
            // + the depth copy + the Hi-Z pyramid
            // Створено (Ivan Danko, 2026-12-08): тут закінчується підчастина GPU основного виду: завантаження цього
            // кадру + копія глибини + піраміда Hi-Z
            r4_gpu_sub_mark("grass uploads + Hi-Z");
            // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 - the main view's visuals against this Hi-Z
            // ( r4_occ_ruler.h; "r__occ_ruler 1" only )
            // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 - візуали головного виду проти цього Hi-Z
            // ( r4_occ_ruler.h; лише "r__occ_ruler 1" )
            occ_dispatch(c);
        }
        c->ClearUnorderedAccessViewUint(u_cursors, zeros);
        c->ClearUnorderedAccessViewUint(u_disp, zeros);
        {
            ID3D11UnorderedAccessView* u[6] = {u_state, nullptr, nullptr, nullptr, u_vis, u_disp};
            ID3D11ShaderResourceView* s[5] = {s_records, nullptr, nullptr, nullptr, hiz ? s_hiz : nullptr};
            c->CSSetUnorderedAccessViews(0, 6, u, nullptr);
            c->CSSetShaderResources(0, 5, s);
            c->CSSetShader(cs_slots->sh, nullptr, 0);
            c->Dispatch((kSlots + 63) / 64, 1, 1);
        }
        {
            // u5 off: its buffer is the argument of this dispatch / u5 вимкнено: його буфер - аргумент цього запуску
            ID3D11UnorderedAccessView* u[6] = {u_state, u_alpha, u_inst, u_cursors, u_vis, nullptr};
            ID3D11ShaderResourceView* s[5] = {s_records, s_blades, s_objs, s_bases, nullptr};
            c->CSSetUnorderedAccessViews(0, 6, u, nullptr);
            c->CSSetShaderResources(0, 5, s);
            c->CSSetShader(cs_blades->sh, nullptr, 0);
            c->DispatchIndirect(b_disp, 0);
        }
        {
            ID3D11UnorderedAccessView* u[8] = {nullptr, nullptr, nullptr, u_cursors, nullptr, nullptr, u_args, u_stats};
            ID3D11ShaderResourceView* s[5] = {nullptr, nullptr, s_objs, s_bases, nullptr};
            c->CSSetUnorderedAccessViews(0, 8, u, nullptr);
            c->CSSetShaderResources(0, 5, s);
            c->CSSetShader(cs_args->sh, nullptr, 0);
            c->Dispatch((kLists + 63) / 64, 1, 1);
        }
        // ours off; the saved state comes back when "saved" goes / наші вимкнено; збережений стан повертає "saved"
        c->CSSetUnorderedAccessViews(0, 8, none_u, nullptr);
        c->CSSetShaderResources(0, 8, none_s);
    }
};

// Load(): after hw_Load. Only with "r__grass_gpu 1" at the level load, DirectX 11 and every shader file in place.
// Load(): після hw_Load. Лише з "r__grass_gpu 1" під час завантаження рівня, DirectX 11 і всіма файлами шейдерів.
void CDetailManager::gpu_Load() {
    gpu_Unload();
    if (!ps_r__grass_gpu) {
        Msg("* [GRASS GPU] off ( r__grass_gpu 0 at the level load ): the grass is drawn the old way");
        return;
    }
    if (!UseVS() || !dtFS || objects.empty() || !hw_VB || !hw_IB || !hw_BatchSize)
        return;
    if (HW.FeatureLevel < D3D_FEATURE_LEVEL_11_0) {
        Msg("~ [GRASS GPU] needs DirectX 11 ( feature level 11_0 ): the grass is drawn the old way");
        return;
    }
    // Edited by Ivan Danko, 2026-12-08: design G2 - + deffer_grass_gpu.ps and grass_gpu_io.h ( the packed values )
    // Змінено (Ivan Danko, 2026-12-08): проєкт G2 - + deffer_grass_gpu.ps і grass_gpu_io.h ( упаковані значення )
    static const char* const files[] = {"grass_gpu_slots.cs", "grass_gpu_blades.cs", "grass_gpu_args.cs",
                                        "grass_gpu_hiz0.cs", "grass_gpu_hizn.cs", "deffer_grass_gpu.vs",
                                        "deffer_detail_w_flat_gpu.vs", "deffer_detail_s_flat_gpu.vs",
                                        "deffer_grass_gpu.ps", "grass_gpu_io.h"};
    for (const char* f : files) {
        string_path p;
        strconcat(sizeof(p), p, ::Render->getShaderPath(), f);
        if (!FS.exist("$game_shaders$", p)) {
            Msg("! [GRASS GPU] the shader file '%s' is missing: the grass is drawn the old way", p);
            return;
        }
    }
    m_gpu = xr_new<grass_gpu>();
    if (!m_gpu->init(*this)) {
        xr_delete(m_gpu);
        return;
    }
    Msg("* [GRASS GPU] ready: %u grass types, video memory limit %u MB", m_gpu->obj_count,
        u32(m_gpu->vram_cap >> 20));
    // Written by Ivan Danko, 2026-12-07: how the grass shadow is drawn ( the test reads this line )
    // Створено (Ivan Danko, 2026-12-07): чим малюється тінь трави ( тест читає цей рядок )
    Msg("* [GRASS GPU] grass shadow: %s", m_gpu->shadow_twins.empty() ? "the grass shader ( no shadow twins )"
                                                                     : "the shadow twins ( the shape of a blade only )");
}

// Unload(): before hw_Unload / Unload(): перед hw_Unload
void CDetailManager::gpu_Unload() {
    std::lock_guard<std::recursive_mutex> lock(MT);
    if (m_gpu)
        xr_delete(m_gpu);
    m_gpu_mode = false;
    m_gpu_pass = false;
    m_gpu_consumed_frame = 0;
}

// DetailManager_CACHE.cpp ( under MT ): a slot was tasked again or unpacked / комірку знову взято в роботу чи розпаковано
void CDetailManager::gpu_MarkSlot(Slot* S) {
    if (!m_gpu || !m_gpu->ok || !m_gpu_mode || m_gpu->all_dirty || !S)
        return;
    const ptrdiff_t idx = S - cache_pool;
    if (idx < 0 || idx >= ptrdiff_t(kSlots))
        return;
    if (!m_gpu->marked[size_t(idx)]) {
        m_gpu->marked[size_t(idx)] = 1;
        m_gpu->dirty.push_back(u32(idx));
    }
}

// MT_CALC ( under MT ): the GPU way while "r__grass_gpu 1" and the GPU side is ready. A change works every slot out
// again ( the old way ) or lays every slot out again ( the GPU way ); the old lists are emptied.
// MT_CALC ( під MT ): шлях GPU, поки "r__grass_gpu 1" і частина на GPU готова. Зміна заново рахує кожну комірку
// ( старий шлях ) або заново розкладає кожну комірку ( шлях GPU ); старі списки спорожнюються.
void CDetailManager::gpu_Mode() {
    // Written by Ivan Danko, 2026-12-10: over the limit ( gpu_Cull ): every kRetryMs, while "r__grass_gpu 1", the grass
    // of the cache is measured again ( fits ); when it fits, the GPU way comes back ( below: the next upload lays every
    // slot out again )
    // Написано (Ivan Danko, 2026-12-10): понад межу ( gpu_Cull ): кожні kRetryMs, поки "r__grass_gpu 1", трава кешу
    // міряється знову ( fits ); коли вона вміщується, шлях GPU повертається ( нижче: наступне завантаження розкладає
    // кожну комірку заново )
    if (ps_r__grass_gpu && m_gpu && m_gpu->over && s32(Device.dwTimeContinual - m_gpu->retry_at) >= 0) {
        if (m_gpu->fits(*this)) {
            m_gpu->over = false;
            m_gpu->ok = true;
            Msg("* [GRASS GPU] the grass fits into the video memory limit ( %u MB ) again: back to the GPU",
                u32(m_gpu->vram_cap >> 20));
        } else
            m_gpu->retry_at = Device.dwTimeContinual + kRetryMs;
    }
    const bool want = ps_r__grass_gpu && m_gpu && m_gpu->ok;
    if (want == m_gpu_mode)
        return;
    m_gpu_mode = want;
    for (Slot& slot : cache_pool)
        slot.frame = 0;
    for (u32 v = 0; v < 3; ++v)
        for (auto& vis : m_visibles[v])
            vis.clear();
    if (want)
        m_gpu->all_dirty = true;
    Msg(want ? "* [GRASS GPU] the grass is drawn on the GPU" : "* [GRASS GPU] the grass is drawn the old way");
}

// hw_Render: the compute passes of this pass. False = nothing to draw ( or the GPU side failed: the old way from the
// next frame on ).
// hw_Render: обчислювальні проходи цього проходу. False = нічого малювати ( або частина на GPU відмовила: старий шлях з
// наступного кадру ).
bool CDetailManager::gpu_Cull() {
    if (!m_gpu || !m_gpu->ok)
        return false;
    grass_gpu& G = *m_gpu;
    const u32 frame = Device.dwFrame;
    // no calculation this frame ( MT_CALC ), or a pass used the grass up ( below ): nothing, as the old empty lists
    // немає розрахунку в цьому кадрі ( MT_CALC ) або прохід використав траву ( нижче ): нічого, як старі порожні списки
    if (m_frame_calc.load(std::memory_order_acquire) != frame || m_gpu_consumed_frame == frame)
        return false;
    {
        std::lock_guard<std::recursive_mutex> lock(MT);
        if (G.upload_frame != frame) {
            G.upload_frame = frame;
            if (!G.upload(*this)) {
                G.ok = false;
                Msg("! [GRASS GPU] the grass does not fit into the video memory limit ( %u MB ): the grass is drawn "
                    "the old way",
                    u32(G.vram_cap >> 20));
                // Written by Ivan Danko, 2026-12-10: its buffers go ( their video memory back to the textures ), and
                // gpu_Mode tries again every kRetryMs ( was: the old way until the next level load )
                // Написано (Ivan Danko, 2026-12-10): її буфери ідуть ( їхня відеопам'ять - назад текстурам ), і
                // gpu_Mode пробує знову кожні kRetryMs ( було: старий шлях до наступного завантаження рівня )
                G.drop();
                G.over = true;
                G.retry_at = Device.dwTimeContinual + kRetryMs;
                Msg("* [GRASS GPU] its video memory is freed: a new try every %u s", kRetryMs / 1000);
                return false;
            }
        }
    }

    const bool lens = !!Device.scopeLensPass;
    const bool smap = RImplementation.PHASE_SMAP == RImplementation.phase;
    const bool lamp = fade_distance <= -1;

    // the grass radius and the far grass thinning, as UpdateVisibleM ( DetailManager.cpp )
    // радіус трави й проріджування далекої трави, як UpdateVisibleM ( DetailManager.cpp )
    float radius = ssfx_session_enable ? ps_r__Detail_radius : 2 * 24 - 0.5f;
    clamp(radius, 8.0f, dm_fade);
    const float fade_limit = radius * radius;
    const u32 far_lens_frame = m_far_lens_frame.load(std::memory_order_relaxed);
    const bool far_lens = far_lens_frame && frame - far_lens_frame <= 2;
    const bool far_on = !far_lens && ps_r__detail_far_density < 1.f && ps_r__detail_far_start < radius;

    // The old clean-up ( the end of hw_Render_dump ): such a pass empties the lists, so the later passes of the frame
    // draw nothing. The 3D scope lens never does.
    // Старе очищення ( кінець hw_Render_dump ): такий прохід спорожнює списки, тож пізніші проходи кадру нічого не
    // малюють. Лінза 3D-прицілу - ніколи.
    if (!lens) {
        bool consume = false;
        if (!ssfx_session_enable)
            consume = true;
        else if (ps_ssfx_grass_shadows.x <= 0) {
            // Edited by Ivan Danko, 2026-12-07: with SSS the check box r__enable_grass_shadow decides, r2_sun_details no
            // longer counts - the rule of the old clean-up ( dx10DetailManager_VS.cpp ): while the sun is on the main
            // view keeps the blades and the shadow pass that drew them ends them for this frame
            // Змінено (Ivan Danko, 2026-12-07): з SSS вирішує галочка r__enable_grass_shadow, r2_sun_details більше не
            // враховується - правило старого очищення ( dx10DetailManager_VS.cpp ): поки сонце є, основний вид лишає
            // травинки, а прохід тіні, що їх намалював, завершує їх для цього кадру
            const bool normal = RImplementation.PHASE_NORMAL == RImplementation.phase;
            consume = !psDeviceFlags2.test(rsGrassShadow) || smap || (normal && !RImplementation.is_sun());
        }
        if (consume)
            m_gpu_consumed_frame = frame;
    }

    // A shadow pass with SSS shrinks a blade to nothing 14.1 m from a lamp or past fade_distance + 200 of distance
    // squared from the camera ( hw_Render_dump ): only the grass types near enough are drawn.
    // Прохід тіні з SSS зменшує травинку до нуля за 14,1 м від лампи або далі за fade_distance + 200 квадрата
    // відстані від камери ( hw_Render_dump ): малюються лише типи трави, що досить близько.
    u64 mask = G.mask_all;
    if (smap && ssfx_session_enable && (lamp || fade_distance < 99999.f)) {
        const float reach = lamp ? 14.15f + 4.f : std::sqrt(std::max(fade_distance + 200.f, 0.f)) + 4.f;
        if (reach <= 40.f) {
            const Fvector& c = lamp ? light_position : Device.vCameraPosition_saved;
            mask &= G.mask_near(*this, c.x, c.z, reach);
        }
    }
    G.pass_mask = mask;
    if (!mask)
        return false;

    memset(G.cb, 0, sizeof(G.cb));
    u32 flags = 0;
    if (ssfx_session_enable)
        flags |= GGF_SSS;
    if (psDeviceFlags2.test(rsNoScale))
        flags |= GGF_NOSCALE;
    if (far_on)
        flags |= GGF_FAR;
    if (lamp)
        flags |= GGF_LAMP;
    if (!smap) {
        flags |= GGF_STATE;
        if (!lens) {
            flags |= GGF_MAIN;
            if (G.hiz_prepare())
                flags |= GGF_HIZ;
        }
    } else if (!lens)
        flags |= GGF_NEED_MAIN;
    const u32 kind = lens ? 3 : (smap ? (lamp ? 2 : 1) : 0);
    // Written by Ivan Danko, 2026-12-08: the kind of this pass for the marks of gpu_Dump. In a shadow pass a GPU sub-part
    // ends here first: the pass's work before its grass ( the other objects' shadows ), so the grass marks below hold
    // the grass only.
    // Створено (Ivan Danko, 2026-12-08): вид цього проходу для міток gpu_Dump. У тіньовому проході тут спершу
    // закінчується підчастина GPU: робота проходу до його трави ( тіні інших об'єктів ), тож мітки трави нижче містять
    // лише траву.
    G.pass_kind = kind;
    if (kind == 1 || kind == 2)
        r4_gpu_sub_mark(kind == 1 ? "sun shadows, not grass" : "lamp shadows, not grass");

    float(*c)[4] = G.cb;
    const Fvector& eye = Device.vCameraPosition_saved;
    c[0][0] = eye.x;
    c[0][1] = eye.y;
    c[0][2] = eye.z;
    c[0][3] = fade_limit;
    c[1][0] = fade_limit - 1.f;
    c[1][1] = r_ssaDISCARD;
    c[1][2] = 16.f * r_ssaDISCARD;
    c[1][3] = ps_r__Detail_height;
    c[2][0] = ps_r__detail_far_start;
    c[2][1] = far_on ? 1.f / (radius - ps_r__detail_far_start) : 0.f;
    c[2][2] = ps_r__detail_far_density;
    c[2][3] = ps_r__detail_far_comp;
    c[3][0] = u2f(flags);
    c[3][1] = u2f(frame);
    c[3][2] = u2f(kSlots);
    c[3][3] = u2f(kind);
    const float height = ssfx_session_enable ? std::max(ps_r__Detail_height, 1.f) : 1.f;
    c[4][0] = fade_distance;
    c[4][1] = Device.fTimeDelta;
    c[4][2] = 2.f * G.blade_reach * height;
    c[4][3] = u2f((flags & GGF_HIZ) ? G.levels : 0);
    c[5][0] = light_position.x;
    c[5][1] = light_position.y;
    c[5][2] = light_position.z;
    c[6][0] = u2f(u32(mask));
    c[6][1] = u2f(u32(mask >> 32));
    G.planes(7, 5, Device.mFullTransform_saved, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    const Fmatrix& vp = RCache.xforms.m_vp;
    G.planes(12, 4, vp, FRUSTUM_P_LRTB);
    for (u32 k = 0; k < 4; ++k) {
        c[16 + k][0] = vp.m[0][k];
        c[16 + k][1] = vp.m[1][k];
        c[16 + k][2] = vp.m[2][k];
        c[16 + k][3] = vp.m[3][k];
    }
    // Written by Ivan Danko, 2026-12-08: design G1 - the benders for grass_gpu_blades.cs: a slot no bender reaches
    // marks its instances ( bit 31 of the slot word ), and deffer_grass_gpu.vs skips both bender loops for them. The
    // table holds what gpu_Dump uploads as benders_pos / benders_prevpos: x, z and the radius the shader takes ( w <= 0
    // -> benders_setup.x ) + 0.001 ( as the shader divides ) + 0.05 ( against the rounding of the division ). gg[34]:
    // the count, the vertex reach x the grass height, the grass align shift ( 0.5 x |grass_align| x 1.5 for the
    // terrain normal ) and the wind shift ( screenspace_wind.h: ( 1.4143 x turbulence + push ) x speed, x 1.25 )
    // + 0.05.
    // Створено (Ivan Danko, 2026-12-08): проєкт G1 - згиначі для grass_gpu_blades.cs: комірка, до якої не дістає
    // жоден згинач, позначає свої екземпляри ( біт 31 слова комірки ), і deffer_grass_gpu.vs пропускає для них обидва
    // цикли згиначів. Таблиця містить те, що gpu_Dump вивантажує як benders_pos / benders_prevpos: x, z і радіус,
    // який бере шейдер ( w <= 0 -> benders_setup.x ) + 0.001 ( як ділить шейдер ) + 0.05 ( проти округлення
    // ділення ). gg[34]: кількість, досяжність вершини x висота трави, зсув вирівнювання трави ( 0.5 x |grass_align|
    // x 1.5 на нормаль ґрунту ) і зсув вітру ( screenspace_wind.h: ( 1.4143 x турбулентність + поштовх ) x
    // швидкість, x 1.25 ) + 0.05.
    {
        const IGame_Persistent::grass_data& GD = g_pGamePersistent->grass_shader_data;
        const int qty = ps_ssfx_grass_interactive.y > 0 ? std::min(16, int(ps_ssfx_grass_interactive.y) + 1) : 0;
        const float setup_r = ps_ssfx_int_grass_params_1.x;
        const auto bend_r = [setup_r](float w) { return (w <= 0.f ? setup_r : w) + 0.001f + 0.05f; };
        const int align = ps_ssfx_terrain_grass_align;
        const float speed = std::max(1.f, std::abs(ps_ssfx_wind_trees.w));
        c[34][0] = u2f(u32(qty));
        c[34][1] = G.vertex_reach * height;
        c[34][2] = 0.75f * float(align < 0 ? -align : align);
        c[34][3] = 1.25f * (1.4143f * std::abs(ps_ssfx_wind_grass.y) + std::abs(ps_ssfx_wind_grass.z)) * speed + 0.05f;
        for (int b = 0; b < qty; ++b) {
            Fvector cur = {0.f, 0.f, 0.f};
            float cur_w = 0.f;
            if (b > 0) {
                cur = GD.pos[b];
                cur_w = GD.radius_curr[b];
            } else if (ps_ssfx_grass_interactive.x > 0) {
                cur = Device.vCameraPosition;
                cur_w = -1.f;
            }
            c[35 + b][0] = cur.x;
            c[35 + b][1] = cur.z;
            c[35 + b][2] = bend_r(cur_w);
            c[51 + b][0] = GD.prev_pos[b].x;
            c[51 + b][1] = GD.prev_pos[b].z;
            c[51 + b][2] = bend_r(GD.prev_pos[b].w);
        }
    }
    G.compute((flags & GGF_HIZ) != 0);
    // Written by Ivan Danko, 2026-12-08: a GPU sub-part ends here: the culling compute passes of this pass ( the slots,
    // the blades, the draw arguments )
    // Створено (Ivan Danko, 2026-12-08): тут закінчується підчастина GPU: обчислювальні проходи відсікання цього проходу
    // ( слоти, травинки, аргументи малювання )
    r4_gpu_sub_mark(kind == 0 ? "grass cull" : (kind == 1 ? "grass cull, sun" : "grass cull, lamps"));
    return true;
}

// hw_Render_dump on the GPU way: the constants of the old draw, then one indirect draw a pass of each grass type of
// this variant that has blades ( the GPU wrote the count, grass_gpu_args.cs ).
// hw_Render_dump на шляху GPU: константи старого малювання, далі один непрямий виклик на прохід кожного типу трави
// цього варіанта, що має травинки ( кількість записав GPU, grass_gpu_args.cs ).
void CDetailManager::gpu_Dump(const Fvector4& consts, const Fvector4& wave, const Fvector4& wind,
                              const Fvector4& prev_wave, const Fvector4& prev_wind, u32 var_id, u32 lod_id) {
    grass_gpu& G = *m_gpu;
    static shared_str strConsts("consts");
    static shared_str strWave("wave");
    static shared_str strDir2D("dir2D");
    static shared_str strXForm("xform");
    static shared_str strWavePrev("wave_prev");
    static shared_str strDir2DPrev("dir2D_prev");
    static shared_str strGrassAlign("grass_align");
    static shared_str strPrevPos("benders_prevpos");
    static shared_str strPos("benders_pos");
    static shared_str strGrassSetup("benders_setup");
    static shared_str strGpuDraw("grass_gpu_draw");

    // the benders, as hw_Render_dump / ті, що пригинають траву, як hw_Render_dump
    IGame_Persistent::grass_data& GData = g_pGamePersistent->grass_shader_data;
    Fvector4 player_pos = {0, 0, 0, 0};
    const int BendersQty = std::min(16, int(ps_ssfx_grass_interactive.y) + 1);
    if (ps_ssfx_grass_interactive.x > 0)
        player_pos.set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, -1);

    Device.Statistic->RenderDUMP_DT_Count = 0;

    ID3D11ShaderResourceView* srv[5] = {G.s_blades, G.s_inst, G.s_bases, G.s_records, G.s_alpha};
    HW.pContext->VSSetShaderResources(100, 5, srv);
    // Written by Ivan Danko, 2026-12-07: a shadow pass ( the sun cascades, the lamps ) draws with the shadow twins - the
    // shape of a blade only, no colour - when there are any; every other pass with the twins
    // Створено (Ivan Danko, 2026-12-07): прохід тіні ( каскади сонця, лампи ) малює тіньовими двійниками - лише форма
    // травинки, без кольору - коли вони є; будь-який інший прохід - двійниками
    const bool shadow_pass = RImplementation.PHASE_SMAP == RImplementation.phase && !G.shadow_twins.empty();
    // Edited by Ivan Danko, 2026-12-08: "r__grass_gpu_probe 1" ( a measurement, xrRender_console.cpp ) draws the main
    // view with the shadow twins too: the depth and the alpha test only ( the cost of a depth pre-pass )
    // Змінено (Ivan Danko, 2026-12-08): "r__grass_gpu_probe 1" ( замір, xrRender_console.cpp ) малює основний вид теж
    // тіньовими двійниками: лише глибина й альфа-тест ( ціна попереднього проходу глибини )
    const bool probe_depth = G.pass_kind == 0 && ps_r__grass_gpu_probe == 1 && !G.shadow_twins.empty();
    const xr_vector<ref_shader>& shaders = (shadow_pass || probe_depth) ? G.shadow_twins : G.twins;
    // Written by Ivan Danko, 2026-12-08: the pipeline statistics of the main view's draws ( "cpu_frame_stats 1" )
    // Створено (Ivan Danko, 2026-12-08): статистика конвеєра для малювання основного виду ( "cpu_frame_stats 1" )
    const bool pipe = G.pass_kind == 0 && G.pipe_begin();
    // Written by Ivan Danko, 2026-12-08: "r__grass_gpu_probe 2" ( a measurement, xrRender_console.cpp ): the main
    // view's draws get a scissor of 1 x 1 pixel, set as the UI sets one ( dxUIRender::SetScissor ) - the work of the
    // geometry without the pixels
    // Створено (Ivan Danko, 2026-12-08): "r__grass_gpu_probe 2" ( замір, xrRender_console.cpp ): малювання основного
    // виду отримує ножиці 1 x 1 піксель, поставлені так, як їх ставить інтерфейс ( dxUIRender::SetScissor ) - робота
    // геометрії без пікселів
    const bool probe_geometry = G.pass_kind == 0 && ps_r__grass_gpu_probe == 2;
    // Written by Ivan Danko, 2026-12-08: "r__grass_gpu_probe 3" ( a measurement, xrRender_console.cpp ): the main
    // view's draws without the depth test ( RCache.set_Z after each set_Element below, back after the draws ) - every
    // fragment runs the pixel shader: the full coverage of the grass
    // Створено (Ivan Danko, 2026-12-08): "r__grass_gpu_probe 3" ( замір, xrRender_console.cpp ): малювання основного
    // виду без тесту глибини ( RCache.set_Z після кожного set_Element нижче, назад після малювання ) - кожен фрагмент
    // запускає піксельний шейдер: повне покриття трави
    const bool probe_cover = G.pass_kind == 0 && ps_r__grass_gpu_probe == 3;
    if (probe_geometry) {
        Irect one;
        one.set(0, 0, 1, 1);
        RCache.set_Scissor(&one);
        StateManager.OverrideScissoring(true, TRUE);
    }
    for (u32 O = 0; O < G.obj_count; ++O) {
        if (!((G.pass_mask >> O) & 1))
            continue;
        const u32 L = var_id * kObjects + O;
        if (G.bases[L + 1] == G.bases[L])
            continue;
        // Edited by Ivan Danko, 2026-12-07: shaders ( above ) instead of G.twins
        // Змінено (Ivan Danko, 2026-12-07): shaders ( вище ) замість G.twins
        if (!shaders[O] || !shaders[O]->E[lod_id])
            continue;
        for (u32 iPass = 0; iPass < shaders[O]->E[lod_id]->passes.size(); ++iPass) {
            RCache.set_Element(shaders[O]->E[lod_id], iPass);
            RImplementation.apply_lmaterial();
            // Written by Ivan Danko, 2026-12-08: "r__grass_gpu_probe 3" - this draw without the depth test
            // Створено (Ivan Danko, 2026-12-08): "r__grass_gpu_probe 3" - це малювання без тесту глибини
            if (probe_cover)
                RCache.set_Z(FALSE);

            RCache.set_c(strConsts, consts);
            RCache.set_c(strWave, wave);
            RCache.set_c(strDir2D, wind);
            RCache.set_c(strXForm, Device.mFullTransform);
            RCache.set_c(strWavePrev, prev_wave);
            RCache.set_c(strDir2DPrev, prev_wind);
            RCache.set_c(strGrassAlign, ps_ssfx_terrain_grass_align);

            if (ps_ssfx_grass_interactive.y > 0) {
                RCache.set_c(strGrassSetup, ps_ssfx_int_grass_params_1);

                Fvector4* c_grass;
                {
                    void* GrassData;
                    RCache.get_ConstantDirect(strPos, BendersQty * sizeof(Fvector4) * 2, &GrassData, 0, 0);
                    c_grass = (Fvector4*)GrassData;
                }
                if (c_grass) {
                    c_grass[0].set(player_pos);
                    c_grass[16].set(0.0f, -99.0f, 0.0f, 1.0f);
                    for (int Bend = 1; Bend < BendersQty; Bend++) {
                        c_grass[Bend].set(GData.pos[Bend].x, GData.pos[Bend].y, GData.pos[Bend].z,
                                          GData.radius_curr[Bend]);
                        c_grass[Bend + 16].set(GData.dir[Bend].x, GData.dir[Bend].y, GData.dir[Bend].z,
                                               GData.str[Bend]);
                    }
                }

                Fvector4* c_prev_grass;
                {
                    void* prev_GrassData;
                    RCache.get_ConstantDirect(strPrevPos, BendersQty * sizeof(Fvector4) * 2, &prev_GrassData, 0, 0);
                    c_prev_grass = (Fvector4*)prev_GrassData;
                }
                if (c_prev_grass) {
                    for (int Bend = 0; Bend < BendersQty; Bend++) {
                        c_prev_grass[Bend].set(GData.prev_pos[Bend]);
                        c_prev_grass[Bend + 16].set(GData.prev_dir[Bend]);
                    }
                }
            }

            RCache.set_c(strGpuDraw, float(L), 0.f, 0.f, 0.f);
            RCache.RenderIndirect(G.b_args, L * kArgs);
            m_mt_draws++;
        }
    }
    ID3D11ShaderResourceView* none[5] = {};
    HW.pContext->VSSetShaderResources(100, 5, none);
    // Written by Ivan Danko, 2026-12-08: the scissor of "r__grass_gpu_probe 2" goes away
    // Створено (Ivan Danko, 2026-12-08): ножиці "r__grass_gpu_probe 2" знімаються
    if (probe_geometry) {
        RCache.set_Scissor(nullptr);
        StateManager.OverrideScissoring(false, TRUE);
    }
    // Written by Ivan Danko, 2026-12-08: the depth test of "r__grass_gpu_probe 3" comes back ( the element's own state
    // has it on: the same description = the same state object )
    // Створено (Ivan Danko, 2026-12-08): тест глибини "r__grass_gpu_probe 3" повертається ( власний стан елемента має
    // його ввімкненим: той самий опис = той самий об'єкт стану )
    if (probe_cover)
        RCache.set_Z(TRUE);
    // Written by Ivan Danko, 2026-12-08: the query ends; a GPU sub-part ends here: these draws ( var_id 0 = the still
    // grass, 1 / 2 = the waving grass of wave 1 / 2, hw_Render )
    // Створено (Ivan Danko, 2026-12-08): запит закінчується; тут закінчується підчастина GPU: це малювання ( var_id 0 =
    // нерухома трава, 1 / 2 = трава, що гойдається, хвиля 1 / 2, hw_Render )
    if (pipe)
        G.pipe_end();
    static const char* const draw_label[3] = {"grass draws, still", "grass draws, wave 1", "grass draws, wave 2"};
    r4_gpu_sub_mark(G.pass_kind == 0 ? draw_label[var_id < 3 ? var_id : 0]
                                     : (G.pass_kind == 1 ? "grass draws, sun" : "grass draws, lamps"));
}

// details_clear ( the end of the frame ): "cpu_frame_stats 1" gets the blades the passes drew a few frames ago ( read
// back without waiting ), and the counts start again
// details_clear ( кінець кадру ): "cpu_frame_stats 1" отримує травинки, які проходи намалювали кілька кадрів тому
// ( читаються без очікування ), і лічильники починаються знову
void CDetailManager::gpu_FrameEnd() {
    if (!m_gpu || !m_gpu->ok)
        return;
    grass_gpu& G = *m_gpu;
    if (!m_gpu_mode) {
        for (u32 r = 0; r < kRing; ++r)
            G.ring_full[r] = false;
        return;
    }
    ID3D11DeviceContext* c = HW.pContext;
    if (ps_cpu_frame_stats) {
        const u32 r = G.ring_at % kRing;
        bool free_copy = true;
        if (G.ring_full[r]) {
            D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(c->Map(G.ring[r], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
                u32 n[4];
                memcpy(n, m.pData, sizeof(n));
                c->Unmap(G.ring[r], 0);
                G.ring_full[r] = false;
                u32 total = 0;
                for (u32 k = 0; k < 4; ++k) {
                    if (n[k])
                        frame_part_add_n(FP_GRASS_MAIN + k, 0, n[k]);
                    total += n[k];
                }
                if (total)
                    frame_part_add_n(FP_GRASS_PREP, 0, total);
            } else
                free_copy = false; // still in use: the next frame / ще використовується: наступний кадр
        }
        if (free_copy) {
            c->CopyResource(G.ring[r], G.b_stats);
            G.ring_full[r] = true;
            ++G.ring_at;
        }
    }
    const UINT zeros[4] = {0, 0, 0, 0};
    c->ClearUnorderedAccessViewUint(G.u_stats, zeros);
    // Written by Ivan Danko, 2026-12-08: the pipeline statistics of the main view's draws
    // Створено (Ivan Danko, 2026-12-08): статистика конвеєра для малювання основного виду
    G.pipe_frame_end();
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( r4_occ_ruler.h ): the visuals of the main view's
// deferred search ( a frame ) and the window's counts
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( r4_occ_ruler.h ): візуали відкладеного пошуку
// головного виду ( за кадр ) і лічильники вікна
bool r4_occ_collect = false;

namespace {
constexpr u32 kOccMax = 8192; // the visuals a frame at most ( grass_gpu::kOccBytes ) / візуалів за кадр щонайбільше
struct r4_occ_item {
    float mn[3];
    u32 tris;
    float mx[3];
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( r4_occ_fine_ruler.cpp, "r__occ_ruler 2" ): + 4 = hidden by HOM's
    // buffer now, 8 = by the buffer (a), 16 = by the buffer (a)+(b), 32 = tested by them
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( r4_occ_fine_ruler.cpp, "r__occ_ruler 2" ): + 4 = схований буфером
    // HOM зараз, 8 = буфером (a), 16 = буфером (a)+(b), 32 = ними перевірено
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c ( r4_occ_fine_flags ): + 64 = beyond the far
    // plane, 128 = off the screen ( not tested by the buffers )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c ( r4_occ_fine_flags ): + 64 = за дальньою
    // площиною, 128 = поза екраном ( буфери не перевіряють )
    u32 flags; // 1 = dynamic, 2 = HOM tested this frame, 0x80000000 = the padding / 0x80000000 = доповнення
};
xr_vector<r4_occ_item> r4_occ_list;
bool r4_occ_pending = false; // the list waits for its dispatch / список чекає на свій запуск
u32 r4_occ_over_frame = 0;
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: 24 counts ( occ_ruler.cs ), were 8
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: 24 лічильники ( occ_ruler.cs ), було 8
u64 r4_occ_win[24] = {};
u32 r4_occ_win_frames = 0, r4_occ_win_read = 0, r4_occ_win_nohiz = 0, r4_occ_win_late = 0, r4_occ_win_noshader = 0,
    r4_occ_win_over = 0;
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b ( r4_occ_ruler.h ): the visual of each item ( read in
// its frame only ), the eye of the list, the hidden visuals of each ring copy, the false ones of the 5 s window
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b ( r4_occ_ruler.h ): візуал кожного елемента
// ( читається лише у своєму кадрі ), око списку, сховані візуали кожної копії кільця, хибні у вікні 5 с
xr_vector<dxRender_Visual*> r4_occ_vis; // = r4_occ_list without the padding / = r4_occ_list без доповнення
Fvector r4_occ_eye = {0.f, 0.f, 0.f};   // Device.vCameraPosition at r4_occ_end / у r4_occ_end
struct r4_occ_hid {
    uintptr_t key; // the visual's address: a key, never read later / адреса візуала: ключ, пізніше не читається
    u32 index;     // its item / його елемент
    u32 flags;     // its r4_occ_item::flags / його прапорці
    u32 tris;
    u32 type;      // dxRender_Visual::Type ( xrEngine\Fmesh.h MT_* )
    float mn[3], mx[3];
    float dist;    // the eye to the box's nearest point, m / від ока до найближчої точки рамки, м
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: the eye of its frame ( r4_occ_eye )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: око його кадру ( r4_occ_eye )
    float eye[3];
    char tex[64];  // its first texture / його перша текстура
};
xr_vector<r4_occ_hid> r4_occ_hids[kRing]; // = grass_gpu::b_occ_read[ kRing ]
struct r4_occ_false {
    uintptr_t key;
    char tex[64];
    u32 type, tris, flags; // flags: of all its false frames ( OR ) / усіх його хибних кадрів ( АБО )
    float mn[3], mx[3];    // the last box / остання рамка
    float dmin, dmax;      // the eye to the box, m / від ока до рамки, м
    u32 n[3];              // its false frames: HOM now / (a) / (a)+(b) / його хибні кадри
    u32 verdict;           // its frame with the most texels shown / його кадр із найбільше показаних текселів
    u32 cover;             // flags bits 8..22 of its last frame hidden by (a)+(b) only / біти 8..22 прапорців
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: its false frames with texels farther than
    // the box inside its rectangle ( not on its edge; occ_exact bits 20..31 ), the eye of its last false frame
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: його хибні кадри з текселями, далі за
    // рамку, всередині її прямокутника ( не на краю; біти 20..31 occ_exact ), око його останнього хибного кадру
    u32 n_in;
    float eye[3];
};
constexpr u32 kFalseMax = 256;  // the false visuals of a window at most / хибних візуалів вікна щонайбільше
xr_vector<r4_occ_false> r4_occ_falses;
u32 r4_occ_false_over = 0;     // the false frames of visuals over kFalseMax / хибні кадри візуалів понад kFalseMax
u32 r4_occ_false_ev[3] = {};   // the false frames: HOM now / (a) / (a)+(b) / хибні кадри
u32 r4_occ_false_ev0[3] = {};  // of them: the box behind the depth ( occ_exact: 0 texels ) / з них: рамка за глибиною
u32 r4_occ_false_code[3] = {}; // no depth read: at the eye / off the screen / too big / глибину не прочитано
// Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: of them: texels farther than the box inside
// its rectangle ( not on its edge: the box may show there )
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: з них: тексели, далі за рамку, всередині її
// прямокутника ( не на його краю: там рамку може бути видно )
u32 r4_occ_false_evin[3] = {};

void r4_occ_put(dxRender_Visual* V, const Fvector& mn, const Fvector& mx, u32 flags) {
    if (r4_occ_list.size() >= kOccMax) {
        ++r4_occ_over_frame;
        return;
    }
    const IRender_Mesh* M = dynamic_cast<const IRender_Mesh*>(V);
    r4_occ_item it;
    it.mn[0] = mn.x;
    it.mn[1] = mn.y;
    it.mn[2] = mn.z;
    it.tris = M ? M->dwPrimitives : 0;
    it.mx[0] = mx.x;
    it.mx[1] = mx.y;
    it.mx[2] = mx.z;
    it.flags = flags;
    r4_occ_list.push_back(it);
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: its visual ( r4_occ_keep )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: його візуал ( r4_occ_keep )
    r4_occ_vis.push_back(V);
}
} // namespace

void r4_occ_begin() {
    if (r4_occ_pending)
        ++r4_occ_win_nohiz; // the last list found no Hi-Z ( no grass pass with it ) / останній список не мав Hi-Z
    r4_occ_pending = false;
    r4_occ_list.clear();
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: + the visuals
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: + візуали
    r4_occ_vis.clear();
    r4_occ_over_frame = 0;
    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: "r__occ_ruler 2" notes the visuals too ( was == 1 )
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: "r__occ_ruler 2" теж записує візуали ( було == 1 )
    r4_occ_collect = ps_r__occ_ruler >= 1 && ps_cpu_frame_stats && !Device.scopeLensPass;
}

void r4_occ_end() {
    if (!r4_occ_collect)
        return;
    r4_occ_collect = false;
    r4_occ_pending = true;
    ++r4_occ_win_frames;
    r4_occ_win_over += r4_occ_over_frame;
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the eye of this list ( r4_occ_keep )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: око цього списку ( r4_occ_keep )
    r4_occ_eye = Device.vCameraPosition;
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( r4_occ_fine_ruler.cpp ): the verdicts of the CPU buffers on
    // each noted visual ( flags 4 / 8 / 16 / 32 ), when this frame's buffers are ready
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( r4_occ_fine_ruler.cpp ): вердикти буферів CPU щодо кожного
    // записаного візуала ( прапорці 4 / 8 / 16 / 32 ), коли буфери цього кадру готові
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + the triangles ( a box out of the view is
    // counted with them )
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + трикутники ( рамка поза видом лічиться з
    // ними )
    if (ps_r__occ_ruler == 2 && r4_occ_fine_ready())
        for (r4_occ_item& it : r4_occ_list)
            it.flags |= r4_occ_fine_flags(it.mn, it.mx, it.tris);
}

void r4_occ_static(dxRender_Visual* V) {
    r4_occ_put(V, V->vis.box.min, V->vis.box.max, V->vis.hom_tested == Device.dwFrame ? 2u : 0u);
}

void r4_occ_dynamic(dxRender_Visual* V, const Fvector& center, const Fmatrix* xf) {
    // a dynamic visual: the box around its sphere, grown for the animation ( x 1.25 + 0.25 m, as ruler 4-0 )
    // динамічний візуал: рамка навколо його сфери, збільшеної на анімацію ( x 1,25 + 0,25 м, як у замірі 4-0 )
    float s = 1.f;
    if (xf)
        s = std::sqrt(std::max(xf->i.square_magnitude(), std::max(xf->j.square_magnitude(), xf->k.square_magnitude())));
    const float r = V->vis.sphere.R * s * 1.25f + 0.25f;
    Fvector mn, mx;
    mn.set(center.x - r, center.y - r, center.z - r);
    mx.set(center.x + r, center.y + r, center.z + r);
    r4_occ_put(V, mn, mx, 1u);
}

const void* r4_occ_items(u32& count) {
    count = 0;
    if (!r4_occ_pending)
        return nullptr;
    r4_occ_pending = false;
    if (r4_occ_list.empty())
        return nullptr;
    r4_occ_item pad = {};
    pad.flags = 0x80000000u;
    while (r4_occ_list.size() & 63)
        r4_occ_list.push_back(pad);
    count = u32(r4_occ_list.size());
    return r4_occ_list.data();
}

void r4_occ_result(const u32* counts) {
    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: 24 counts ( were 8 )
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: 24 лічильники ( було 8 )
    for (u32 i = 0; i < 24; ++i)
        r4_occ_win[i] += counts[i];
    ++r4_occ_win_read;
}

void r4_occ_note(u32 what) {
    if (what == 1)
        ++r4_occ_win_late;
    else if (what == 2)
        ++r4_occ_win_noshader;
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b ( r4_occ_ruler.h; "r__occ_ruler 2" ) - occ_dispatch,
// before this frame's list goes into ring copy "slot": the tested visuals a CPU buffer hides ( flags 32 + 4 / 8 / 16 )
// with what the log needs, read now while the visual lives: its address ( a key only ), its type, its box, the eye to
// the box's nearest point, its first texture ( its shader's element 0, pass 0: the first texture whose name does not
// start with "$" = not a render target )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b ( r4_occ_ruler.h; "r__occ_ruler 2" ) -
// occ_dispatch, перед тим, як список цього кадру піде в копію кільця "slot": перевірені візуали, які ховає буфер CPU
// ( прапорці 32 + 4 / 8 / 16 ), з тим, що потрібно журналу, прочитаним зараз, поки візуал живий: його адреса ( лише
// ключ ), його тип, його рамка, відстань від ока до найближчої точки рамки, його перша текстура ( елемент 0 його
// шейдера, прохід 0: перша текстура, чия назва не починається з "$" = не ціль малювання )
void r4_occ_keep(u32 slot) {
    if (slot >= kRing)
        return;
    xr_vector<r4_occ_hid>& out = r4_occ_hids[slot];
    out.clear();
    if (ps_r__occ_ruler != 2)
        return;
    const u32 n = u32(std::min(r4_occ_vis.size(), r4_occ_list.size()));
    for (u32 i = 0; i < n; ++i) {
        const r4_occ_item& it = r4_occ_list[i];
        if ((it.flags & 32u) == 0 || (it.flags & 28u) == 0)
            continue;
        const dxRender_Visual* V = r4_occ_vis[i];
        r4_occ_hid h = {};
        h.key = uintptr_t(V);
        h.index = i;
        h.flags = it.flags;
        h.tris = it.tris;
        h.type = V ? V->Type : 0;
        Fvector d;
        for (int k = 0; k < 3; ++k) {
            h.mn[k] = it.mn[k];
            h.mx[k] = it.mx[k];
            const float e = r4_occ_eye[k];
            d[k] = e < it.mn[k] ? it.mn[k] - e : (e > it.mx[k] ? e - it.mx[k] : 0.f);
        }
        h.dist = d.magnitude();
        // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + the eye
        // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + око
        for (int k = 0; k < 3; ++k)
            h.eye[k] = r4_occ_eye[k];
        Shader* sh = V ? V->shader._get() : nullptr;
        ShaderElement* E = sh ? sh->E[0]._get() : nullptr;
        SPass* P = (E && !E->passes.empty()) ? E->passes[0]._get() : nullptr;
        STextureList* T = P ? P->T._get() : nullptr;
        if (T) {
            for (const auto& tx : *T) {
                const CTexture* c = tx.second._get();
                const char* name = c ? c->cName.c_str() : nullptr;
                if (name && name[0] && name[0] != '$') {
                    strncpy_s(h.tex, sizeof(h.tex), name, _TRUNCATE);
                    break;
                }
            }
        }
        out.push_back(h);
    }
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b ( r4_occ_ruler.h ) - occ_dispatch, the read of ring
// copy "slot" ( its verdicts, 4 bytes a visual after the 24 counts ): a kept visual the depth shows ( verdict 4 set,
// 1 clear ) is false for each CPU buffer that hid it ( flags 4 / 8 / 16 ) -> the window's list, by the visual's address
// ( at most kFalseMax visuals; the rest counted only )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b ( r4_occ_ruler.h ) - occ_dispatch, читання копії
// кільця "slot" ( її вердикти, 4 байти на візуал після 24 лічильників ): збережений візуал, який показує глибина
// ( вердикт 4 є, 1 немає ), хибний для кожного буфера CPU, що його сховав ( прапорці 4 / 8 / 16 ) -> список вікна,
// за адресою візуала ( щонайбільше kFalseMax візуалів; решта лише рахується )
void r4_occ_verdicts(u32 slot, const u32* v) {
    if (slot >= kRing || !v)
        return;
    for (const r4_occ_hid& h : r4_occ_hids[slot]) {
        if (h.index >= kOccMax)
            continue;
        const u32 vd = v[h.index];
        if ((vd & 4u) == 0 || (vd & 1u) != 0)
            continue; // not written / hidden by the depth = caught / не записано / схований глибиною = впіймано
        // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + inner ( occ_exact bits 20..31 )
        // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + inner ( біти 20..31 occ_exact )
        const u32 code = (vd >> 3) & 31u, shown = (vd >> 8) & 0xFFFu, inner = vd >> 20;
        r4_occ_false* F = nullptr;
        for (r4_occ_false& f : r4_occ_falses) {
            if (f.key == h.key) {
                F = &f;
                break;
            }
        }
        if (!F && r4_occ_falses.size() < kFalseMax) {
            r4_occ_false f = {};
            f.key = h.key;
            memcpy(f.tex, h.tex, sizeof(f.tex));
            f.type = h.type;
            f.tris = h.tris;
            f.dmin = f.dmax = h.dist;
            f.verdict = vd;
            r4_occ_falses.push_back(f);
            F = &r4_occ_falses.back();
        }
        for (u32 k = 0; k < 3; ++k) {
            if ((h.flags & (4u << k)) == 0)
                continue;
            ++r4_occ_false_ev[k];
            if (code < 29 && shown == 0)
                ++r4_occ_false_ev0[k];
            // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: texels inside the rectangle
            // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: тексели всередині прямокутника
            if (code < 29 && inner)
                ++r4_occ_false_evin[k];
            if (F)
                ++F->n[k];
        }
        if (code >= 29)
            ++r4_occ_false_code[code - 29];
        if (!F) {
            ++r4_occ_false_over;
            continue;
        }
        F->flags |= h.flags;
        // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + its frames with texels inside, its eye
        // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + кадри з текселями всередині, око
        if (code < 29 && inner)
            ++F->n_in;
        for (u32 k = 0; k < 3; ++k)
            F->eye[k] = h.eye[k];
        F->dmin = std::min(F->dmin, h.dist);
        F->dmax = std::max(F->dmax, h.dist);
        for (u32 k = 0; k < 3; ++k) {
            F->mn[k] = h.mn[k];
            F->mx[k] = h.mx[k];
        }
        if (shown > ((F->verdict >> 8) & 0xFFFu))
            F->verdict = vd;
        if ((h.flags & 24u) == 16u && (h.flags & 0x7FFF00u) != 0)
            F->cover = h.flags & 0x7FFF00u;
    }
}

namespace {
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b - the 5 s lines of the false hides ( r4_occ_print;
// "r__occ_ruler 2" only; the window cleared always ): the totals, then the visuals with the most false frames first
// ( at most 12 lines )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b - рядки хибних сховань кожні 5 с ( r4_occ_print;
// лише "r__occ_ruler 2"; вікно очищується завжди ): підсумки, потім візуали, у яких найбільше хибних кадрів
// ( до 12 рядків )
void r4_occ_false_print(u32 read) {
    if (ps_r__occ_ruler == 2) {
        const u32* e = r4_occ_false_ev;
        const u32* e0 = r4_occ_false_ev0;
        const u32* g = r4_occ_false_code;
        // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + the false frames with texels farther than
        // the box inside its rectangle ( not on its edge ); the label 8d-2c
        // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + хибні кадри з текселями, далі за рамку,
        // всередині її прямокутника ( не на краю ); мітка 8d-2c
        const u32* ei = r4_occ_false_evin;
        Msg("* Occlusion ruler 8d-2c ( stage 5 ): false hides in %u frames read: HOM now %u, (a) %u, (a)+(b) %u | of "
            "them the box fully behind the depth at the exact level ( = the margin of the GPU test, no picture change "
            "): %u / %u / %u | with texels farther than the box inside its rectangle ( not on its edge ): %u / %u / %u "
            "| the GPU test read no depth: at the eye %u, off the screen %u, too big %u | visuals %u, false frames "
            "over the list cap %u",
            read, e[0], e[1], e[2], e0[0], e0[1], e0[2], ei[0], ei[1], ei[2], g[0], g[1], g[2],
            u32(r4_occ_falses.size()), r4_occ_false_over);
        std::sort(r4_occ_falses.begin(), r4_occ_falses.end(), [](const r4_occ_false& a, const r4_occ_false& b) {
            return a.n[0] + a.n[1] + a.n[2] > b.n[0] + b.n[1] + b.n[2];
        });
        const u32 lines = std::min(u32(r4_occ_falses.size()), 12u);
        for (u32 i = 0; i < lines; ++i) {
            const r4_occ_false& f = r4_occ_falses[i];
            // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: inner ( was: total ), a longer text
            // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: inner ( було: total ), довший текст
            const u32 code = (f.verdict >> 3) & 31u, shown = (f.verdict >> 8) & 0xFFFu, inner = f.verdict >> 20;
            string256 depth;
            if (code == 29)
                xr_strcpy(depth, "nothing ( the box reaches the eye )");
            else if (code == 30)
                xr_strcpy(depth, "nothing ( off the screen )");
            else if (code == 31)
                xr_strcpy(depth, "nothing ( too big )");
            else
                xr_sprintf(depth, "%u texels of its rectangle farther than its box, %u of them inside ( not on its "
                           "edge ) ( Hi-Z level %u )", shown, inner, code);
            string128 cover = "";
            const u32 cm = (f.cover >> 8) & 0xFFu, cp = (f.cover >> 16) & 0x7Fu;
            if (cm)
                xr_sprintf(cover, " | (b) cover: %s on %u %% of its cells", r4_occ_fine_mtl(cm - 1), cp);
            // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + the frames with texels inside, the last
            // eye; the label 8d-2c
            // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + кадри з текселями всередині, останнє
            // око; мітка 8d-2c
            Msg("* Occlusion ruler 8d-2c false %u: %s ( type %u%s, triangles %u ) | false frames: HOM now %u, (a) %u, "
                "(a)+(b) %u, with texels inside %u | box %.2f x %.2f x %.2f m at ( %.1f, %.1f, %.1f ), %.1f-%.1f m "
                "from the eye, the last eye ( %.1f, %.1f, %.1f ) | the depth shows %s%s",
                i + 1, f.tex[0] ? f.tex : "?", f.type, (f.flags & 1u) ? ", dynamic" : "", f.tris, f.n[0], f.n[1],
                f.n[2], f.n_in, f.mx[0] - f.mn[0], f.mx[1] - f.mn[1], f.mx[2] - f.mn[2], 0.5f * (f.mn[0] + f.mx[0]),
                0.5f * (f.mn[1] + f.mx[1]), 0.5f * (f.mn[2] + f.mx[2]), f.dmin, f.dmax, f.eye[0], f.eye[1],
                f.eye[2], depth, cover);
        }
    }
    r4_occ_falses.clear();
    r4_occ_false_over = 0;
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + r4_occ_false_evin
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + r4_occ_false_evin
    for (u32 k = 0; k < 3; ++k)
        r4_occ_false_ev[k] = r4_occ_false_ev0[k] = r4_occ_false_code[k] = r4_occ_false_evin[k] = 0;
}
} // namespace

void r4_occ_print(double) {
    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: the 8d-0 line with "r__occ_ruler 2" too ( was == 1 )
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: рядок 8d-0 і з "r__occ_ruler 2" ( було == 1 )
    if (ps_r__occ_ruler >= 1) {
        const double f = r4_occ_win_read ? double(r4_occ_win_read) : 1.0;
        const u64* w = r4_occ_win;
        const double items = double(w[0]), dyn = double(w[7]), hid = double(w[2] + w[3]);
        Msg("* Occlusion ruler ( stage 5, 8d-0 ): main view visuals %.1f a frame ( static %.1f | dynamic %.1f ), hidden "
            "behind this frame's depth %.1f = %.1f %% ( static %.1f | dynamic %.1f ), of the hidden static: HOM tested "
            "this frame %.1f | passed by HOM's delay %.1f | triangles %.0f a frame, hidden %.0f = %.1f %% | frames: "
            "noted %u, read %u, no Hi-Z %u, late %u, no shader %u, visuals over the cap %u",
            items / f, (items - dyn) / f, dyn / f, hid / f, items > 0 ? 100.0 * hid / items : 0.0, w[2] / f, w[3] / f,
            w[4] / f, w[5] / f, w[1] / f, w[6] / f, w[1] ? 100.0 * double(w[6]) / double(w[1]) : 0.0, r4_occ_win_frames,
            r4_occ_win_read, r4_occ_win_nohiz, r4_occ_win_late, r4_occ_win_noshader, r4_occ_win_over);
    }
    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: the 8d-2a lines ( "r__occ_ruler 2" only; r4_occ_fine_ruler.cpp ),
    // then the window's 24 counts cleared ( were 8 )
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: рядки 8d-2a ( лише "r__occ_ruler 2"; r4_occ_fine_ruler.cpp ),
    // потім 24 лічильники вікна очищено ( було 8 )
    r4_occ_fine_print(r4_occ_win, r4_occ_win_read);
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the false hides by name ( the window cleared )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: хибні сховання за назвою ( вікно очищено )
    r4_occ_false_print(r4_occ_win_read);
    for (u32 i = 0; i < 24; ++i)
        r4_occ_win[i] = 0;
    r4_occ_win_frames = r4_occ_win_read = r4_occ_win_nohiz = r4_occ_win_late = r4_occ_win_noshader = 0;
    r4_occ_win_over = 0;
}
