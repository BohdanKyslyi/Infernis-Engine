// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR frame hook-up, see r4_fsr3_frame.h.
// Native AA: FSR works at the output size and replaces the SSS TAA ( phase_combine ). Inputs: the
// colour rt_Generic_0 ( 0-1, after the tonemapping of combine_1 ), a copy of the depth buffer
// HW.pBaseZB ( DX11 cannot read a typed depth buffer in a shader ), the SSS motion vectors
// rt_ssfx_motion_vectors ( current - previous in UV, taken before the shift ). The output is our
// texture with a UAV; it is copied back into rt_Generic_0, so every pass after FSR reads its frame.
// With r__upscaler 0 nothing here runs: the frame is the same as before.
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - підключення FSR до кадру, див.
// r4_fsr3_frame.h. Native AA: FSR працює в розмірі виводу і замінює TAA SSS ( phase_combine ). Вхід:
// колір rt_Generic_0 ( 0-1, після тонмапінгу combine_1 ), копія буфера глибини HW.pBaseZB ( DX11 не
// може читати типізований буфер глибини в шейдері ), вектори руху SSS rt_ssfx_motion_vectors
// ( поточне - попереднє в UV, до зсуву ). Вихід - наша текстура з UAV; вона копіюється назад у
// rt_Generic_0, тож кожен прохід після FSR читає його кадр. З r__upscaler 0 тут ніщо не працює:
// кадр такий самий, як раніше.
#include "stdafx.h"

#include "xrEngine/igame_persistent.h"

#include "r4_fsr3.h"
#include "r4_fsr3_frame.h"

// The FSR settings ( xrRenderCommon\xrRender_console.cpp ).
// Налаштування FSR ( xrRenderCommon\xrRender_console.cpp ).
extern int ps_r__upscaler;
extern float ps_r__fsr_sharpness;
extern int ps_r__fsr_jitter;
extern int ps_r__fsr_lanczos;
extern int ps_r__fsr_debug;
extern float ps_r__fsr_tuning[5];

