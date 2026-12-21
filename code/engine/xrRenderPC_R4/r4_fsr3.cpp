// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR 3.1.4 upscaler session, see
// r4_fsr3.h. The session keeps AMD's context ( 512 KB, on the heap ), the backend interface and the
// 3 shared textures FSR asks the program to create ( dilated depth, dilated motion vectors,
// reconstructed previous nearest depth ). A failed dispatch turns FSR off until the next Create, so a
// broken frame is not shown again. A file without the precompiled header ( CMakeLists.txt: /Y- ).
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - сесія апскейлера FSR 3.1.4, див. r4_fsr3.h.
// Сесія зберігає контекст AMD ( 512 КБ, у купі ), інтерфейс бекенда і 3 спільні текстури, які FSR
// просить створити програму ( розширена глибина, розширені вектори руху, відновлена попередня
// найближча глибина ). Збій запуску вимикає FSR до наступного Create, тож зламаний кадр більше не
// показується. Файл без попередньо скомпільованого заголовка ( CMakeLists.txt: /Y- ).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FidelityFX/host/ffx_fsr3upscaler.h>

#include "r4_fsr3.h"
#include "r4_fsr3_dx11.h"

namespace r4_fsr3 {
namespace {
const unsigned kSharedCount = 3;
const unsigned kMaxAmdMessages = 32; // per session / на сесію

struct Session {
    FfxFsr3UpscalerContext* context; // AMD's context / контекст AMD
    FfxInterface backend;
    bool created; // ffxFsr3UpscalerContextCreate succeeded / ffxFsr3UpscalerContextCreate успішний
    bool failed;  // a dispatch failed / запуск зазнав збою
    ID3D11Device* device;
    ID3D11DeviceContext* immediate;
    ID3D11Texture2D* shared[kSharedCount]; // dilated depth, dilated motion vectors, previous depth
    unsigned long long shared_bytes;
    Settings settings;
};

Session g_session;
LogFunc g_log = nullptr;
unsigned g_amd_messages = 0;

// SetTuning values: AMD keeps them in its context, a new context starts from AMD's defaults.
// Значення SetTuning: AMD тримає їх у своєму контексті, новий контекст починає зі значень AMD.
const int kTuningCount = FFX_FSR3UPSCALER_CONFIGURE_UPSCALE_KEY_FMINDISOCCLUSIONACCUMULATION + 1;
float g_tuning[kTuningCount] = {};
bool g_tuning_set[kTuningCount] = {};

bool ApplyTuning(int key) {
    return ffxFsr3UpscalerSetConstant(g_session.context, static_cast<FfxFsr3UpscalerConfigureKey>(key),
                                      &g_tuning[key]) == FFX_OK;
}

void Print(LogFunc log, const char* format, ...) {
    if (!log)
        return;
    char text[512];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(text, sizeof(text), _TRUNCATE, format, args);
    va_end(args);
    log(text);
}

// AMD's messages ( its own checks, the debug checks ) go to the engine log as ASCII.
// Повідомлення AMD ( власні перевірки, налагоджувальні перевірки ) йдуть у журнал рушія як ASCII.
void OnAmdMessage(uint32_t type, const wchar_t* message) {
    if (!g_log || !message || g_amd_messages > kMaxAmdMessages)
        return;
    if (g_amd_messages++ == kMaxAmdMessages) {
        g_log("~ FSR3: further AMD messages are not written to the log");
        return;
    }
    char text[512];
    const char* prefix = type == FFX_MESSAGE_TYPE_ERROR ? "! FSR3 AMD error: " : "~ FSR3 AMD warning: ";
    size_t length = strlen(prefix);
    memcpy(text, prefix, length);
    for (size_t i = 0; message[i] && length + 1 < sizeof(text); ++i)
        text[length++] = (message[i] >= 32 && message[i] < 127) ? static_cast<char>(message[i]) : '?';
    text[length] = 0;
    g_log(text);
}

FfxResource Input(const Texture& texture, FfxResourceStates state, const wchar_t* name) {
    if (!texture.texture) {
        FfxResource none;
        memset(&none, 0, sizeof(none));
        return none; // AMD: resource == null = not given / AMD: resource == null = не передано
    }
    return fsr3_dx11::MakeResource(texture.texture, fsr3_dx11::FormatFromDxgi(texture.view_format), state,
                                   name);
}

// A texture was given, but MakeResource refused it ( not a 2D texture ).
// Текстуру передано, але MakeResource її відхилив ( не 2D-текстура ).
bool Refused(const Texture& texture, const FfxResource& resource) {
    return texture.texture && !resource.resource;
}

// Releases the references the D3D11 getters added. / Звільняє посилання, які додали гетери D3D11.
template <class T>
void ReleaseList(T** list, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (list[i]) {
            list[i]->Release();
            list[i] = nullptr;
        }
    }
}

// The part of the immediate context that FSR changes: the output-merger targets ( unbound for the
// dispatch ) and the compute stage ( the backend's shader, views, constant buffers and samplers ).
// It is saved before the dispatch and set back when the dispatch returns, so the engine's state cache
// ( CBackend and its view and sampler caches ) stays true and the engine needs no extra call. The
// engine binds no output-merger UAVs and no class instances ( it has no
// OMSetRenderTargetsAndUnorderedAccessViews call and calls CSSetShader(cs, 0, 0) ). Added 2026-12-02
// for the frame hook-up.
// Частина негайного контексту, яку змінює FSR: цілі виводу ( відв'язуються на час запуску ) і
// обчислювальна стадія ( шейдер, представлення, буфери констант і семплери бекенда ). Вона
// зберігається до запуску і повертається, коли запуск завершується, тож кеш стану рушія ( CBackend і
// його кеші представлень і семплерів ) лишається правдивим, і рушію не потрібен додатковий виклик.
// Рушій не прив'язує UAV виводу і екземплярів класів ( у ньому немає виклику
// OMSetRenderTargetsAndUnorderedAccessViews, а шейдер він ставить як CSSetShader(cs, 0, 0) ). Додано
// 2026-12-02 для підключення до кадру.
class SavedState {
public:
    explicit SavedState(ID3D11DeviceContext* immediate) : context(immediate), dsv(nullptr), cs(nullptr) {
        memset(rtv, 0, sizeof(rtv));
        memset(srv, 0, sizeof(srv));
        memset(uav, 0, sizeof(uav));
        memset(cb, 0, sizeof(cb));
        memset(sampler, 0, sizeof(sampler));
        context->OMGetRenderTargets(kRtvSlots, rtv, &dsv);
        context->CSGetShader(&cs, nullptr, nullptr);
        context->CSGetShaderResources(0, kSrvSlots, srv);
        context->CSGetUnorderedAccessViews(0, kUavSlots, uav);
        context->CSGetConstantBuffers(0, kCbSlots, cb);
        context->CSGetSamplers(0, kSamplerSlots, sampler);
    }

