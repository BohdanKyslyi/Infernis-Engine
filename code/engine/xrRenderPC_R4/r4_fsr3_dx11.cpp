// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - our DX11 backend for the FSR 3.1.4
// upscaler of AMD FidelityFX SDK 1.1.4 (MIT), see r4_fsr3_dx11.h. How it works:
// - resources: AMD's table of 512 entries ( FFX_MAX_RESOURCE_COUNT ). Index 0 = AMD's null
//   resource. FSR's own textures ( "static" ) grow from 1, the engine textures of one dispatch
//   ( "dynamic" ) grow down from 511 and are dropped after the dispatch.
// - views of engine textures are kept in a small cache by ( texture, format ), so a frame does
//   not create views; a view unused for 8 dispatches is released.
// - GPU jobs are queued in a compact form and run in order on the engine's immediate context;
//   after each compute pass its SRVs and UAVs are unbound ( DX11 drops a view bound both ways ).
// - constant buffers: AMD stages the data, the backend copies it to one dynamic buffer per AMD
//   buffer id ( Map WRITE_DISCARD ), once per dispatch.
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - наш DX11-бекенд для апскейлера FSR 3.1.4
// з AMD FidelityFX SDK 1.1.4 (MIT), див. r4_fsr3_dx11.h. Як це працює:
// - ресурси: таблиця AMD на 512 записів ( FFX_MAX_RESOURCE_COUNT ). Індекс 0 - порожній ресурс AMD.
//   Власні текстури FSR ( "статичні" ) ростуть від 1, текстури рушія одного запуску ( "динамічні" )
//   ростуть униз від 511 і скидаються після запуску.
// - представлення ( view ) текстур рушія зберігаються в малому кеші за ( текстура, формат ), тож
//   кадр не створює представлень; представлення без використання 8 запусків звільняється.
// - завдання відеокарти стають у чергу в стислому вигляді й виконуються по черзі на негайному
//   контексті рушія; після кожного обчислювального проходу його SRV і UAV відв'язуються ( DX11
//   скидає представлення, прив'язане в обидва боки ).
// - буфери констант: AMD готує дані, бекенд копіює їх в один динамічний буфер на кожен
//   ідентифікатор буфера AMD ( Map WRITE_DISCARD ), один раз за запуск.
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
#include <wchar.h>

#include "r4_fsr3_dx11.h"
#include "r4_fsr3_dx11_shaders.h"

