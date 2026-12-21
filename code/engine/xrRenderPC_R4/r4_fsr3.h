// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR 3.1.4 upscaler session of the R4
// renderer: one AMD FidelityFX SDK 1.1.4 (MIT) context, our DX11 backend ( r4_fsr3_dx11 ) and FSR's
// 3 shared textures. The engine calls only this file. It has no AMD types, so engine files do not
// include AMD headers. The engine calls it through r4_fsr3_frame.cpp ( the frame hook-up ).
// All functions run on the render thread with the engine's immediate context.
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - сесія апскейлера FSR 3.1.4 для рендера R4:
// один контекст AMD FidelityFX SDK 1.1.4 (MIT), наш DX11-бекенд ( r4_fsr3_dx11 ) і 3 спільні
// текстури FSR. Рушій викликає лише цей файл. У ньому немає типів AMD, тож файли рушія не включають
// заголовків AMD. Рушій викликає його через r4_fsr3_frame.cpp ( підключення до кадру ).
// Усі функції працюють у потоці рендера з негайним контекстом рушія.
#pragma once

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Resource;

namespace r4_fsr3 {
// One line of text for the engine log ( ASCII ). "!" at the start = an error, "~" = a warning.
// Один рядок тексту для журналу рушія ( ASCII ). "!" на початку - помилка, "~" - попередження.
typedef void (*LogFunc)(const char* text);

// Values fixed for the life of one session ( Create ).
// Значення, сталі для однієї сесії ( Create ).
struct Settings {
    unsigned render_width; // the largest render size / найбільший розмір рендера
    unsigned render_height;
    unsigned display_width; // the output size / розмір виходу
    unsigned display_height;
    bool hdr;           // linear colour above 1.0 ( true ) or 0-1 ( false ) / лінійний колір понад 1.0 чи 0-1
    bool jittered_mv;   // the motion vectors contain the jitter / вектори руху містять тремтіння ( jitter )
    bool auto_exposure; // FSR finds the exposure itself / FSR сам визначає експозицію
    bool debug_checks;  // AMD checks the frame values, warnings go to the log / AMD перевіряє значення кадру
    bool dynamic_resolution; // the render size may change every frame / розмір рендера може мінятися щокадру
    bool depth_infinite;     // the projection has no far plane / проєкція без дальньої площини
    // AMD's Lanczos table for the history ( the same picture, faster on AMD cards ): 0 = auto
    // ( AMD cards ), 1 = on ( a test on any card ), 2 = off. A zeroed Settings = auto.
    // Таблиця Ланцоша AMD для історії ( та сама картинка, швидше на картах AMD ): 0 = авто
    // ( карти AMD ), 1 = увімк. ( тест на будь-якій карті ), 2 = вимк. Обнулений Settings = авто.
    unsigned lanczos_table;
};

// An engine texture for one frame. view_format = the DXGI_FORMAT for reading a typeless texture;
// 0 = the texture's own format.
// Текстура рушія для одного кадру. view_format = DXGI_FORMAT для читання текстури без типу;
// 0 = власний формат текстури.
struct Texture {
    ID3D11Resource* texture; // null = not given / null = не передано
    unsigned view_format;
};

// The values of one frame ( Dispatch ).
// Значення одного кадру ( Dispatch ).
struct Frame {
    Texture color;          // render size, read; needed / розмір рендера, читання; обов'язково
    Texture depth;          // render size, read ( a typeless depth texture with an SRV ); needed
    Texture motion_vectors; // render size, read; needed / розмір рендера, читання; обов'язково
    Texture output;         // display size, written ( UAV bind flag ); needed / розмір виходу, запис
    Texture reactive;       // optional / необов'язково
    Texture transparency;   // optional / необов'язково
    Texture exposure;       // optional 1x1 ( not used with auto exposure ) / необов'язково 1x1
    float jitter_x;         // pixels, the same offset as in the projection / пікселі, той самий зсув,
    float jitter_y;         // що й у проєкції
    float mv_scale_x;       // motion vector value -> pixels / значення вектора руху -> пікселі
    float mv_scale_y;
    unsigned render_width;  // this frame's render size; 0 = Settings / розмір рендера цього кадру
    unsigned render_height;
    bool sharpen;           // FSR's own sharpening ( RCAS ) / власне підвищення різкості FSR ( RCAS )
    float sharpness;        // 0-1
    float frame_time_ms;    // the time since the last frame, milliseconds / час від минулого кадру, мс
    float pre_exposure;     // 0 = 1.0
    bool reset;             // the camera jumped ( a cut, a teleport ) / камера стрибнула ( зміна сцени )
    float camera_near;      // view units / одиниці простору камери
    float camera_far;
    float fov_y;            // the vertical field of view, radians / вертикальний кут огляду, радіани
    float meters_per_unit;  // 0 = 1.0
    bool debug_view;        // AMD's debug picture in the output / налагоджувальне зображення AMD
};

// True when the device can run FSR: feature level 11_0 and typed UAV loads of R8_UNORM,
// R16G16_FLOAT, R32G32B32A32_FLOAT. "log" gets the reason when it cannot.
// True, коли пристрій може виконувати FSR: рівень можливостей 11_0 і typed UAV loads для R8_UNORM,
// R16G16_FLOAT, R32G32B32A32_FLOAT. "log" отримує причину, коли не може.
bool Supported(ID3D11Device* device, LogFunc log);

// Starts a session ( an old one is destroyed first ). False = FSR stays off, the reason is in the
// log. The device and the context are borrowed: they live until Destroy.
// Запускає сесію ( стара спочатку знищується ). False = FSR лишається вимкненим, причина - в
// журналі. Пристрій і контекст позичені: вони живуть до Destroy.
bool Create(ID3D11Device* device, ID3D11DeviceContext* context, const Settings& settings, LogFunc log);

// Destroys the session and every GPU object of it. Call it before the engine destroys the device
// and when the render or output size changes ( then Create again ).
// Знищує сесію і всі її об'єкти відеокарти. Викликати до того, як рушій знищить пристрій, і коли
// змінюється розмір рендера чи виходу ( потім знову Create ).
void Destroy();

// True while a session exists and no dispatch has failed.
// True, поки сесія існує і жоден запуск не зазнав збою.
bool Active();

// Upscales one frame on the immediate context. The output-merger targets are unbound for the
// dispatch; on return the render targets and the compute stage are the same as before the call, so
// the engine's state cache stays true. False = FSR failed and stays off until Create; the engine
// shows the frame without FSR.
// Масштабує один кадр на негайному контексті. Цілі виводу ( output merger ) відв'язуються на час
// запуску; після повернення цілі рендера і обчислювальна стадія такі самі, як до виклику, тож кеш
// стану рушія лишається правдивим. False = збій FSR, він лишається вимкненим до Create; рушій
// показує кадр без FSR.
bool Dispatch(const Frame& frame);

// AMD's automatic reactive mask ( ffxFsr3UpscalerContextGenerateReactiveMask ): it compares the frame
// before transparent objects ( opaque_only ) with the full frame ( color ) and writes the difference
// to "output" ( render size, R8_UNORM with a UAV bind flag ), for Frame::reactive. flags ( AMD's
// FFX_FSR3UPSCALER_AUTOREACTIVEFLAGS_* ): 1 = tonemap, 2 = inverse tonemap, 4 = threshold
// ( cutoff, binary_value ), 8 = the largest channel instead of the length. Same rules as Dispatch.
// Автоматична маска реакції AMD ( ffxFsr3UpscalerContextGenerateReactiveMask ): порівнює кадр до
// прозорих об'єктів ( opaque_only ) з повним кадром ( color ) і пише різницю в "output" ( розмір
// рендера, R8_UNORM з прапорцем UAV ), для Frame::reactive. flags ( FFX_FSR3UPSCALER_AUTOREACTIVEFLAGS_*
// AMD ): 1 = тонмапінг, 2 = зворотний тонмапінг, 4 = поріг ( cutoff, binary_value ), 8 = найбільший
// канал замість довжини. Правила ті самі, що в Dispatch.
struct Reactive {
    Texture opaque_only;
    Texture color;
    Texture output;
    unsigned render_width; // 0 = Settings
    unsigned render_height;
    float scale;
    float cutoff;
    float binary_value;
    unsigned flags;
};
bool GenerateReactive(const Reactive& reactive);

// AMD's tuning values ( ffxFsr3UpscalerSetConstant ). The session keeps them and sets them again
// after every Create. key: 0 = velocity factor ( 0-1, AMD default 1.0 ), 1 = reactiveness scale
// ( 0 and up, 1.0 ), 2 = shading change scale ( 0 and up, 1.0 ), 3 = accumulation added per frame
// ( 0-1, 0.333 ), 4 = min disocclusion accumulation ( -1..1, -0.333 ). False = a wrong key or AMD
// refused the value.
// Значення тонкого налаштування AMD ( ffxFsr3UpscalerSetConstant ). Сесія зберігає їх і ставить знову
// після кожного Create. key: 0 = коефіцієнт швидкості ( 0-1, за замовчуванням AMD 1.0 ), 1 = масштаб
// реакції ( від 0, 1.0 ), 2 = масштаб зміни освітлення ( від 0, 1.0 ), 3 = накопичення за кадр ( 0-1,
// 0.333 ), 4 = найменше накопичення після відкриття ( -1..1, -0.333 ). False = неправильний key або
// AMD відхилив значення.
bool SetTuning(int key, float value);

// AMD's jitter sequence ( Halton 2,3 ): the number of phases for a size ratio and the offset in
// pixels of one phase ( index modulo phase_count ). A wrong phase_count gives 0, 0.
// Послідовність тремтіння AMD ( Halton 2,3 ): кількість фаз для співвідношення розмірів і зсув у
// пікселях однієї фази ( index за модулем phase_count ). Неправильний phase_count дає 0, 0.
int JitterPhaseCount(unsigned render_width, unsigned display_width);
void JitterOffset(int index, int phase_count, float* x, float* y);

// AMD's quality modes: 0 = native AA 1.0x, 1 = quality 1.5x, 2 = balanced 1.7x, 3 = performance 2.0x,
// 4 = ultra performance 3.0x. RenderSize: false for a wrong mode. UpscaleRatio: 0 for a wrong mode.
// Режими якості AMD: 0 = рідна роздільність 1.0x, 1 = якість 1.5x, 2 = баланс 1.7x, 3 = швидкодія 2.0x,
// 4 = максимальна швидкодія 3.0x. RenderSize: false для неправильного режиму. UpscaleRatio: 0 для нього.
bool RenderSize(unsigned display_width, unsigned display_height, int quality_mode, unsigned* render_width,
                unsigned* render_height);
float UpscaleRatio(int quality_mode);

// Releases the kept views of engine textures ( call when the engine recreates its textures ).
// Звільняє збережені представлення текстур рушія ( викликати, коли рушій створює їх заново ).
void PurgeViews();

// Video memory of the session in bytes ( FSR's textures + the 3 shared ones; an estimate ).
// Відеопам'ять сесії в байтах ( текстури FSR + 3 спільні; оцінка ).
unsigned long long GpuBytes();
} // namespace r4_fsr3