    // The compute stage first, the render targets last: in the saved state no texture was bound for
    // reading and writing at once, so DX11 sets nothing to null on the way back.
    // Спочатку обчислювальна стадія, цілі рендера - останніми: у збереженому стані жодна текстура не
    // була прив'язана для читання і запису водночас, тож DX11 нічого не обнуляє на зворотному шляху.
    ~SavedState() {
        UINT keep_counts[kUavSlots];
        for (unsigned i = 0; i < kUavSlots; ++i)
            keep_counts[i] = 0xFFFFFFFFu; // -1 = keep the hidden counters / -1 = зберегти приховані лічильники
        context->CSSetShader(cs, nullptr, 0);
        context->CSSetShaderResources(0, kSrvSlots, srv);
        context->CSSetUnorderedAccessViews(0, kUavSlots, uav, keep_counts);
        context->CSSetConstantBuffers(0, kCbSlots, cb);
        context->CSSetSamplers(0, kSamplerSlots, sampler);
        context->OMSetRenderTargets(kRtvSlots, rtv, dsv);
        ReleaseList(rtv, kRtvSlots);
        ReleaseList(&dsv, 1);
        ReleaseList(&cs, 1);
        ReleaseList(srv, kSrvSlots);
        ReleaseList(uav, kUavSlots);
        ReleaseList(cb, kCbSlots);
        ReleaseList(sampler, kSamplerSlots);
    }

private:
    static const unsigned kRtvSlots = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;
    static const unsigned kSrvSlots = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
    static const unsigned kUavSlots = D3D11_PS_CS_UAV_REGISTER_COUNT; // the backend's u0-u7 / u0-u7 бекенда
    static const unsigned kCbSlots = D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
    static const unsigned kSamplerSlots = D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT;
    SavedState(const SavedState&);            // not copied / не копіюється
    SavedState& operator=(const SavedState&); // not copied / не копіюється