namespace fsr3_dx11 {
namespace {
const unsigned kResourceCount = FFX_MAX_RESOURCE_COUNT;
const unsigned kMaxMips = 16;            // UAV per mip ( FSR uses mips 0-5 ) / UAV на mip ( FSR - mip 0-5 )
const unsigned kMaxJobs = FFX_MAX_GPU_JOBS;
const unsigned kMaxSrvSlots = 16;        // our shaders use t0-t8 / наші шейдери - t0-t8
const unsigned kMaxUavSlots = D3D11_PS_CS_UAV_REGISTER_COUNT; // u0-u7 at feature level 11_0
const unsigned kMaxCbSlots = D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
const unsigned kMaxCbIds = 8;            // AMD constant buffer ids ( FSR3: 4 ) / ідентифікатори AMD
const unsigned kMaxPipelines = 32;       // FSR3 makes 11 / FSR3 створює 11
const unsigned kViewCacheSize = 64;
const unsigned kViewCacheAge = 8;        // dispatches / запусків
const unsigned kStagingSize = 64 * 1024;
const unsigned kStagingAlign = 256;
const unsigned kMaxLoggedErrors = 32;

enum Kind : unsigned char { kFree = 0, kStatic, kDynamic, kReserved };

struct Resource {
    Kind kind;
    bool aliasable;
    ID3D11Resource* resource;                 // static: ours; dynamic: the engine's ( borrowed )
    ID3D11ShaderResourceView* srv;            // static only, all mips
    ID3D11UnorderedAccessView* uav[kMaxMips]; // static only, one per mip
    unsigned uav_count;
    unsigned long long bytes;                 // static only, estimate
    FfxResourceDescription desc;
    FfxResourceStates state;
};

struct CachedView {
    ID3D11Resource* resource; // own reference ( AddRef ) / власне посилання ( AddRef )
    FfxSurfaceFormat format;
    ID3D11ShaderResourceView* srv;
    ID3D11UnorderedAccessView* uav;
    unsigned last_use;
};

struct Pipeline {
    bool used;
    ID3D11ComputeShader* shader;
    ID3D11SamplerState* samplers[FFX_MAX_SAMPLERS];
    unsigned sampler_count;
    const fsr3_dx11_shaders::Blob* blob;
};

struct Job {
    FfxGpuJobType type;
    int target; // CLEAR_FLOAT
    float color[4];
    int src; // COPY
    int dst;
    Pipeline* pipeline; // COMPUTE
    unsigned groups[3];
    unsigned srv_count;
    unsigned srv_slot[kMaxSrvSlots];
    int srv_res[kMaxSrvSlots];
    unsigned uav_count;
    unsigned uav_slot[kMaxUavSlots];
    int uav_res[kMaxUavSlots];
    unsigned uav_mip[kMaxUavSlots];
    unsigned cb_count;
    unsigned cb_slot[FFX_MAX_NUM_CONST_BUFFERS];
    unsigned cb_id[FFX_MAX_NUM_CONST_BUFFERS];
    const uint32_t* cb_data[FFX_MAX_NUM_CONST_BUFFERS];
    unsigned cb_words[FFX_MAX_NUM_CONST_BUFFERS];
    unsigned cb_size[FFX_MAX_NUM_CONST_BUFFERS]; // declared in the shader / оголошено в шейдері
};

struct ConstantBuffer {
    ID3D11Buffer* buffer;
    unsigned size;
    bool valid;           // uploaded in this ExecuteGpuJobs / завантажено в цьому ExecuteGpuJobs
    const void* uploaded; // staged data copied last / дані, скопійовані останніми
};

struct Backend {
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    LogFunc log;
    bool lanczos_table; // waves 32..64 reported / повідомлено хвилі 32..64
    bool effect_context;
    bool error;
    unsigned logged;
    unsigned dispatch;
    unsigned next_static;
    unsigned next_dynamic;
    unsigned job_count;
    unsigned staging_offset;
    unsigned long long bytes_total;
    unsigned long long bytes_aliasable;
    Resource resources[kResourceCount];
    CachedView views[kViewCacheSize];
    Pipeline pipelines[kMaxPipelines];
    ConstantBuffer cbs[kMaxCbIds];
    Job jobs[kMaxJobs];
    alignas(16) unsigned char staging[kStagingSize];
};

template <class T> void SafeRelease(T*& object) {
    if (object) {
        object->Release();
        object = nullptr;
    }
}

Backend* GetBackend(FfxInterface* iface) {
    return iface ? static_cast<Backend*>(iface->scratchBuffer) : nullptr;
}

// Logs an error once per backend up to kMaxLoggedErrors and marks the backend failed.
// Пише помилку в журнал ( до kMaxLoggedErrors на бекенд ) і позначає бекенд як збійний.
void Fail(Backend* b, const char* format, ...) {
    b->error = true;
    if (!b->log || b->logged >= kMaxLoggedErrors)
        return;
    ++b->logged;
    char text[512] = "! FSR3 DX11: ";
    const size_t prefix = strlen(text);
    va_list args;
    va_start(args, format);
    _vsnprintf_s(text + prefix, sizeof(text) - prefix, _TRUNCATE, format, args);
    va_end(args);
    b->log(text);
}

struct FormatPair {
    FfxSurfaceFormat ffx;
    DXGI_FORMAT dxgi;
};

// AMD's formats ( ffx_types.h ) and their DXGI names.
// Формати AMD ( ffx_types.h ) і їхні назви DXGI.
const FormatPair kFormats[] = {
    {FFX_SURFACE_FORMAT_R32G32B32A32_TYPELESS, DXGI_FORMAT_R32G32B32A32_TYPELESS},
    {FFX_SURFACE_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32B32A32_UINT},
    {FFX_SURFACE_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT},
    {FFX_SURFACE_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT},
    {FFX_SURFACE_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT},
    {FFX_SURFACE_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT},
    {FFX_SURFACE_FORMAT_R8_UINT, DXGI_FORMAT_R8_UINT},
    {FFX_SURFACE_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT},
    {FFX_SURFACE_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_TYPELESS},
    {FFX_SURFACE_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM},
    {FFX_SURFACE_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_SNORM},
    {FFX_SURFACE_FORMAT_R8G8B8A8_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
    {FFX_SURFACE_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_TYPELESS},
    {FFX_SURFACE_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM},
    {FFX_SURFACE_FORMAT_B8G8R8A8_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB},
    {FFX_SURFACE_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT},
    {FFX_SURFACE_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM},
    {FFX_SURFACE_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16_FLOAT},
    {FFX_SURFACE_FORMAT_R16G16_UINT, DXGI_FORMAT_R16G16_UINT},
    {FFX_SURFACE_FORMAT_R16G16_SINT, DXGI_FORMAT_R16G16_SINT},
    {FFX_SURFACE_FORMAT_R16_FLOAT, DXGI_FORMAT_R16_FLOAT},
    {FFX_SURFACE_FORMAT_R16_UINT, DXGI_FORMAT_R16_UINT},
    {FFX_SURFACE_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UNORM},
    {FFX_SURFACE_FORMAT_R16_SNORM, DXGI_FORMAT_R16_SNORM},
    {FFX_SURFACE_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM},
    {FFX_SURFACE_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_UNORM},
    {FFX_SURFACE_FORMAT_R8G8_UINT, DXGI_FORMAT_R8G8_UINT},
    {FFX_SURFACE_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT},
    {FFX_SURFACE_FORMAT_R9G9B9E5_SHAREDEXP, DXGI_FORMAT_R9G9B9E5_SHAREDEXP},
    {FFX_SURFACE_FORMAT_R16G16B16A16_TYPELESS, DXGI_FORMAT_R16G16B16A16_TYPELESS},
    {FFX_SURFACE_FORMAT_R32G32_TYPELESS, DXGI_FORMAT_R32G32_TYPELESS},
    {FFX_SURFACE_FORMAT_R10G10B10A2_TYPELESS, DXGI_FORMAT_R10G10B10A2_TYPELESS},
    {FFX_SURFACE_FORMAT_R16G16_TYPELESS, DXGI_FORMAT_R16G16_TYPELESS},
    {FFX_SURFACE_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_TYPELESS},
    {FFX_SURFACE_FORMAT_R8_TYPELESS, DXGI_FORMAT_R8_TYPELESS},
    {FFX_SURFACE_FORMAT_R8G8_TYPELESS, DXGI_FORMAT_R8G8_TYPELESS},
    {FFX_SURFACE_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_TYPELESS},
};

bool IsTypeless(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R32G32B32_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R32G32_TYPELESS:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R16G16_TYPELESS:
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_R8G8_TYPELESS:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        return true;
    default:
        return false;
    }
}

// Typed depth formats: DX11 cannot read them in a shader ( no views at all ).
// Типізовані формати глибини: DX11 не може читати їх у шейдері ( жодних представлень ).
bool IsTypedDepth(DXGI_FORMAT format) {
    return format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT || format == DXGI_FORMAT_D32_FLOAT ||
           format == DXGI_FORMAT_D24_UNORM_S8_UINT || format == DXGI_FORMAT_D16_UNORM;
}

// The view format of a typeless texture when the caller gives none. Depth storage gets its depth
// reading format ( R24G8 -> R24_UNORM_X8, R32G8X24 -> R32_FLOAT_X8X24, R16 depth -> R16_UNORM ).
// Формат представлення текстури без типу, коли той, хто викликає, його не дав. Сховище глибини
// отримує формат читання глибини ( R24G8 -> R24_UNORM_X8, R32G8X24 -> R32_FLOAT_X8X24, R16 -> R16_UNORM ).
DXGI_FORMAT TypedFormat(DXGI_FORMAT format, bool depth) {
    switch (format) {
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case DXGI_FORMAT_R32G32B32_TYPELESS:
        return DXGI_FORMAT_R32G32B32_FLOAT;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R32G32_TYPELESS:
        return DXGI_FORMAT_R32G32_FLOAT;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_R16G16_TYPELESS:
        return DXGI_FORMAT_R16G16_FLOAT;
    case DXGI_FORMAT_R32_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R24G8_TYPELESS:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R8G8_TYPELESS:
        return DXGI_FORMAT_R8G8_UNORM;
    case DXGI_FORMAT_R16_TYPELESS:
        return depth ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R16_FLOAT;
    case DXGI_FORMAT_R8_TYPELESS:
        return DXGI_FORMAT_R8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        return DXGI_FORMAT_B8G8R8X8_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

// UAVs cannot use sRGB formats.
// UAV не можуть мати формати sRGB.
DXGI_FORMAT WithoutSrgb(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8X8_UNORM;
    default:
        return format;
    }
}

// A typed texture: views must use its own format. A typeless one: the caller's format, else
// TypedFormat. DXGI_FORMAT_UNKNOWN = no view is possible.
// Типізована текстура: представлення мають її власний формат. Без типу: формат від того, хто
// викликає, інакше TypedFormat. DXGI_FORMAT_UNKNOWN = представлення неможливе.
DXGI_FORMAT ViewFormat(const D3D11_TEXTURE2D_DESC& td, FfxSurfaceFormat format, bool uav) {
    if (IsTypedDepth(td.Format))
        return DXGI_FORMAT_UNKNOWN;
    const bool depth = (td.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0;
    if (td.Format == DXGI_FORMAT_R24G8_TYPELESS || td.Format == DXGI_FORMAT_R32G8X24_TYPELESS)
        return uav ? DXGI_FORMAT_UNKNOWN : TypedFormat(td.Format, depth);
    DXGI_FORMAT result = td.Format;
    if (IsTypeless(td.Format)) {
        result = static_cast<DXGI_FORMAT>(DxgiFromFormat(format));
        if (result == DXGI_FORMAT_UNKNOWN || IsTypeless(result))
            result = TypedFormat(td.Format, depth);
    }
    return uav ? WithoutSrgb(result) : result;
}

unsigned BytesPerPixel(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R32G32B32A32_UINT:
    case DXGI_FORMAT_R32G32B32A32_SINT:
        return 16;
    case DXGI_FORMAT_R32G32B32_TYPELESS:
    case DXGI_FORMAT_R32G32B32_FLOAT:
    case DXGI_FORMAT_R32G32B32_UINT:
    case DXGI_FORMAT_R32G32B32_SINT:
        return 12;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_UINT:
    case DXGI_FORMAT_R16G16B16A16_SNORM:
    case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R32G32_TYPELESS:
    case DXGI_FORMAT_R32G32_FLOAT:
    case DXGI_FORMAT_R32G32_UINT:
    case DXGI_FORMAT_R32G32_SINT:
        return 8;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UINT:
    case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UINT:
    case DXGI_FORMAT_R8G8B8A8_SNORM:
    case DXGI_FORMAT_R8G8B8A8_SINT:
    case DXGI_FORMAT_R16G16_TYPELESS:
    case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R16G16_UNORM:
    case DXGI_FORMAT_R16G16_UINT:
    case DXGI_FORMAT_R16G16_SNORM:
    case DXGI_FORMAT_R16G16_SINT:
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_R32_FLOAT:
    case DXGI_FORMAT_R32_UINT:
    case DXGI_FORMAT_R32_SINT:
    case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return 4;
    case DXGI_FORMAT_R8G8_TYPELESS:
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R8G8_UINT:
    case DXGI_FORMAT_R8G8_SNORM:
    case DXGI_FORMAT_R8G8_SINT:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R16_FLOAT:
    case DXGI_FORMAT_R16_UNORM:
    case DXGI_FORMAT_R16_UINT:
    case DXGI_FORMAT_R16_SNORM:
    case DXGI_FORMAT_R16_SINT:
        return 2;
    case DXGI_FORMAT_R8_TYPELESS:
    case DXGI_FORMAT_R8_UNORM:
    case DXGI_FORMAT_R8_UINT:
    case DXGI_FORMAT_R8_SNORM:
    case DXGI_FORMAT_R8_SINT:
        return 1;
    default:
        return 0;
    }
}

// Creates a 2D texture for an AMD description. Initial data ( AMD's VALUE / BUFFER ) fills mip 0;
// DX11 takes it at creation, so no upload copy and no copy job are needed. "context" is used
// only for a texture with several mips and initial data ( none in FSR3 ).
// Створює 2D-текстуру за описом AMD. Початкові дані ( VALUE / BUFFER AMD ) заповнюють mip 0;
// DX11 бере їх під час створення, тож копія для завантаження й завдання копіювання не потрібні.
// "context" потрібен лише для текстури з кількома mip і початковими даними ( у FSR3 таких немає ).
ID3D11Texture2D* MakeTexture(ID3D11Device* device, ID3D11DeviceContext* context,
                             const FfxCreateResourceDescription& desc, unsigned long long* bytes,
                             const char** why) {
    const FfxResourceDescription& rd = desc.resourceDescription;
    if (rd.type != FFX_RESOURCE_TYPE_TEXTURE2D) {
        *why = "only 2D textures are supported";
        return nullptr;
    }
    const DXGI_FORMAT format = static_cast<DXGI_FORMAT>(DxgiFromFormat(rd.format));
    const unsigned bpp = BytesPerPixel(format);
    if (format == DXGI_FORMAT_UNKNOWN || IsTypeless(format) || !bpp) {
        *why = "the format has no typed DXGI format";
        return nullptr;
    }
    if (!rd.width || !rd.height) {
        *why = "zero size";
        return nullptr;
    }
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = rd.width;
    td.Height = rd.height;
    td.MipLevels = rd.mipCount; // 0 = full chain ( SPD mips ) / 0 = повний ланцюжок ( mip SPD )
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (rd.usage & FFX_RESOURCE_USAGE_UAV)
        td.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;

    const UINT pitch = rd.width * bpp;
    unsigned char* init = nullptr;
    if (desc.initData.type == FFX_RESOURCE_INIT_DATA_TYPE_VALUE ||
        desc.initData.type == FFX_RESOURCE_INIT_DATA_TYPE_BUFFER) {
        const size_t total = static_cast<size_t>(pitch) * rd.height;
        init = static_cast<unsigned char*>(calloc(1, total));
        if (!init) {
            *why = "out of memory for the initial data";
            return nullptr;
        }
        if (desc.initData.type == FFX_RESOURCE_INIT_DATA_TYPE_VALUE)
            memset(init, desc.initData.value, total);
        else if (desc.initData.buffer)
            memcpy(init, desc.initData.buffer,
                   desc.initData.size < total ? desc.initData.size : total);
    }

    ID3D11Texture2D* texture = nullptr;
    HRESULT hr = S_OK;
    if (init && td.MipLevels == 1) {
        D3D11_SUBRESOURCE_DATA data = {};
        data.pSysMem = init;
        data.SysMemPitch = pitch;
        hr = device->CreateTexture2D(&td, &data, &texture);
    } else {
        hr = device->CreateTexture2D(&td, nullptr, &texture);
        if (SUCCEEDED(hr) && init) {
            if (context)
                context->UpdateSubresource(texture, 0, nullptr, init, pitch, 0);
            else {
                SafeRelease(texture);
                hr = E_FAIL;
            }
        }
    }
    free(init);
    if (FAILED(hr) || !texture) {
        SafeRelease(texture);
        *why = "CreateTexture2D failed";
        return nullptr;
    }
    if (bytes) {
        D3D11_TEXTURE2D_DESC real;
        texture->GetDesc(&real);
        unsigned long long total = 0;
        for (UINT mip = 0; mip < real.MipLevels; ++mip) {
            const UINT w = (real.Width >> mip) ? (real.Width >> mip) : 1;
            const UINT h = (real.Height >> mip) ? (real.Height >> mip) : 1;
            total += static_cast<unsigned long long>(w) * h * bpp;
        }
        *bytes = total;
    }
    return texture;
}

Resource* FindResource(Backend* b, int index) {
    if (index <= 0 || index >= static_cast<int>(kResourceCount))
        return nullptr;
    Resource* r = &b->resources[index];
    return (r->kind == kStatic || r->kind == kDynamic) ? r : nullptr;
}

void ReleaseResource(Backend* b, Resource& r) {
    if (r.kind == kStatic) {
        SafeRelease(r.srv);
        for (unsigned mip = 0; mip < kMaxMips; ++mip)
            SafeRelease(r.uav[mip]);
        SafeRelease(r.resource);
        b->bytes_total -= r.bytes;
        if (r.aliasable)
            b->bytes_aliasable -= r.bytes;
    }
    memset(&r, 0, sizeof(r));
}

bool MakeStaticViews(Backend* b, Resource& r, ID3D11Texture2D* texture, const wchar_t* name) {
    D3D11_TEXTURE2D_DESC td;
    texture->GetDesc(&td);
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = td.Format;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MostDetailedMip = 0;
    sd.Texture2D.MipLevels = td.MipLevels;
    HRESULT hr = b->device->CreateShaderResourceView(texture, &sd, &r.srv);
    if (FAILED(hr)) {
        Fail(b, "CreateShaderResourceView failed for %ls ( 0x%08lX )", name, hr);
        return false;
    }
    if (td.BindFlags & D3D11_BIND_UNORDERED_ACCESS) {
        r.uav_count = td.MipLevels < kMaxMips ? td.MipLevels : kMaxMips;
        for (unsigned mip = 0; mip < r.uav_count; ++mip) {
            D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {};
            ud.Format = td.Format;
            ud.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
            ud.Texture2D.MipSlice = mip;
            hr = b->device->CreateUnorderedAccessView(texture, &ud, &r.uav[mip]);
            if (FAILED(hr)) {
                Fail(b, "CreateUnorderedAccessView failed for %ls mip %u ( 0x%08lX )", name, mip, hr);
                return false;
            }
        }
    }
    return true;
}

// A 2D engine texture with one sample and one array slice, or null with an error.
// 2D-текстура рушія з одним семплом і одним шаром масиву, або null з помилкою.
ID3D11Texture2D* EngineTexture(Backend* b, ID3D11Resource* resource, D3D11_TEXTURE2D_DESC* td) {
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    resource->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        Fail(b, "an engine resource is not a 2D texture ( dimension %d )", static_cast<int>(dimension));
        return nullptr;
    }
    ID3D11Texture2D* texture = static_cast<ID3D11Texture2D*>(resource);
    texture->GetDesc(td);
    if (td->SampleDesc.Count != 1 || td->ArraySize != 1) {
        Fail(b, "an engine texture %ux%u has %u samples and %u slices ( FSR needs 1 and 1 )",
             td->Width, td->Height, td->SampleDesc.Count, td->ArraySize);
        return nullptr;
    }
    return texture;
}

ID3D11ShaderResourceView* MakeEngineSrv(Backend* b, ID3D11Resource* resource, FfxSurfaceFormat format) {
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D* texture = EngineTexture(b, resource, &td);
    if (!texture)
        return nullptr;
    if (!(td.BindFlags & D3D11_BIND_SHADER_RESOURCE)) {
        Fail(b, "an engine texture %ux%u ( DXGI format %u ) cannot be read by shaders", td.Width,
             td.Height, static_cast<unsigned>(td.Format));
        return nullptr;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    sd.Format = ViewFormat(td, format, false);
    if (sd.Format == DXGI_FORMAT_UNKNOWN) {
        Fail(b, "no shader view format for DXGI format %u", static_cast<unsigned>(td.Format));
        return nullptr;
    }
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MostDetailedMip = 0;
    sd.Texture2D.MipLevels = td.MipLevels;
    ID3D11ShaderResourceView* srv = nullptr;
    const HRESULT hr = b->device->CreateShaderResourceView(texture, &sd, &srv);
    if (FAILED(hr)) {
        Fail(b, "CreateShaderResourceView failed for an engine texture ( 0x%08lX, DXGI format %u, view %u )",
             hr, static_cast<unsigned>(td.Format), static_cast<unsigned>(sd.Format));
        return nullptr;
    }
    return srv;
}

ID3D11UnorderedAccessView* MakeEngineUav(Backend* b, ID3D11Resource* resource, FfxSurfaceFormat format) {
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D* texture = EngineTexture(b, resource, &td);
    if (!texture)
        return nullptr;
    if (!(td.BindFlags & D3D11_BIND_UNORDERED_ACCESS)) {
        Fail(b, "an engine texture %ux%u ( DXGI format %u ) has no UAV bind flag", td.Width, td.Height,
             static_cast<unsigned>(td.Format));
        return nullptr;
    }
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {};
    ud.Format = ViewFormat(td, format, true);
    if (ud.Format == DXGI_FORMAT_UNKNOWN) {
        Fail(b, "no UAV format for DXGI format %u", static_cast<unsigned>(td.Format));
        return nullptr;
    }
    ud.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    ud.Texture2D.MipSlice = 0;
    ID3D11UnorderedAccessView* uav = nullptr;
    const HRESULT hr = b->device->CreateUnorderedAccessView(texture, &ud, &uav);
    if (FAILED(hr)) {
        Fail(b, "CreateUnorderedAccessView failed for an engine texture ( 0x%08lX, DXGI format %u, view %u )",
             hr, static_cast<unsigned>(td.Format), static_cast<unsigned>(ud.Format));
        return nullptr;
    }
    return uav;
}

void ReleaseView(CachedView& view) {
    SafeRelease(view.srv);
    SafeRelease(view.uav);
    SafeRelease(view.resource);
    view.format = FFX_SURFACE_FORMAT_UNKNOWN;
    view.last_use = 0;
}

void PurgeViewCache(Backend* b, bool all) {
    for (unsigned i = 0; i < kViewCacheSize; ++i) {
        CachedView& view = b->views[i];
        if (view.resource && (all || b->dispatch - view.last_use > kViewCacheAge))
            ReleaseView(view);
    }
}

// The cache entry of an engine texture; a full cache drops its least recently used entry.
// Запис кешу для текстури рушія; повний кеш скидає запис, який використовувався найдавніше.
CachedView& FindView(Backend* b, const Resource& r) {
    CachedView* empty = nullptr;
    CachedView* oldest = nullptr;
    for (unsigned i = 0; i < kViewCacheSize; ++i) {
        CachedView& view = b->views[i];
        if (!view.resource) {
            if (!empty)
                empty = &view;
            continue;
        }
        if (view.resource == r.resource && view.format == r.desc.format) {
            view.last_use = b->dispatch;
            return view;
        }
        if (!oldest || view.last_use < oldest->last_use)
            oldest = &view;
    }
    CachedView& view = empty ? *empty : *oldest;
    ReleaseView(view);
    view.resource = r.resource;
    view.resource->AddRef();
    view.format = r.desc.format;
    view.last_use = b->dispatch;
    return view;
}

ID3D11ShaderResourceView* ResolveSrv(Backend* b, int index) {
    if (index == 0)
        return nullptr; // AMD's null resource: the shader reads zeros / шейдер читає нулі
    Resource* r = FindResource(b, index);
    if (!r) {
        Fail(b, "a shader input uses resource %d, which does not exist", index);
        return nullptr;
    }
    if (r->kind == kStatic)
        return r->srv;
    CachedView& view = FindView(b, *r);
    if (!view.srv)
        view.srv = MakeEngineSrv(b, view.resource, view.format);
    return view.srv;
}

ID3D11UnorderedAccessView* ResolveUav(Backend* b, int index, unsigned mip) {
    if (index == 0)
        return nullptr;
    Resource* r = FindResource(b, index);
    if (!r) {
        Fail(b, "a shader output uses resource %d, which does not exist", index);
        return nullptr;
    }
    if (r->kind == kStatic) {
        if (mip < r->uav_count)
            return r->uav[mip];
        Fail(b, "resource %d has no UAV for mip %u", index, mip);
        return nullptr;
    }
    if (mip != 0) {
        Fail(b, "an engine texture is written at mip %u ( only mip 0 is supported )", mip);
        return nullptr;
    }
    CachedView& view = FindView(b, *r);
    if (!view.uav)
        view.uav = MakeEngineUav(b, view.resource, view.format);
    return view.uav;
}

ID3D11Buffer* UploadConstants(Backend* b, unsigned id, const uint32_t* data, unsigned words,
                              unsigned declared) {
    if (id >= kMaxCbIds) {
        Fail(b, "constant buffer id %u is out of range", id);
        return nullptr;
    }
    ConstantBuffer& cb = b->cbs[id];
    const unsigned bytes = words * 4u;
    unsigned need = bytes > declared ? bytes : declared;
    need = (need + 15u) & ~15u;
    if (!need)
        need = 16;
    if (need > 65536) {
        Fail(b, "constant buffer %u needs %u bytes ( DX11 allows 65536 )", id, need);
        return nullptr;
    }
    if (!cb.buffer || cb.size < need) {
        SafeRelease(cb.buffer);
        cb.size = 0;
        cb.valid = false;
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = need;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        const HRESULT hr = b->device->CreateBuffer(&bd, nullptr, &cb.buffer);
        if (FAILED(hr)) {
            Fail(b, "CreateBuffer failed for constant buffer %u ( 0x%08lX )", id, hr);
            return nullptr;
        }
        cb.size = need;
    }
    if (!cb.valid || cb.uploaded != data) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT hr = b->context->Map(cb.buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(hr)) {
            Fail(b, "Map failed for constant buffer %u ( 0x%08lX )", id, hr);
            return nullptr;
        }
        memset(mapped.pData, 0, cb.size);
        if (data && bytes)
            memcpy(mapped.pData, data, bytes);
        b->context->Unmap(cb.buffer, 0);
        cb.valid = true;
        cb.uploaded = data;
    }
    return cb.buffer;
}

void ReleasePipeline(Pipeline& p) {
    SafeRelease(p.shader);
    for (unsigned i = 0; i < FFX_MAX_SAMPLERS; ++i)
        SafeRelease(p.samplers[i]);
    memset(&p, 0, sizeof(p));
}

void ReleaseObjects(Backend* b) {
    for (unsigned i = 0; i < kResourceCount; ++i)
        ReleaseResource(b, b->resources[i]);
    PurgeViewCache(b, true);
    for (unsigned i = 0; i < kMaxPipelines; ++i)
        ReleasePipeline(b->pipelines[i]);
    for (unsigned i = 0; i < kMaxCbIds; ++i) {
        SafeRelease(b->cbs[i].buffer);
        memset(&b->cbs[i], 0, sizeof(b->cbs[i]));
    }
    b->job_count = 0;
    b->bytes_total = 0;
    b->bytes_aliasable = 0;
}

const fsr3_dx11_shaders::Blob* FindBlob(FfxPass pass, uint32_t options) {
    for (const fsr3_dx11_shaders::Permutation& p : fsr3_dx11_shaders::permutations)
        if (p.pass == pass && p.options == options)
            return &fsr3_dx11_shaders::blobs[p.blob];
    return nullptr;
}

D3D11_FILTER SamplerFilter(FfxFilterType filter) {
    switch (filter) {
    case FFX_FILTER_TYPE_MINMAGMIP_LINEAR:
        return D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    case FFX_FILTER_TYPE_MINMAGLINEARMIP_POINT:
        return D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    default:
        return D3D11_FILTER_MIN_MAG_MIP_POINT;
    }
}

D3D11_TEXTURE_ADDRESS_MODE SamplerAddress(FfxAddressMode mode) {
    switch (mode) {
    case FFX_ADDRESS_MODE_WRAP:
        return D3D11_TEXTURE_ADDRESS_WRAP;
    case FFX_ADDRESS_MODE_MIRROR:
        return D3D11_TEXTURE_ADDRESS_MIRROR;
    case FFX_ADDRESS_MODE_BORDER:
        return D3D11_TEXTURE_ADDRESS_BORDER;
    case FFX_ADDRESS_MODE_MIRROR_ONCE:
        return D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
    default:
        return D3D11_TEXTURE_ADDRESS_CLAMP;
    }
}

void CopyName(wchar_t (&destination)[FFX_RESOURCE_NAME_SIZE], const char* source) {
    unsigned i = 0;
    for (; source && source[i] && i + 1 < FFX_RESOURCE_NAME_SIZE; ++i)
        destination[i] = static_cast<wchar_t>(static_cast<unsigned char>(source[i]));
    destination[i] = 0;
}

// AMD's host matches bindings by name ( patchResourceBindings ); slotIndex is our DX11 register.
// Код AMD зіставляє прив'язки за назвою ( patchResourceBindings ); slotIndex - наш регістр DX11.
void FillBindings(FfxResourceBinding* out, const fsr3_dx11_shaders::Binding* in, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        out[i].slotIndex = in[i].slot;
        out[i].arrayIndex = 0;
        out[i].resourceIdentifier = 0;
        CopyName(out[i].name, in[i].name);
    }
}

bool BindingsFit(const fsr3_dx11_shaders::Binding* list, unsigned count, unsigned limit) {
    for (unsigned i = 0; i < count; ++i)
        if (list[i].slot >= limit)
            return false;
    return true;
}

void RunClear(Backend* b, const Job& j) {
    Resource* r = FindResource(b, j.target);
    if (!r) {
        Fail(b, "a clear job uses resource %d, which does not exist", j.target);
        return;
    }
    ID3D11UnorderedAccessView* uav = nullptr;
    if (r->kind == kStatic)
        uav = r->uav_count ? r->uav[0] : nullptr;
    else {
        CachedView& view = FindView(b, *r);
        if (!view.uav)
            view.uav = MakeEngineUav(b, view.resource, view.format);
        uav = view.uav;
    }
    if (!uav) {
        Fail(b, "a clear job target ( resource %d ) has no UAV", j.target);
        return;
    }
    // The float values go in as their bit patterns ( the rule of AMD's DX12 backend ): FSR's
    // previous-depth texture is R32_UINT and expects the bits of 1.0f; every other FSR clear is
    // 0 or a 32-bit float texture.
    // Значення float записуються як їхні біти ( правило DX12-бекенда AMD ): текстура попередньої
    // глибини FSR - R32_UINT і чекає біти 1.0f; кожне інше очищення FSR - 0 або текстура float 32 біти.
    UINT bits[4];
    memcpy(bits, j.color, sizeof(bits));
    b->context->ClearUnorderedAccessViewUint(uav, bits);
}

void RunCopy(Backend* b, const Job& j) {
    Resource* source = FindResource(b, j.src);
    Resource* destination = FindResource(b, j.dst);
    if (!source || !destination || !source->resource || !destination->resource) {
        Fail(b, "a copy job uses resources %d -> %d, which do not exist", j.src, j.dst);
        return;
    }
    b->context->CopyResource(destination->resource, source->resource);
}

void RunCompute(Backend* b, const Job& j, unsigned* cb_slots, unsigned* sampler_slots) {
    static const UINT kKeepCounts[kMaxUavSlots] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu,
                                                   0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
    ID3D11DeviceContext* ctx = b->context;
    const Pipeline* p = j.pipeline;
    if (!p->used || !p->shader) {
        Fail(b, "a compute job uses a released pipeline");
        return;
    }
    ID3D11ShaderResourceView* srvs[kMaxSrvSlots] = {};
    unsigned srv_end = 0;
    for (unsigned i = 0; i < j.srv_count; ++i) {
        srvs[j.srv_slot[i]] = ResolveSrv(b, j.srv_res[i]);
        if (j.srv_slot[i] + 1 > srv_end)
            srv_end = j.srv_slot[i] + 1;
    }
    ID3D11UnorderedAccessView* uavs[kMaxUavSlots] = {};
    unsigned uav_end = 0;
    for (unsigned i = 0; i < j.uav_count; ++i) {
        uavs[j.uav_slot[i]] = ResolveUav(b, j.uav_res[i], j.uav_mip[i]);
        if (j.uav_slot[i] + 1 > uav_end)
            uav_end = j.uav_slot[i] + 1;
    }
    for (unsigned i = 0; i < j.cb_count; ++i) {
        ID3D11Buffer* buffer = UploadConstants(b, j.cb_id[i], j.cb_data[i], j.cb_words[i], j.cb_size[i]);
        ctx->CSSetConstantBuffers(j.cb_slot[i], 1, &buffer);
        if (j.cb_slot[i] + 1 > *cb_slots)
            *cb_slots = j.cb_slot[i] + 1;
    }
    if (p->sampler_count) {
        ctx->CSSetSamplers(0, p->sampler_count, p->samplers);
        if (p->sampler_count > *sampler_slots)
            *sampler_slots = p->sampler_count;
    }
    ctx->CSSetShader(p->shader, nullptr, 0);
    if (uav_end)
        ctx->CSSetUnorderedAccessViews(0, uav_end, uavs, kKeepCounts);
    if (srv_end)
        ctx->CSSetShaderResources(0, srv_end, srvs);
    ctx->Dispatch(j.groups[0], j.groups[1], j.groups[2]);
    // The next pass may read what this pass wrote: DX11 sets a view to null when its texture is
    // still bound the other way, so both lists are emptied here.
    // Наступний прохід може читати те, що записав цей: DX11 обнуляє представлення, коли його
    // текстура ще прив'язана в інший бік, тому обидва списки тут очищуються.
    ID3D11ShaderResourceView* null_srvs[kMaxSrvSlots] = {};
    ID3D11UnorderedAccessView* null_uavs[kMaxUavSlots] = {};
    if (srv_end)
        ctx->CSSetShaderResources(0, srv_end, null_srvs);
    if (uav_end)
        ctx->CSSetUnorderedAccessViews(0, uav_end, null_uavs, kKeepCounts);
}

// ---- FfxInterface functions / функції FfxInterface ----

FfxVersionNumber GetSdkVersion(FfxInterface*) {
    return FFX_SDK_MAKE_VERSION(FFX_SDK_VERSION_MAJOR, FFX_SDK_VERSION_MINOR, FFX_SDK_VERSION_PATCH);
}

FfxErrorCode GetEffectGpuMemoryUsage(FfxInterface* iface, FfxUInt32, FfxEffectMemoryUsage* usage) {
    Backend* b = GetBackend(iface);
    if (!b || !usage)
        return FFX_ERROR_INVALID_POINTER;
    usage->totalUsageInBytes = b->bytes_total;
    usage->aliasableUsageInBytes = b->bytes_aliasable;
    return FFX_OK;
}

FfxErrorCode CreateBackendContext(FfxInterface* iface, FfxEffect effect, FfxEffectBindlessConfig*,
                                  FfxUInt32* id) {
    Backend* b = GetBackend(iface);
    if (!b || !id)
        return FFX_ERROR_INVALID_POINTER;
    if (effect != FFX_EFFECT_FSR3UPSCALER) {
        Fail(b, "effect %d is not supported ( the FSR3 upscaler only )", static_cast<int>(effect));
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    if (b->effect_context) {
        Fail(b, "a second effect context is not supported");
        return FFX_ERROR_OUT_OF_MEMORY;
    }
    b->effect_context = true;
    b->next_static = 1; // index 0 = AMD's null resource / індекс 0 - порожній ресурс AMD
    b->next_dynamic = kResourceCount - 1;
    *id = 0;
    return FFX_OK;
}

// Our shaders are cs_5_0 without wave operations and without 16-bit math. AMD's host picks the
// shader permutations from these values: the Lanczos table only with waves 32..64 ( lanczos_table ),
// no wave64 ( needs shader model 6.6 ), no FP16. The wave numbers have no other use in AMD's code.
// Наші шейдери - cs_5_0 без хвильових операцій і без 16-бітної математики. Код AMD вибирає варіанти
// шейдерів за цими значеннями: таблиця Ланцоша лише з хвилями 32..64 ( lanczos_table ), без wave64
// ( потрібна модель шейдерів 6.6 ), без FP16. Інакше код AMD числа хвиль не використовує.
FfxErrorCode GetDeviceCapabilities(FfxInterface* iface, FfxDeviceCapabilities* caps) {
    if (!caps)
        return FFX_ERROR_INVALID_POINTER;
    const Backend* b = GetBackend(iface);
    memset(caps, 0, sizeof(*caps));
    caps->maximumSupportedShaderModel = FFX_SHADER_MODEL_5_1;
    caps->waveLaneCountMin = 32;
    caps->waveLaneCountMax = (b && b->lanczos_table) ? 64 : 32;
    caps->fp16Supported = false;
    return FFX_OK;
}

// True for an AMD video card ( the PCI vendor of the device's DXGI adapter is 0x1002 ).
// True для відеокарти AMD ( PCI-виробник адаптера DXGI цього пристрою - 0x1002 ).
bool AmdAdapter(ID3D11Device* device) {
    IDXGIDevice* dxgi = nullptr;
    if (FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi))) || !dxgi)
        return false;
    bool amd = false;
    IDXGIAdapter* adapter = nullptr;
    if (SUCCEEDED(dxgi->GetAdapter(&adapter)) && adapter) {
        DXGI_ADAPTER_DESC desc;
        if (SUCCEEDED(adapter->GetDesc(&desc)))
            amd = desc.VendorId == 0x1002;
        adapter->Release();
    }
    dxgi->Release();
    return amd;
}