namespace {
// A camera jump longer than this in one frame ( metres ) is a cut: FSR starts its history again.
// Стрибок камери, довший за цей за один кадр ( метри ), - це склейка: FSR починає історію знову.
const float kCameraCut = 5.0f;

// AMD's 5 tuning values in the order of r4_fsr3::SetTuning ( the keys 0-4 ).
// 5 значень налаштування AMD у порядку r4_fsr3::SetTuning ( ключі 0-4 ).
const int kTuningCount = 5;
const char* const kTuningNames[kTuningCount] = {"r__fsr_velocity_factor", "r__fsr_reactive_scale",
                                                "r__fsr_shading_scale", "r__fsr_accumulation",
                                                "r__fsr_min_disocclusion"};

struct State {
    bool active;      // FSR runs in this frame / FSR працює в цьому кадрі
    bool jitter;      // this frame is shifted / цей кадр зсунуто
    bool jitter_done; // FSR has run: the rest of the frame is not shifted / FSR відпрацював: решта кадру без зсуву
    bool jitter_last; // r__fsr_jitter of the last frame / r__fsr_jitter попереднього кадру
    int jitter_index;
    float jitter_x;   // pixels, FSR's jitterOffset / пікселі, jitterOffset для FSR
    float jitter_y;
    float clip_x;     // the same shift in clip space / той самий зсув у просторі відсікання
    float clip_y;
    unsigned width;   // the session size, 0 = no session / розмір сесії, 0 = сесії немає
    unsigned height;
    int lanczos;      // r__fsr_lanczos of the session / r__fsr_lanczos сесії
    bool checks;      // AMD's checks in the session / перевірки AMD у сесії
    bool refused;     // FSR failed with the values below / FSR зазнав збою зі значеннями нижче
    unsigned refused_width;
    unsigned refused_height;
    int refused_lanczos;
    bool refused_checks;
    bool said_needs_sss; // the "needs SSS" line is in the log / рядок "потрібні SSS" уже в журналі
    bool said_no_input;  // the "no input" line is in the log / рядок "немає входу" уже в журналі
    bool reset;          // the next dispatch starts the history again / наступний запуск починає історію знову
    u32 last_frame;      // Device.dwFrame of the last dispatch / Device.dwFrame останнього запуску
    Fvector last_camera; // the camera position of the last dispatch / позиція камери останнього запуску
    bool tuning_given;   // tuning[] holds what AMD got / tuning[] містить те, що отримав AMD
    float tuning[kTuningCount];
    ID3D11Texture2D* depth;  // a copy of HW.pBaseZB, typeless / копія HW.pBaseZB, без типу
    unsigned depth_view;     // the format FSR reads it with, 0 = the backend picks / формат читання, 0 = вибирає бекенд
    ID3D11Texture2D* output; // FSR's output: the format of rt_Generic_0 + a UAV / вихід FSR: формат rt_Generic_0 + UAV
};

State g_state;

void FsrLog(const char* text) {
    Msg("%s", text);
}

// The session and our textures go; the next session starts with a new history.
// Сесія і наші текстури звільняються; наступна сесія починає з нової історії.
void ReleaseAll(State& s) {
    if (s.width)
        r4_fsr3::Destroy();
    if (s.depth) {
        s.depth->Release();
        s.depth = nullptr;
    }
    if (s.output) {
        s.output->Release();
        s.output = nullptr;
    }
    s.width = 0;
    s.height = 0;
    s.reset = true;
}

// FSR stays off with these values until one of them changes or r__upscaler goes to 0 and back to 1.
// FSR лишається вимкненим із цими значеннями, доки одне з них не зміниться або r__upscaler не стане 0 і знову 1.
void Refuse(State& s, unsigned width, unsigned height, int lanczos, bool checks) {
    s.refused = true;
    s.refused_width = width;
    s.refused_height = height;
    s.refused_lanczos = lanczos;
    s.refused_checks = checks;
}

// A UAV cannot have an sRGB format, and FSR writes its output through a UAV.
// UAV не може мати формат sRGB, а FSR пише свій вихід через UAV.
bool IsSrgb(DXGI_FORMAT format) {
    return format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
           format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
}

// The typeless storage of a depth buffer copy and the format FSR reads it with ( 0 = the backend
// picks: R24G8 -> R24_UNORM_X8, R32G8X24 -> R32_FLOAT_X8X24 ). False = FSR cannot read this depth.
// Сховище без типу для копії буфера глибини і формат, яким FSR її читає ( 0 = вибирає бекенд:
// R24G8 -> R24_UNORM_X8, R32G8X24 -> R32_FLOAT_X8X24 ). False = FSR не може прочитати цю глибину.
bool DepthCopyFormat(DXGI_FORMAT source, DXGI_FORMAT* storage, unsigned* view) {
    switch (source) {
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24G8_TYPELESS:
        *storage = DXGI_FORMAT_R24G8_TYPELESS;
        *view = 0;
        return true;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
        *storage = DXGI_FORMAT_R32G8X24_TYPELESS;
        *view = 0;
        return true;
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_TYPELESS:
        *storage = DXGI_FORMAT_R32_TYPELESS;
        *view = DXGI_FORMAT_R32_FLOAT;
        return true;
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_TYPELESS:
        *storage = DXGI_FORMAT_R16_TYPELESS;
        *view = DXGI_FORMAT_R16_UNORM;
        return true;
    default:
        return false;
    }
}

// Our 2 textures and the session at the size of rt_Generic_0. False = the reason is in the log.
// Наші 2 текстури і сесія в розмірі rt_Generic_0. False = причина в журналі.
bool CreateAll(State& s, ID3D11Texture2D* color, int lanczos, bool checks) {
    D3D11_TEXTURE2D_DESC cd;
    color->GetDesc(&cd);
    // CopyResource back into rt_Generic_0 needs our output with the same layout and format.
    // CopyResource назад у rt_Generic_0 потребує нашого виходу з тим самим устроєм і форматом.
    if (cd.MipLevels != 1 || cd.ArraySize != 1 || cd.SampleDesc.Count != 1 || IsSrgb(cd.Format)) {
        Msg("! FSR3: rt_Generic_0 is not a plain texture ( format %u, %u mips, %u layers, %u samples ), "
            "FSR stays off",
            unsigned(cd.Format), cd.MipLevels, cd.ArraySize, cd.SampleDesc.Count);
        return false;
    }
    UINT support = 0;
    if (FAILED(HW.pDevice->CheckFormatSupport(cd.Format, &support)) ||
        !(support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW)) {
        Msg("! FSR3: the video card cannot write the format %u of rt_Generic_0 through a UAV, FSR stays off",
            unsigned(cd.Format));
        return false;
    }
    D3D11_TEXTURE2D_DESC od = cd;
    od.Usage = D3D11_USAGE_DEFAULT;
    od.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    od.CPUAccessFlags = 0;
    od.MiscFlags = 0;
    if (FAILED(HW.pDevice->CreateTexture2D(&od, nullptr, &s.output))) {
        s.output = nullptr;
        Msg("! FSR3: cannot create the output texture %ux%u, FSR stays off", cd.Width, cd.Height);
        return false;
    }

    ID3D11Resource* zb = nullptr;
    HW.pBaseZB->GetResource(&zb);
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    if (zb)
        zb->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        if (zb)
            zb->Release();
        Msg("! FSR3: the depth buffer is not a 2D texture, FSR stays off");
        return false;
    }
    D3D11_TEXTURE2D_DESC zd;
    static_cast<ID3D11Texture2D*>(zb)->GetDesc(&zd);
    zb->Release();
    DXGI_FORMAT storage = DXGI_FORMAT_UNKNOWN;
    unsigned view = 0;
    if (zd.Width != cd.Width || zd.Height != cd.Height || zd.MipLevels != 1 || zd.ArraySize != 1 ||
        zd.SampleDesc.Count != 1 || !DepthCopyFormat(zd.Format, &storage, &view)) {
        Msg("! FSR3: the depth buffer ( %ux%u, format %u, %u samples ) does not fit rt_Generic_0 ( %ux%u ), "
            "FSR stays off",
            zd.Width, zd.Height, unsigned(zd.Format), zd.SampleDesc.Count, cd.Width, cd.Height);
        return false;
    }
    zd.Format = storage;
    zd.Usage = D3D11_USAGE_DEFAULT;
    zd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    zd.CPUAccessFlags = 0;
    zd.MiscFlags = 0;
    if (FAILED(HW.pDevice->CreateTexture2D(&zd, nullptr, &s.depth))) {
        s.depth = nullptr;
        Msg("! FSR3: cannot create the depth copy %ux%u, FSR stays off", zd.Width, zd.Height);
        return false;
    }
    s.depth_view = view;