    ID3D11DeviceContext* context;
    ID3D11RenderTargetView* rtv[kRtvSlots];
    ID3D11DepthStencilView* dsv;
    ID3D11ComputeShader* cs;
    ID3D11ShaderResourceView* srv[kSrvSlots];
    ID3D11UnorderedAccessView* uav[kUavSlots];
    ID3D11Buffer* cb[kCbSlots];
    ID3D11SamplerState* sampler[kSamplerSlots];
};
} // namespace

bool Supported(ID3D11Device* device, LogFunc log) {
    if (!device)
        return false;
    const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    if (level < D3D_FEATURE_LEVEL_11_0) {
        Print(log, "! FSR3: the video card runs below Direct3D feature level 11_0 ( 0x%X ), FSR stays off",
              static_cast<unsigned>(level));
        return false;
    }
    const char* missing = "";
    if (!fsr3_dx11::TypedUavLoadsSupported(device, &missing)) {
        Print(log,
              "! FSR3: the video driver cannot read %s textures through UAVs ( typed UAV loads ), FSR stays off",
              missing);
        return false;
    }
    return true;
}

bool Create(ID3D11Device* device, ID3D11DeviceContext* context, const Settings& settings, LogFunc log) {
    Destroy();
    g_log = log;
    if (!device || !context)
        return false;
    if (!settings.render_width || !settings.render_height || settings.render_width > settings.display_width ||
        settings.render_height > settings.display_height) {
        Print(log, "! FSR3: wrong sizes: render %ux%u, output %ux%u, FSR stays off", settings.render_width,
              settings.render_height, settings.display_width, settings.display_height);
        return false;
    }
    if (!Supported(device, log))
        return false;

    Session& s = g_session;
    s.context = static_cast<FfxFsr3UpscalerContext*>(calloc(1, sizeof(FfxFsr3UpscalerContext)));
    if (!s.context) {
        Print(log, "! FSR3: out of memory for AMD's context, FSR stays off");
        return false;
    }
    if (!fsr3_dx11::CreateInterface(&s.backend, device, context, settings.lanczos_table, log)) {
        Destroy();
        return false;
    }
    s.device = device;
    s.immediate = context;
    s.settings = settings;
    g_amd_messages = 0;
    ffxFsr3UpscalerSetGlobalDebugMessage(OnAmdMessage, 0);

    FfxFsr3UpscalerContextDescription desc;
    memset(&desc, 0, sizeof(desc));
    if (settings.hdr)
        desc.flags |= FFX_FSR3UPSCALER_ENABLE_HIGH_DYNAMIC_RANGE;
    if (settings.jittered_mv)
        desc.flags |= FFX_FSR3UPSCALER_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION;
    if (settings.auto_exposure)
        desc.flags |= FFX_FSR3UPSCALER_ENABLE_AUTO_EXPOSURE;
    if (settings.debug_checks)
        desc.flags |= FFX_FSR3UPSCALER_ENABLE_DEBUG_CHECKING;
    if (settings.dynamic_resolution)
        desc.flags |= FFX_FSR3UPSCALER_ENABLE_DYNAMIC_RESOLUTION;
    if (settings.depth_infinite)
        desc.flags |= FFX_FSR3UPSCALER_ENABLE_DEPTH_INFINITE;
    desc.maxRenderSize.width = settings.render_width;
    desc.maxRenderSize.height = settings.render_height;
    desc.maxUpscaleSize.width = settings.display_width;
    desc.maxUpscaleSize.height = settings.display_height;
    // FSR 3.1.4 does not call fpMessage: its messages go through ffxFsr3UpscalerSetGlobalDebugMessage.
    // FSR 3.1.4 не викликає fpMessage: його повідомлення йдуть через ffxFsr3UpscalerSetGlobalDebugMessage.
    desc.fpMessage = nullptr;
    desc.backendInterface = s.backend;
    FfxErrorCode code = ffxFsr3UpscalerContextCreate(s.context, &desc);
    if (code != FFX_OK) {
        // A half-made AMD context owns no GPU object ( all are the backend's ), so ReleaseInterface
        // in Destroy frees everything without ffxFsr3UpscalerContextDestroy.
        // Напівстворений контекст AMD не володіє жодним об'єктом відеокарти ( усі - бекенда ), тож
        // ReleaseInterface у Destroy звільняє все без ffxFsr3UpscalerContextDestroy.
        Print(log, "! FSR3: ffxFsr3UpscalerContextCreate failed ( 0x%08X ), FSR stays off",
              static_cast<unsigned>(code));
        Destroy();
        return false;
    }
    s.created = true;
    if (fsr3_dx11::TakeError(&s.backend)) {
        Print(log, "! FSR3: the DX11 backend failed while AMD's context was created, FSR stays off");
        Destroy();
        return false;
    }
    for (int key = 0; key < kTuningCount; ++key) {
        if (g_tuning_set[key] && !ApplyTuning(key))
            Print(log, "~ FSR3: AMD refused tuning value %d ( %g )", key, g_tuning[key]);
    }

    FfxFsr3UpscalerSharedResourceDescriptions shared;
    memset(&shared, 0, sizeof(shared));
    code = ffxFsr3UpscalerGetSharedResourceDescriptions(s.context, &shared);
    if (code != FFX_OK) {
        Print(log, "! FSR3: ffxFsr3UpscalerGetSharedResourceDescriptions failed ( 0x%08X ), FSR stays off",
              static_cast<unsigned>(code));
        Destroy();
        return false;
    }
    const FfxCreateResourceDescription* list[kSharedCount] = {&shared.dilatedDepth, &shared.dilatedMotionVectors,
                                                              &shared.reconstructedPrevNearestDepth};
    for (unsigned i = 0; i < kSharedCount; ++i) {
        unsigned long long bytes = 0;
        s.shared[i] = fsr3_dx11::CreateTexture(device, *list[i], &bytes);
        if (!s.shared[i]) {
            Print(log, "! FSR3: cannot create the shared texture %ls, FSR stays off", list[i]->name);
            Destroy();
            return false;
        }
        s.shared_bytes += bytes;
    }
    Print(log, "FSR3: on, render %ux%u -> output %ux%u, video memory %llu MB, Lanczos table %s",
          settings.render_width, settings.render_height, settings.display_width, settings.display_height,
          (GpuBytes() + 1048575ull) >> 20, fsr3_dx11::LanczosTable(&s.backend) ? "on" : "off");
    return true;
}