FfxErrorCode DestroyBackendContext(FfxInterface* iface, FfxUInt32) {
    Backend* b = GetBackend(iface);
    if (!b)
        return FFX_ERROR_INVALID_POINTER;
    ReleaseObjects(b);
    b->effect_context = false;
    return FFX_OK;
}

FfxErrorCode CreateResource(FfxInterface* iface, const FfxCreateResourceDescription* desc, FfxUInt32,
                            FfxResourceInternal* out) {
    Backend* b = GetBackend(iface);
    if (!b || !desc || !out)
        return FFX_ERROR_INVALID_POINTER;
    out->internalIndex = 0;
    const wchar_t* name = desc->name ? desc->name : L"?";
    if (desc->heapType != FFX_HEAP_TYPE_DEFAULT) {
        Fail(b, "%ls: only the default heap is supported", name);
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    // AMD's host frees "index + 1" of every resource with initial data ( ffxSafeReleaseCopyResource:
    // the upload copy of AMD's DX12 backend ). Here that slot stays reserved and empty.
    // Код AMD звільняє "індекс + 1" кожного ресурсу з початковими даними ( ffxSafeReleaseCopyResource:
    // копія для завантаження в DX12-бекенді AMD ). Тут цей запис лишається зарезервованим і порожнім.
    const bool has_init = desc->initData.type == FFX_RESOURCE_INIT_DATA_TYPE_VALUE ||
                          desc->initData.type == FFX_RESOURCE_INIT_DATA_TYPE_BUFFER;
    const unsigned need = has_init ? 2u : 1u;
    if (b->next_static + need > b->next_dynamic) {
        Fail(b, "%ls: the resource table is full", name);
        return FFX_ERROR_OUT_OF_MEMORY;
    }
    unsigned long long bytes = 0;
    const char* why = "";
    ID3D11Texture2D* texture = MakeTexture(b->device, b->context, *desc, &bytes, &why);
    if (!texture) {
        Fail(b, "%ls: %s", name, why);
        return FFX_ERROR_BACKEND_API_ERROR;
    }
    const unsigned index = b->next_static;
    b->next_static += need;
    if (has_init)
        b->resources[index + 1].kind = kReserved;
    Resource& r = b->resources[index];
    memset(&r, 0, sizeof(r));
    r.kind = kStatic;
    r.resource = texture;
    r.desc = desc->resourceDescription;
    // mipCount 0 ( full chain, SPD mips ) becomes the real number of mips.
    // mipCount 0 ( повний ланцюжок, mip SPD ) стає справжньою кількістю mip.
    D3D11_TEXTURE2D_DESC real;
    texture->GetDesc(&real);
    r.desc.mipCount = real.MipLevels;
    r.state = desc->initialState;
    r.bytes = bytes;
    r.aliasable = (desc->resourceDescription.flags & FFX_RESOURCE_FLAGS_ALIASABLE) != 0;
    b->bytes_total += bytes;
    if (r.aliasable)
        b->bytes_aliasable += bytes;
    if (!MakeStaticViews(b, r, texture, name)) {
        ReleaseResource(b, r);
        return FFX_ERROR_BACKEND_API_ERROR;
    }
    out->internalIndex = static_cast<int32_t>(index);
    return FFX_OK;
}

FfxErrorCode RegisterResource(FfxInterface* iface, const FfxResource* in, FfxUInt32,
                              FfxResourceInternal* out) {
    Backend* b = GetBackend(iface);
    if (!b || !out)
        return FFX_ERROR_INVALID_POINTER;
    out->internalIndex = 0; // a missing resource = AMD's null resource / порожній ресурс AMD
    if (!in || !in->resource)
        return FFX_OK;
    if (b->next_dynamic <= b->next_static) {
        Fail(b, "the resource table is full ( engine textures )");
        return FFX_ERROR_OUT_OF_MEMORY;
    }
    const unsigned index = b->next_dynamic--;
    Resource& r = b->resources[index];
    memset(&r, 0, sizeof(r));
    r.kind = kDynamic;
    r.resource = static_cast<ID3D11Resource*>(in->resource);
    r.desc = in->description;
    r.state = in->state;
    out->internalIndex = static_cast<int32_t>(index);
    return FFX_OK;
}

FfxResource GetResource(FfxInterface* iface, FfxResourceInternal internal) {
    FfxResource result;
    memset(&result, 0, sizeof(result));
    Backend* b = GetBackend(iface);
    const Resource* r = b ? FindResource(b, internal.internalIndex) : nullptr;
    if (r) {
        result.resource = r->resource;
        result.description = r->desc;
        result.state = r->state;
    }
    return result;
}

FfxErrorCode UnregisterResources(FfxInterface* iface, FfxCommandList, FfxUInt32) {
    Backend* b = GetBackend(iface);
    if (!b)
        return FFX_ERROR_INVALID_POINTER;
    for (unsigned i = b->next_dynamic + 1; i < kResourceCount; ++i)
        memset(&b->resources[i], 0, sizeof(Resource));
    b->next_dynamic = kResourceCount - 1;
    return FFX_OK;
}

FfxResourceDescription GetResourceDescription(FfxInterface* iface, FfxResourceInternal internal) {
    FfxResourceDescription result;
    memset(&result, 0, sizeof(result));
    Backend* b = GetBackend(iface);
    const Resource* r = b ? FindResource(b, internal.internalIndex) : nullptr;
    if (r)
        result = r->desc;
    return result;
}

FfxErrorCode DestroyResource(FfxInterface* iface, FfxResourceInternal internal, FfxUInt32) {
    Backend* b = GetBackend(iface);
    if (!b)
        return FFX_ERROR_INVALID_POINTER;
    const int index = internal.internalIndex;
    if (index <= 0 || index >= static_cast<int>(kResourceCount))
        return FFX_OK; // AMD's null resource / порожній ресурс AMD
    Resource& r = b->resources[index];
    if (r.kind == kDynamic)
        return FFX_OK; // an engine texture is not ours / текстура рушія не наша
    ReleaseResource(b, r); // a second call finds an empty entry / повторний виклик - порожній запис
    return FFX_OK;
}

FfxErrorCode StageConstantBufferData(FfxInterface* iface, void* data, FfxUInt32 size,
                                     FfxConstantBuffer* cb) {
    Backend* b = GetBackend(iface);
    if (!b || !data || !cb)
        return FFX_ERROR_INVALID_POINTER;
    const unsigned aligned = (size + kStagingAlign - 1) & ~(kStagingAlign - 1);
    if (!size || (size & 3u) || aligned > kStagingSize) {
        Fail(b, "constant data of %u bytes cannot be staged", size);
        return FFX_ERROR_INVALID_SIZE;
    }
    if (b->staging_offset + aligned > kStagingSize)
        b->staging_offset = 0;
    unsigned char* destination = b->staging + b->staging_offset;
    memcpy(destination, data, size);
    b->staging_offset += aligned;
    cb->data = reinterpret_cast<uint32_t*>(destination);
    cb->num32BitEntries = size / 4u;
    return FFX_OK;
}

FfxErrorCode CreatePipeline(FfxInterface* iface, FfxEffect effect, FfxPass pass, uint32_t options,
                            const FfxPipelineDescription* desc, FfxUInt32, FfxPipelineState* out) {
    Backend* b = GetBackend(iface);
    if (!b || !desc || !out)
        return FFX_ERROR_INVALID_POINTER;
    memset(out, 0, sizeof(*out));
    if (effect != FFX_EFFECT_FSR3UPSCALER) {
        Fail(b, "%ls: effect %d is not supported", desc->name, static_cast<int>(effect));
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    const fsr3_dx11_shaders::Blob* blob = FindBlob(pass, options);
    if (!blob) {
        Fail(b, "%ls: no compiled shader for pass %u, options 0x%02X", desc->name, pass, options);
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    if (blob->srv_count > kMaxSrvSlots || blob->uav_count > kMaxUavSlots ||
        blob->cb_count > FFX_MAX_NUM_CONST_BUFFERS || !BindingsFit(blob->srv, blob->srv_count, kMaxSrvSlots) ||
        !BindingsFit(blob->uav, blob->uav_count, kMaxUavSlots) ||
        !BindingsFit(blob->cb, blob->cb_count, kMaxCbSlots)) {
        Fail(b, "%ls: the shader bindings do not fit the DX11 limits", desc->name);
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    if (desc->samplerCount > FFX_MAX_SAMPLERS || (desc->samplerCount && !desc->samplers) ||
        (blob->sampler_mask >> desc->samplerCount) != 0) {
        Fail(b, "%ls: the shader needs samplers the description does not give", desc->name);
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    Pipeline* p = nullptr;
    for (unsigned i = 0; i < kMaxPipelines && !p; ++i)
        if (!b->pipelines[i].used)
            p = &b->pipelines[i];
    if (!p) {
        Fail(b, "%ls: too many pipelines", desc->name);
        return FFX_ERROR_OUT_OF_MEMORY;
    }
    memset(p, 0, sizeof(*p));
    p->used = true;
    p->blob = blob;
    HRESULT hr = b->device->CreateComputeShader(blob->data, blob->size, nullptr, &p->shader);
    if (FAILED(hr)) {
        Fail(b, "%ls: CreateComputeShader failed ( 0x%08lX )", desc->name, hr);
        ReleasePipeline(*p);
        return FFX_ERROR_BACKEND_API_ERROR;
    }
    p->sampler_count = static_cast<unsigned>(desc->samplerCount);
    for (unsigned i = 0; i < p->sampler_count; ++i) {
        const FfxSamplerDescription& sampler = desc->samplers[i];
        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = SamplerFilter(sampler.filter);
        sd.AddressU = SamplerAddress(sampler.addressModeU);
        sd.AddressV = SamplerAddress(sampler.addressModeV);
        sd.AddressW = SamplerAddress(sampler.addressModeW);
        sd.MipLODBias = 0.0f;
        sd.MaxAnisotropy = 1;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.MinLOD = 0.0f;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        hr = b->device->CreateSamplerState(&sd, &p->samplers[i]);
        if (FAILED(hr)) {
            Fail(b, "%ls: CreateSamplerState failed ( 0x%08lX )", desc->name, hr);
            ReleasePipeline(*p);
            return FFX_ERROR_BACKEND_API_ERROR;
        }
    }
    out->pipeline = p;
    out->passId = pass;
    out->srvTextureCount = blob->srv_count;
    FillBindings(out->srvTextureBindings, blob->srv, blob->srv_count);
    out->uavTextureCount = blob->uav_count;
    FillBindings(out->uavTextureBindings, blob->uav, blob->uav_count);
    out->constCount = blob->cb_count;
    FillBindings(out->constantBufferBindings, blob->cb, blob->cb_count);
    wcsncpy_s(out->name, FFX_RESOURCE_NAME_SIZE, desc->name, _TRUNCATE);
    return FFX_OK;
}

FfxErrorCode DestroyPipeline(FfxInterface* iface, FfxPipelineState* state, FfxUInt32) {
    Backend* b = GetBackend(iface);
    if (!b)
        return FFX_ERROR_INVALID_POINTER;
    // AMD also releases its TCR pipeline, which it never creates ( pipeline == null ).
    // AMD також звільняє свій конвеєр TCR, який ніколи не створює ( pipeline == null ).
    if (!state || !state->pipeline)
        return FFX_OK;
    Pipeline* p = static_cast<Pipeline*>(state->pipeline);
    if (p >= b->pipelines && p < b->pipelines + kMaxPipelines)
        ReleasePipeline(*p);
    state->pipeline = nullptr;
    return FFX_OK;
}

FfxErrorCode ScheduleGpuJob(FfxInterface* iface, const FfxGpuJobDescription* job) {
    Backend* b = GetBackend(iface);
    if (!b || !job)
        return FFX_ERROR_INVALID_POINTER;
    switch (job->jobType) {
    case FFX_GPU_JOB_BARRIER: // DX11 tracks resource hazards itself / DX11 сам стежить за конфліктами
    case FFX_GPU_JOB_DISCARD: // keeping old contents is always valid / старий вміст завжди допустимий
        return FFX_OK;
    case FFX_GPU_JOB_CLEAR_FLOAT:
    case FFX_GPU_JOB_COPY:
    case FFX_GPU_JOB_COMPUTE:
        break;
    default:
        Fail(b, "GPU job type %d is not supported", static_cast<int>(job->jobType));
        return FFX_ERROR_INVALID_ENUM;
    }
    if (b->job_count >= kMaxJobs) {
        Fail(b, "too many GPU jobs in one dispatch");
        return FFX_ERROR_OUT_OF_MEMORY;
    }
    Job& j = b->jobs[b->job_count];
    memset(&j, 0, sizeof(j));
    j.type = job->jobType;
    if (j.type == FFX_GPU_JOB_CLEAR_FLOAT) {
        j.target = job->clearJobDescriptor.target.internalIndex;
        memcpy(j.color, job->clearJobDescriptor.color, sizeof(j.color));
    } else if (j.type == FFX_GPU_JOB_COPY) {
        j.src = job->copyJobDescriptor.src.internalIndex;
        j.dst = job->copyJobDescriptor.dst.internalIndex;
    } else {
        const FfxComputeJobDescription& c = job->computeJobDescriptor;
        Pipeline* p = static_cast<Pipeline*>(c.pipeline.pipeline);
        if (!p || !p->used || !p->shader) {
            Fail(b, "%ls: a compute job without a pipeline", job->jobLabel);
            return FFX_ERROR_INVALID_ARGUMENT;
        }
        if (c.pipeline.srvTextureCount > kMaxSrvSlots || c.pipeline.uavTextureCount > kMaxUavSlots ||
            c.pipeline.constCount > FFX_MAX_NUM_CONST_BUFFERS || c.pipeline.constCount > p->blob->cb_count) {
            Fail(b, "%ls: a compute job has more bindings than its shader", job->jobLabel);
            return FFX_ERROR_INVALID_ARGUMENT;
        }
        j.pipeline = p;
        j.groups[0] = c.dimensions[0];
        j.groups[1] = c.dimensions[1];
        j.groups[2] = c.dimensions[2];
        j.srv_count = c.pipeline.srvTextureCount;
        for (unsigned i = 0; i < j.srv_count; ++i) {
            j.srv_slot[i] = c.pipeline.srvTextureBindings[i].slotIndex;
            j.srv_res[i] = c.srvTextures[i].resource.internalIndex;
        }
        j.uav_count = c.pipeline.uavTextureCount;
        for (unsigned i = 0; i < j.uav_count; ++i) {
            j.uav_slot[i] = c.pipeline.uavTextureBindings[i].slotIndex;
            j.uav_res[i] = c.uavTextures[i].resource.internalIndex;
            j.uav_mip[i] = c.uavTextures[i].mip;
        }
        j.cb_count = c.pipeline.constCount;
        for (unsigned i = 0; i < j.cb_count; ++i) {
            j.cb_slot[i] = c.pipeline.constantBufferBindings[i].slotIndex;
            j.cb_id[i] = c.pipeline.constantBufferBindings[i].resourceIdentifier;
            j.cb_data[i] = c.cbs[i].data;
            j.cb_words[i] = c.cbs[i].num32BitEntries;
            j.cb_size[i] = p->blob->cb[i].size;
        }
        for (unsigned i = 0; i < j.srv_count; ++i)
            if (j.srv_slot[i] >= kMaxSrvSlots) {
                Fail(b, "%ls: SRV slot %u is out of range", job->jobLabel, j.srv_slot[i]);
                return FFX_ERROR_INVALID_ARGUMENT;
            }
        for (unsigned i = 0; i < j.uav_count; ++i)
            if (j.uav_slot[i] >= kMaxUavSlots) {
                Fail(b, "%ls: UAV slot %u is out of range", job->jobLabel, j.uav_slot[i]);
                return FFX_ERROR_INVALID_ARGUMENT;
            }
        for (unsigned i = 0; i < j.cb_count; ++i)
            if (j.cb_slot[i] >= kMaxCbSlots) {
                Fail(b, "%ls: constant buffer slot %u is out of range", job->jobLabel, j.cb_slot[i]);
                return FFX_ERROR_INVALID_ARGUMENT;
            }
    }
    ++b->job_count;
    return FFX_OK;
}

FfxErrorCode ExecuteGpuJobs(FfxInterface* iface, FfxCommandList, FfxUInt32) {
    Backend* b = GetBackend(iface);
    if (!b)
        return FFX_ERROR_INVALID_POINTER;
    ++b->dispatch;
    for (unsigned i = 0; i < kMaxCbIds; ++i)
        b->cbs[i].valid = false;
    unsigned cb_slots = 0;
    unsigned sampler_slots = 0;
    for (unsigned i = 0; i < b->job_count; ++i) {
        const Job& j = b->jobs[i];
        if (j.type == FFX_GPU_JOB_CLEAR_FLOAT)
            RunClear(b, j);
        else if (j.type == FFX_GPU_JOB_COPY)
            RunCopy(b, j);
        else if (j.type == FFX_GPU_JOB_COMPUTE)
            RunCompute(b, j, &cb_slots, &sampler_slots);
    }
    b->job_count = 0;
    // The compute stage is left empty; then the session sets back the engine's state ( r4_fsr3.cpp,
    // SavedState ).
    // Обчислювальна стадія лишається порожньою; потім сесія повертає стан рушія ( r4_fsr3.cpp,
    // SavedState ).
    ID3D11DeviceContext* ctx = b->context;
    ctx->CSSetShader(nullptr, nullptr, 0);
    ID3D11Buffer* null_cbs[kMaxCbSlots] = {};
    if (cb_slots)
        ctx->CSSetConstantBuffers(0, cb_slots, null_cbs);
    ID3D11SamplerState* null_samplers[FFX_MAX_SAMPLERS] = {};
    if (sampler_slots)
        ctx->CSSetSamplers(0, sampler_slots, null_samplers);
    PurgeViewCache(b, false);
    return b->error ? FFX_ERROR_BACKEND_API_ERROR : FFX_OK;
}
} // namespace

bool CreateInterface(FfxInterface* out, ID3D11Device* device, ID3D11DeviceContext* context,
                     unsigned lanczos_table, LogFunc log) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!device || !context)
        return false;
    Backend* b = static_cast<Backend*>(calloc(1, sizeof(Backend)));
    if (!b) {
        if (log)
            log("! FSR3 DX11: out of memory for the backend state");
        return false;
    }
    b->device = device;
    b->context = context;
    b->log = log;
    b->lanczos_table = lanczos_table == 1 || (lanczos_table == 0 && AmdAdapter(device));
    out->fpGetSDKVersion = GetSdkVersion;
    out->fpGetEffectGpuMemoryUsage = GetEffectGpuMemoryUsage;
    out->fpCreateBackendContext = CreateBackendContext;
    out->fpGetDeviceCapabilities = GetDeviceCapabilities;
    out->fpDestroyBackendContext = DestroyBackendContext;
    out->fpCreateResource = CreateResource;
    out->fpRegisterResource = RegisterResource;
    out->fpGetResource = GetResource;
    out->fpUnregisterResources = UnregisterResources;
    out->fpGetResourceDescription = GetResourceDescription;
    out->fpDestroyResource = DestroyResource;
    out->fpStageConstantBufferDataFunc = StageConstantBufferData;
    out->fpCreatePipeline = CreatePipeline;
    out->fpDestroyPipeline = DestroyPipeline;
    out->fpScheduleGpuJob = ScheduleGpuJob;
    out->fpExecuteGpuJobs = ExecuteGpuJobs;
    // Not used by the FSR3 upscaler: static resources, map / unmap, breadcrumbs, blobs by index,
    // frame generation, a custom constant allocator ( left null ).
    // Не використовуються апскейлером FSR3: статичні ресурси, map / unmap, breadcrumbs, шейдери за
    // індексом, генерація кадрів, власний розподільник констант ( лишаються null ).
    out->scratchBuffer = b;
    out->scratchBufferSize = sizeof(Backend);
    out->device = device;
    return true;
}

void ReleaseInterface(FfxInterface* iface) {
    Backend* b = GetBackend(iface);
    if (b) {
        ReleaseObjects(b);
        free(b);
    }
    if (iface)
        memset(iface, 0, sizeof(*iface));
}

bool LanczosTable(FfxInterface* iface) {
    const Backend* b = GetBackend(iface);
    return b && b->lanczos_table;
}

bool TakeError(FfxInterface* iface) {
    Backend* b = GetBackend(iface);
    if (!b)
        return true;
    const bool error = b->error;
    b->error = false;
    return error;
}

void PurgeViews(FfxInterface* iface) {
    Backend* b = GetBackend(iface);
    if (b)
        PurgeViewCache(b, true);
}

unsigned long long GpuBytes(FfxInterface* iface) {
    Backend* b = GetBackend(iface);
    return b ? b->bytes_total : 0;
}

FfxResource MakeResource(ID3D11Resource* texture, FfxSurfaceFormat format, FfxResourceStates state,
                         const wchar_t* name) {
    FfxResource result;
    memset(&result, 0, sizeof(result));
    if (!texture)
        return result;
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    texture->GetType(&dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D)
        return result;
    D3D11_TEXTURE2D_DESC td;
    static_cast<ID3D11Texture2D*>(texture)->GetDesc(&td);
    result.resource = texture;
    result.description.type = FFX_RESOURCE_TYPE_TEXTURE2D;
    result.description.format = format != FFX_SURFACE_FORMAT_UNKNOWN ? format : FormatFromDxgi(td.Format);
    result.description.width = td.Width;
    result.description.height = td.Height;
    result.description.depth = td.ArraySize;
    result.description.mipCount = td.MipLevels;
    result.description.flags = FFX_RESOURCE_FLAGS_NONE;
    unsigned usage = FFX_RESOURCE_USAGE_READ_ONLY;
    if (td.BindFlags & D3D11_BIND_RENDER_TARGET)
        usage |= FFX_RESOURCE_USAGE_RENDERTARGET;
    if (td.BindFlags & D3D11_BIND_UNORDERED_ACCESS)
        usage |= FFX_RESOURCE_USAGE_UAV;
    if (td.BindFlags & D3D11_BIND_DEPTH_STENCIL)
        usage |= FFX_RESOURCE_USAGE_DEPTHTARGET;
    result.description.usage = static_cast<FfxResourceUsage>(usage);
    result.state = state;
    if (name)
        wcsncpy_s(result.name, FFX_RESOURCE_NAME_SIZE, name, _TRUNCATE);
    return result;
}

ID3D11Texture2D* CreateTexture(ID3D11Device* device, const FfxCreateResourceDescription& desc,
                               unsigned long long* bytes) {
    if (!device)
        return nullptr;
    const char* why = "";
    return MakeTexture(device, nullptr, desc, bytes, &why);
}

FfxSurfaceFormat FormatFromDxgi(unsigned dxgi_format) {
    for (const FormatPair& pair : kFormats)
        if (static_cast<unsigned>(pair.dxgi) == dxgi_format)
            return pair.ffx;
    return FFX_SURFACE_FORMAT_UNKNOWN;
}

unsigned DxgiFromFormat(FfxSurfaceFormat format) {
    for (const FormatPair& pair : kFormats)
        if (pair.ffx == format)
            return static_cast<unsigned>(pair.dxgi);
    return static_cast<unsigned>(DXGI_FORMAT_UNKNOWN);
}

bool TypedUavLoadsSupported(ID3D11Device* device, const char** missing) {
    static const DXGI_FORMAT kNeeded[3] = {DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R16G16_FLOAT,
                                           DXGI_FORMAT_R32G32B32A32_FLOAT};
    static const char* const kNames[3] = {"R8_UNORM", "R16G16_FLOAT", "R32G32B32A32_FLOAT"};
    if (!device)
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support = {};
        support.InFormat = kNeeded[i];
        const HRESULT hr = device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &support, sizeof(support));
        if (FAILED(hr) || !(support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD)) {
            if (missing)
                *missing = kNames[i];
            return false;
        }
    }
    return true;
}
} // namespace fsr3_dx11