    r4_fsr3::Settings settings;
    memset(&settings, 0, sizeof(settings));
    settings.render_width = cd.Width; // Native AA: render size = output size / розмір рендера = розмір виводу
    settings.render_height = cd.Height;
    settings.display_width = cd.Width;
    settings.display_height = cd.Height;
    settings.hdr = false;           // rt_Generic_0 holds 0-1 after the tonemapping / 0-1 після тонмапінгу
    settings.jittered_mv = false;   // SSS takes the motion vectors before the shift / вектори руху до зсуву
    settings.auto_exposure = false; // 0-1 colour: the exposure is 1.0 / колір 0-1: експозиція 1.0
    settings.debug_checks = checks;
    settings.dynamic_resolution = false;
    settings.depth_infinite = false; // the projection has a far plane / проекція має дальню площину
    settings.lanczos_table = static_cast<unsigned>(lanczos);
    if (!r4_fsr3::Create(HW.pDevice, HW.pContext, settings, FsrLog))
        return false;
    s.width = cd.Width;
    s.height = cd.Height;
    s.lanczos = lanczos;
    s.checks = checks;
    return true;
}
} // namespace

void r4_fsr3_frame_begin() {
    State& s = g_state;
    s.active = false;
    s.jitter = false;
    s.jitter_done = false;

    if (ps_r__upscaler != 1) {
        // FSR is off: its video memory goes now. A new attempt is allowed.
        // FSR вимкнено: його відеопам'ять звільняється зараз. Нова спроба дозволена.
        if (s.width || s.depth || s.output)
            ReleaseAll(s);
        s.refused = false;
        s.said_needs_sss = false;
        s.said_no_input = false;
        return;
    }
    // Stage 1 works with the SSS motion vectors; SSS keeps MSAA off ( r4.cpp ).
    // Крок 1 працює з векторами руху SSS; SSS тримає MSAA вимкненим ( r4.cpp ).
    if (!RImplementation.o.ssfx_motionvectors || RImplementation.o.dx10_msaa) {
        if (!s.said_needs_sss) {
            Msg("~ FSR3: stage 1 needs Screen Space Shaders ( motion vectors ) and MSAA off, FSR stays off");
            s.said_needs_sss = true;
        }
        if (s.width || s.depth || s.output)
            ReleaseAll(s);
        return;
    }
    // The menu over the level: no FSR and no shift, as in phase_combine ( _menu_pp ).
    // Меню поверх рівня: без FSR і без зсуву, як у phase_combine ( _menu_pp ).
    if (g_pGamePersistent && g_pGamePersistent->OnRenderPPUI_query())
        return;

    CRenderTarget* target = RImplementation.Target;
    CRT* color_rt = target ? target->rt_Generic_0._get() : nullptr;
    CRT* motion_rt = target ? target->rt_ssfx_motion_vectors._get() : nullptr;
    ID3D11Texture2D* color = color_rt ? color_rt->pSurface : nullptr;
    if (!color || !motion_rt || !motion_rt->pSurface || !HW.pBaseZB) {
        if (!s.said_no_input) {
            Msg("! FSR3: no rt_Generic_0, motion vectors or depth buffer, FSR stays off");
            s.said_no_input = true;
        }
        return;
    }

    D3D11_TEXTURE2D_DESC cd;
    color->GetDesc(&cd);
    const int lanczos = ps_r__fsr_lanczos;
    const bool checks = ps_r__fsr_debug == 2;
    const bool ready = r4_fsr3::Active() && s.depth && s.output && s.width == cd.Width &&
                       s.height == cd.Height && s.lanczos == lanczos && s.checks == checks;
    if (!ready) {
        // A failed session is not created again every frame: only after one of these values changes.
        // Сесія, що зазнала збою, не створюється знову кожен кадр: лише після зміни одного з цих значень.
        if (s.refused && s.refused_width == cd.Width && s.refused_height == cd.Height &&
            s.refused_lanczos == lanczos && s.refused_checks == checks)
            return;
        ReleaseAll(s);
        if (!CreateAll(s, color, lanczos, checks)) {
            ReleaseAll(s);
            Refuse(s, cd.Width, cd.Height, lanczos, checks);
            return;
        }
        s.refused = false;
        s.reset = true;
    }

    // AMD's tuning values: given again only when one of them changes ( the core keeps them for the
    // next sessions ).
    // Значення налаштування AMD: передаються знову лише тоді, коли одне з них змінюється ( ядро
    // зберігає їх для наступних сесій ).
    for (int key = 0; key < kTuningCount; ++key) {
        const float value = ps_r__fsr_tuning[key];
        if (s.tuning_given && s.tuning[key] == value)
            continue;
        if (!r4_fsr3::SetTuning(key, value))
            Msg("~ FSR3: AMD refused %s %g", kTuningNames[key], value);
        s.tuning[key] = value;
    }
    s.tuning_given = true;

    // The sub-pixel shift of this frame. A switch of r__fsr_jitter starts the history again.
    // Субпіксельний зсув цього кадру. Перемикання r__fsr_jitter починає історію знову.
    const bool jitter = ps_r__fsr_jitter != 0;
    if (jitter != s.jitter_last) {
        s.jitter_last = jitter;
        s.reset = true;
    }
    s.jitter_x = 0.0f;
    s.jitter_y = 0.0f;
    s.clip_x = 0.0f;
    s.clip_y = 0.0f;
    if (jitter) {
        const int phases = r4_fsr3::JitterPhaseCount(s.width, s.width); // Native AA: 8 phases / 8 фаз
        s.jitter_index = phases > 0 ? (s.jitter_index + 1) % phases : 0;
        r4_fsr3::JitterOffset(s.jitter_index, phases, &s.jitter_x, &s.jitter_y);
        // AMD's rule ( FidelityFX SDK, samples\fsrapi ): the projection moves by 2 * x / width and
        // -2 * y / height for the jitterOffset x, y.
        // Правило AMD ( FidelityFX SDK, samples\fsrapi ): проекція зсувається на 2 * x / ширина і
        // -2 * y / висота для jitterOffset x, y.
        s.clip_x = 2.0f * s.jitter_x / float(s.width);
        s.clip_y = -2.0f * s.jitter_y / float(s.height);
    }
    s.jitter = jitter;
    s.active = true;
}

