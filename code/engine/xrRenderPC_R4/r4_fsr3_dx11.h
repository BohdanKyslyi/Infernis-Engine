// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - our DX11 backend for the FSR 3.1.4
// upscaler of AMD FidelityFX SDK 1.1.4 (MIT). AMD ships backends for DX12 and Vulkan only; the SDK
// lets a program give its own GPU functions ( FfxInterface ). These are ours for the R4 renderer:
// textures, their views, the 11 compute shaders of r4_fsr3_dx11_shaders.h, constant buffers and
// the GPU job queue, all on the engine's ID3D11DeviceContext. Written from AMD's interface headers;
// AMD's DX12 backend was read only as a reference, no code is taken from it. The only user is
// r4_fsr3.cpp. A file without the precompiled header ( CMakeLists.txt: /Y- ).
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - наш DX11-бекенд для апскейлера FSR 3.1.4
// з AMD FidelityFX SDK 1.1.4 (MIT). AMD постачає бекенди лише для DX12 і Vulkan; SDK дозволяє
// програмі дати власні функції для відеокарти ( FfxInterface ). Тут - наші функції для рендера R4:
// текстури, їхні представлення ( view ), 11 обчислювальних шейдерів з r4_fsr3_dx11_shaders.h,
// буфери констант і черга завдань відеокарти - усе на ID3D11DeviceContext рушія. Написано за
// заголовками інтерфейсу AMD; DX12-бекенд AMD лише прочитано як зразок, коду з нього не взято.
// Єдиний користувач - r4_fsr3.cpp. Файл без попередньо скомпільованого заголовка
// ( CMakeLists.txt: /Y- ).
#pragma once

#include <FidelityFX/host/ffx_interface.h>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Resource;
struct ID3D11Texture2D;

namespace fsr3_dx11 {
// One line of text for the engine log ( ASCII ).
// Один рядок тексту для журналу рушія ( ASCII ).
typedef void (*LogFunc)(const char* text);

// Fills "out" with our DX11 functions. The backend state lives on the heap ( out->scratchBuffer );
// the device and the context are borrowed: the caller keeps them alive until ReleaseInterface.
// lanczos_table: 0 = auto ( AMD cards ), 1 = on ( a test on any card ), 2 = off. AMD's host takes
// its Lanczos table shaders when the backend reports waves 32..64 ( AMD's rule = RDNA cards ). DX11
// cannot report the card generation, so "auto" takes every AMD card ( PCI vendor 0x1002 ).
// Заповнює "out" нашими DX11-функціями. Стан бекенда - у купі ( out->scratchBuffer ); пристрій і
// контекст позичені: той, хто викликає, тримає їх живими до ReleaseInterface.
// lanczos_table: 0 = авто ( карти AMD ), 1 = увімк. ( тест на будь-якій карті ), 2 = вимк. Код AMD
// бере шейдери з таблицею Ланцоша, коли бекенд повідомляє хвилі 32..64 ( правило AMD = карти RDNA ).
// DX11 не повідомляє покоління карти, тож "авто" бере всі карти AMD ( PCI-виробник 0x1002 ).
bool CreateInterface(FfxInterface* out, ID3D11Device* device, ID3D11DeviceContext* context,
                     unsigned lanczos_table, LogFunc log);

// True when the backend reports waves 32..64, so AMD's host uses the Lanczos table shaders.
// True, коли бекенд повідомляє хвилі 32..64, тож код AMD бере шейдери з таблицею Ланцоша.
bool LanczosTable(FfxInterface* iface);

// Releases every D3D11 object the backend made and frees its state; "iface" becomes empty.
// Звільняє всі D3D11-об'єкти, які створив бекенд, і його стан; "iface" стає порожнім.
void ReleaseInterface(FfxInterface* iface);

// True when a backend function met an error since the last call. AMD's host code ignores the
// return codes of some functions, so the caller asks here after each AMD call.
// True, коли функція бекенда мала помилку від минулого виклику. Код AMD ігнорує коди повернення
// деяких функцій, тому той, хто викликає, питає тут після кожного виклику AMD.
bool TakeError(FfxInterface* iface);

// Releases the cached views of engine textures ( call when the engine recreates its textures ).
// Звільняє збережені представлення текстур рушія ( викликати, коли рушій створює їх заново ).
void PurgeViews(FfxInterface* iface);

// Video memory in bytes of the textures the backend made ( an estimate from sizes and formats ).
// Відеопам'ять у байтах текстур, які створив бекенд ( оцінка з розмірів і форматів ).
unsigned long long GpuBytes(FfxInterface* iface);

// Describes an engine 2D texture for a dispatch. FFX_SURFACE_FORMAT_UNKNOWN = the texture's own
// format. A resource that is not a 2D texture gives a null FfxResource.
// Описує 2D-текстуру рушія для запуску. FFX_SURFACE_FORMAT_UNKNOWN = власний формат текстури.
// Ресурс, що не є 2D-текстурою, дає порожній FfxResource.
FfxResource MakeResource(ID3D11Resource* texture, FfxSurfaceFormat format,
                         FfxResourceStates state, const wchar_t* name);

// Creates a 2D texture from an AMD description ( FSR's 3 shared textures ). "bytes" may be null.
// Створює 2D-текстуру за описом AMD ( 3 спільні текстури FSR ). "bytes" може бути null.
ID3D11Texture2D* CreateTexture(ID3D11Device* device, const FfxCreateResourceDescription& desc,
                               unsigned long long* bytes);

// DXGI_FORMAT <-> AMD format. A format AMD does not have gives FFX_SURFACE_FORMAT_UNKNOWN / 0.
// DXGI_FORMAT <-> формат AMD. Формат, якого немає в AMD, дає FFX_SURFACE_FORMAT_UNKNOWN / 0.
FfxSurfaceFormat FormatFromDxgi(unsigned dxgi_format);
unsigned DxgiFromFormat(FfxSurfaceFormat format);

// FSR's shaders read R8_UNORM, R16G16_FLOAT and R32G32B32A32_FLOAT textures through UAVs ( typed
// UAV loads ). Base DX11 allows that for R32 formats only; Windows 10 drivers add the others.
// "missing" gets the first format the device lacks.
// Шейдери FSR читають текстури R8_UNORM, R16G16_FLOAT і R32G32B32A32_FLOAT через UAV ( typed UAV
// loads ). Базовий DX11 дозволяє це лише для форматів R32; драйвери Windows 10 додають інші.
// "missing" отримує перший формат, якого пристрій не має.
bool TypedUavLoadsSupported(ID3D11Device* device, const char** missing);
} // namespace fsr3_dx11