void Destroy() {
    Session& s = g_session;
    if (s.created) {
        const FfxErrorCode code = ffxFsr3UpscalerContextDestroy(s.context);
        if (code != FFX_OK)
            Print(g_log, "~ FSR3: ffxFsr3UpscalerContextDestroy returned 0x%08X", static_cast<unsigned>(code));
    }
    fsr3_dx11::ReleaseInterface(&s.backend);
    for (unsigned i = 0; i < kSharedCount; ++i) {
        if (s.shared[i]) {
            s.shared[i]->Release();
            s.shared[i] = nullptr;
        }
    }
    free(s.context);
    memset(&s, 0, sizeof(s));
    ffxFsr3UpscalerSetGlobalDebugMessage(nullptr, 0);
}

bool Active() {
    return g_session.created && !g_session.failed;
}

bool Dispatch(const Frame& frame) {
    Session& s = g_session;
    if (!s.created || s.failed)
        return false;
    const unsigned render_width = frame.render_width ? frame.render_width : s.settings.render_width;
    const unsigned render_height = frame.render_height ? frame.render_height : s.settings.render_height;
    if (render_width > s.settings.render_width || render_height > s.settings.render_height) {
        Print(g_log, "! FSR3: the frame render size %ux%u is above the session size %ux%u, FSR is off",
              render_width, render_height, s.settings.render_width, s.settings.render_height);
        s.failed = true;
        return false;
    }

    FfxFsr3UpscalerDispatchDescription d;
    memset(&d, 0, sizeof(d));
    d.commandList = s.immediate; // our backend works on the immediate context / наш бекенд - на негайному
    d.color = Input(frame.color, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_InputColor");
    d.depth = Input(frame.depth, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_InputDepth");
    d.motionVectors = Input(frame.motion_vectors, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_InputMotionVectors");
    d.exposure = Input(frame.exposure, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_InputExposure");
    d.reactive = Input(frame.reactive, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_InputReactive");
    d.transparencyAndComposition =
        Input(frame.transparency, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_InputTransparency");
    d.output = Input(frame.output, FFX_RESOURCE_STATE_UNORDERED_ACCESS, L"FSR3_Output");
    if (!d.color.resource || !d.depth.resource || !d.motionVectors.resource || !d.output.resource ||
        Refused(frame.exposure, d.exposure) || Refused(frame.reactive, d.reactive) ||
        Refused(frame.transparency, d.transparencyAndComposition)) {
        Print(g_log, "! FSR3: a frame without colour, depth, motion vectors or output, or with a texture "
                     "that is not 2D; FSR is off");
        s.failed = true;
        return false;
    }
    d.dilatedDepth = fsr3_dx11::MakeResource(s.shared[0], FFX_SURFACE_FORMAT_R32_FLOAT,
                                             FFX_RESOURCE_STATE_UNORDERED_ACCESS, L"FSR3_DilatedDepth");
    d.dilatedMotionVectors = fsr3_dx11::MakeResource(s.shared[1], FFX_SURFACE_FORMAT_R16G16_FLOAT,
                                                     FFX_RESOURCE_STATE_UNORDERED_ACCESS, L"FSR3_DilatedMotionVectors");
    d.reconstructedPrevNearestDepth =
        fsr3_dx11::MakeResource(s.shared[2], FFX_SURFACE_FORMAT_R32_UINT, FFX_RESOURCE_STATE_UNORDERED_ACCESS,
                                L"FSR3_ReconstructedPrevNearestDepth");
    d.jitterOffset.x = frame.jitter_x;
    d.jitterOffset.y = frame.jitter_y;
    d.motionVectorScale.x = frame.mv_scale_x;
    d.motionVectorScale.y = frame.mv_scale_y;
    d.renderSize.width = render_width;
    d.renderSize.height = render_height;
    d.upscaleSize.width = s.settings.display_width;
    d.upscaleSize.height = s.settings.display_height;
    d.enableSharpening = frame.sharpen;
    d.sharpness = frame.sharpness < 0.0f ? 0.0f : (frame.sharpness > 1.0f ? 1.0f : frame.sharpness);
    d.frameTimeDelta = frame.frame_time_ms;
    d.preExposure = frame.pre_exposure > 0.0f ? frame.pre_exposure : 1.0f;
    d.reset = frame.reset;
    d.cameraNear = frame.camera_near;
    d.cameraFar = frame.camera_far;
    d.cameraFovAngleVertical = frame.fov_y;
    d.viewSpaceToMetersFactor = frame.meters_per_unit > 0.0f ? frame.meters_per_unit : 1.0f;
    d.flags = frame.debug_view ? FFX_FSR3UPSCALER_DISPATCH_DRAW_DEBUG_VIEW : 0u;

    // DX11 sets a shader view to null while its texture is a bound render target. FSR reads and
    // writes engine textures, so the output-merger targets are unbound first. SavedState sets them
    // and the compute stage back when Dispatch returns.
    // DX11 обнуляє представлення шейдера, поки його текстура прив'язана як ціль рендера. FSR читає і
    // пише текстури рушія, тому цілі виводу ( output merger ) спочатку відв'язуються. SavedState
    // повертає їх і обчислювальну стадію, коли Dispatch завершується.
    const SavedState saved(s.immediate);
    s.immediate->OMSetRenderTargets(0, nullptr, nullptr);
    const FfxErrorCode code = ffxFsr3UpscalerContextDispatch(s.context, &d);
    const bool backend_error = fsr3_dx11::TakeError(&s.backend);
    if (code != FFX_OK || backend_error) {
        Print(g_log, "! FSR3: the dispatch failed ( 0x%08X%s ), FSR is off until it is created again",
              static_cast<unsigned>(code), backend_error ? ", the DX11 backend error is above" : "");
        s.failed = true;
        return false;
    }
    return true;
}

bool GenerateReactive(const Reactive& reactive) {
    Session& s = g_session;
    if (!s.created || s.failed)
        return false;
    const unsigned render_width = reactive.render_width ? reactive.render_width : s.settings.render_width;
    const unsigned render_height = reactive.render_height ? reactive.render_height : s.settings.render_height;
    if (render_width > s.settings.render_width || render_height > s.settings.render_height) {
        Print(g_log, "! FSR3: the reactive mask size %ux%u is above the session size %ux%u, FSR is off",
              render_width, render_height, s.settings.render_width, s.settings.render_height);
        s.failed = true;
        return false;
    }
    FfxFsr3UpscalerGenerateReactiveDescription d;
    memset(&d, 0, sizeof(d));
    d.commandList = s.immediate;
    d.colorOpaqueOnly = Input(reactive.opaque_only, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_OpaqueOnly");
    d.colorPreUpscale = Input(reactive.color, FFX_RESOURCE_STATE_COMPUTE_READ, L"FSR3_ColorPreUpscale");
    d.outReactive = Input(reactive.output, FFX_RESOURCE_STATE_UNORDERED_ACCESS, L"FSR3_AutoReactive");
    if (!d.colorOpaqueOnly.resource || !d.colorPreUpscale.resource || !d.outReactive.resource) {
        Print(g_log, "! FSR3: the reactive mask needs the opaque-only colour, the colour and a 2D output; "
                     "FSR is off");
        s.failed = true;
        return false;
    }
    d.renderSize.width = render_width;
    d.renderSize.height = render_height;
    d.scale = reactive.scale;
    d.cutoffThreshold = reactive.cutoff;
    d.binaryValue = reactive.binary_value;
    d.flags = reactive.flags;
    const SavedState saved(s.immediate); // as in Dispatch / як у Dispatch
    s.immediate->OMSetRenderTargets(0, nullptr, nullptr); // the same reason as in Dispatch / як у Dispatch
    const FfxErrorCode code = ffxFsr3UpscalerContextGenerateReactiveMask(s.context, &d);
    const bool backend_error = fsr3_dx11::TakeError(&s.backend);
    if (code != FFX_OK || backend_error) {
        Print(g_log, "! FSR3: the reactive mask failed ( 0x%08X%s ), FSR is off until it is created again",
              static_cast<unsigned>(code), backend_error ? ", the DX11 backend error is above" : "");
        s.failed = true;
        return false;
    }
    return true;
}

bool SetTuning(int key, float value) {
    if (key < 0 || key >= kTuningCount)
        return false;
    g_tuning[key] = value;
    g_tuning_set[key] = true;
    return g_session.created ? ApplyTuning(key) : true;
}

int JitterPhaseCount(unsigned render_width, unsigned display_width) {
    if (!render_width || !display_width)
        return 0; // AMD divides by render_width / AMD ділить на render_width
    return ffxFsr3UpscalerGetJitterPhaseCount(static_cast<int32_t>(render_width),
                                              static_cast<int32_t>(display_width));
}

void JitterOffset(int index, int phase_count, float* x, float* y) {
    float jx = 0.0f;
    float jy = 0.0f;
    if (phase_count > 0) {
        index %= phase_count;
        if (index < 0)
            index += phase_count; // AMD's Halton index must not be negative / індекс Halton не від'ємний
        if (ffxFsr3UpscalerGetJitterOffset(&jx, &jy, index, phase_count) != FFX_OK) {
            jx = 0.0f;
            jy = 0.0f;
        }
    }
    if (x)
        *x = jx;
    if (y)
        *y = jy;
}

bool RenderSize(unsigned display_width, unsigned display_height, int quality_mode, unsigned* render_width,
                unsigned* render_height) {
    if (!render_width || !render_height || quality_mode < FFX_FSR3UPSCALER_QUALITY_MODE_NATIVEAA ||
        quality_mode > FFX_FSR3UPSCALER_QUALITY_MODE_ULTRA_PERFORMANCE)
        return false;
    uint32_t width = 0;
    uint32_t height = 0;
    if (ffxFsr3UpscalerGetRenderResolutionFromQualityMode(&width, &height, display_width, display_height,
                                                          static_cast<FfxFsr3UpscalerQualityMode>(quality_mode)) !=
        FFX_OK)
        return false;
    *render_width = width;
    *render_height = height;
    return width && height;
}

float UpscaleRatio(int quality_mode) {
    if (quality_mode < FFX_FSR3UPSCALER_QUALITY_MODE_NATIVEAA ||
        quality_mode > FFX_FSR3UPSCALER_QUALITY_MODE_ULTRA_PERFORMANCE)
        return 0.0f;
    return ffxFsr3UpscalerGetUpscaleRatioFromQualityMode(static_cast<FfxFsr3UpscalerQualityMode>(quality_mode));
}

void PurgeViews() {
    if (g_session.created)
        fsr3_dx11::PurgeViews(&g_session.backend);
}

unsigned long long GpuBytes() {
    if (!g_session.created)
        return 0;
    return fsr3_dx11::GpuBytes(&g_session.backend) + g_session.shared_bytes;
}
} // namespace r4_fsr3