bool r4_fsr3_frame_run(CRenderTarget& target) {
    State& s = g_state;
    if (!s.active || Device.scopeLensPass)
        return false;
    // From here on the frame is not shifted: the 3D scope lens glass and the HUD displays are drawn
    // after this point ( phase_combine ).
    // Відтепер кадр не зсувається: скло лінзи 3D-прицілу і дисплеї HUD малюються після цієї точки
    // ( phase_combine ).
    s.jitter_done = true;

    CRT* color_rt = target.rt_Generic_0._get();
    CRT* motion_rt = target.rt_ssfx_motion_vectors._get();
    ID3D11Texture2D* color = color_rt ? color_rt->pSurface : nullptr;
    ID3D11Texture2D* motion = motion_rt ? motion_rt->pSurface : nullptr;
    ID3D11Resource* depth = nullptr;
    if (HW.pBaseZB)
        HW.pBaseZB->GetResource(&depth);
    if (!color || !motion || !depth || !s.depth || !s.output || !r4_fsr3::Active()) {
        if (depth)
            depth->Release();
        return false;
    }
    // DX11 cannot read a typed depth buffer in a shader: FSR gets a typeless copy of it.
    // DX11 не може читати типізований буфер глибини в шейдері: FSR отримує його копію без типу.
    HW.pContext->CopyResource(s.depth, depth);
    depth->Release();

    // The history starts again after a frame without FSR, during the level load ( precache ) and
    // after a camera jump ( a teleport, a cut ).
    // Історія починається знову після кадру без FSR, під час завантаження рівня ( precache ) і після
    // стрибка камери ( телепорт, склейка ).
    const bool reset = s.reset || s.last_frame + 1 != Device.dwFrame || Device.dwPrecacheFrame != 0 ||
                       s.last_camera.distance_to(Device.vCameraPosition) > kCameraCut;

    // The camera of this frame from its projection ( xrCore\_matrix.h build_projection_HAT:
    // _22 = 1 / tan(fov / 2), _33 = far / ( far - near ), _43 = -_33 * near ).
    // Камера цього кадру з його проекції ( xrCore\_matrix.h build_projection_HAT:
    // _22 = 1 / tan(fov / 2), _33 = far / ( far - near ), _43 = -_33 * near ).
    const Fmatrix& P = Device.mProject;
    float camera_near = 0.2f;
    float camera_far = 1000.0f;
    float fov_y = Device.fFOV * (3.14159265f / 180.0f);
    if (P._33 > 1.0f && P._43 < 0.0f && P._22 > 0.0f) {
        camera_near = -P._43 / P._33;
        camera_far = P._43 / (1.0f - P._33);
        fov_y = 2.0f * atanf(1.0f / P._22);
    }

    r4_fsr3::Frame frame;
    memset(&frame, 0, sizeof(frame));
    frame.color.texture = color;
    frame.depth.texture = s.depth;
    frame.depth.view_format = s.depth_view;
    frame.motion_vectors.texture = motion;
    frame.output.texture = s.output;
    frame.jitter_x = s.jitter_x;
    frame.jitter_y = s.jitter_y;
    // SSS stores current - previous in UV ( screenspace_mvectors.h ); FSR wants previous - current
    // in pixels: the scale is -width, -height.
    // SSS зберігає поточне - попереднє в UV ( screenspace_mvectors.h ); FSR потребує попереднє -
    // поточне в пікселях: масштаб -ширина, -висота.
    frame.mv_scale_x = -float(s.width);
    frame.mv_scale_y = -float(s.height);
    frame.sharpen = ps_r__fsr_sharpness > 0.0f;
    frame.sharpness = ps_r__fsr_sharpness;
    // AMD's checks want milliseconds from 1 to 1000 / Перевірки AMD очікують мілісекунди від 1 до 1000
    const float frame_ms = Device.fTimeDeltaReal * 1000.0f;
    frame.frame_time_ms = frame_ms < 1.0f ? 1.0f : (frame_ms > 1000.0f ? 1000.0f : frame_ms);
    frame.pre_exposure = 1.0f;
    frame.reset = reset;
    frame.camera_near = camera_near;
    frame.camera_far = camera_far;
    frame.fov_y = fov_y;
    frame.meters_per_unit = 1.0f; // X-Ray units are metres / одиниці X-Ray - метри
    frame.debug_view = ps_r__fsr_debug == 1;

    // Dispatch returns with the render targets and the compute stage it found ( r4_fsr3.cpp,
    // SavedState ): the engine's state cache stays true. CopyResource does not depend on bindings.
    // Dispatch повертається з тими цілями рендера і обчислювальною стадією, які знайшов
    // ( r4_fsr3.cpp, SavedState ): кеш стану рушія лишається правдивим. CopyResource не залежить від
    // прив'язок.
    const bool ok = r4_fsr3::Dispatch(frame);
    if (ok)
        HW.pContext->CopyResource(color, s.output);
    if (!ok) {
        // The core wrote the reason. FSR stays off with these values ( Refuse ).
        // Ядро записало причину. FSR лишається вимкненим із цими значеннями ( Refuse ).
        Refuse(s, s.width, s.height, s.lanczos, s.checks);
        ReleaseAll(s);
        s.active = false;
        return false;
    }
    s.reset = false;
    s.last_frame = Device.dwFrame;
    s.last_camera = Device.vCameraPosition;
    return true;
}

bool r4_fsr3_frame_jitter(float* clip_x, float* clip_y) {
    const State& s = g_state;
    if (!s.active || !s.jitter || s.jitter_done || Device.scopeLensPass)
        return false;
    *clip_x = s.clip_x;
    *clip_y = s.clip_y;
    return true;
}

void r4_fsr3_frame_release() {
    State& s = g_state;
    ReleaseAll(s);
    s.active = false;
    s.jitter = false;
}
