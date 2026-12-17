#pragma once
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - a HOM occlusion buffer whose size is set at run
// time, for the measurement only: nothing in the picture or the game reads it. It copies the stock buffer
// ( xrRenderCommon\occRasterizer.h, occRasterizer.cpp, occRasterizer_core.cpp; X-Ray; fixed 64 x 64 = occ_dim_0 ): the
// same raster code and the same level-0 depth; only the size is set at run time ( resize ). One thread writes ( resize,
// clear, rasterize, finish ); after that other threads read ( test ); no locks inside.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - буфер затуляння HOM, розмір якого задається
// під час роботи, лише для заміру: нічого в картинці чи грі його не читає. Він копіює стоковий буфер
// ( xrRenderCommon\occRasterizer.h, occRasterizer.cpp, occRasterizer_core.cpp; X-Ray; фіксовано 64 x 64 = occ_dim_0 ):
// той самий код растеризації і та сама глибина рівня 0; лише розмір задається під час роботи ( resize ). Один потік
// пише ( resize, clear, rasterize, finish ); після цього інші потоки читають ( test ); без блокувань усередині.
#include "../xrRenderCommon/occRasterizer.h" // occTri, occD, occQ_s32 ( stock )

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b ( r4_occ_fine_ruler.cpp, the real test ) - one
// triangle of a fan, already in a buffer's cell space: the vertices rasterize would read from T->raster[0..2]
// ( x 0..w, y 0..h, z = depth 0..1 ); T = the HOM model's triangle ( its address and adjacent[] join the edges ).
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b ( r4_occ_fine_ruler.cpp, справжня перевірка ) -
// один трикутник віяла, уже в просторі клітинок буфера: вершини, які rasterize прочитав би з T->raster[0..2]
// ( x 0..w, y 0..h, z = глибина 0..1 ); T = трикутник самої моделі HOM ( його адреса й adjacent[] з'єднують краї ).
struct r4_occ_fine_tri {
    occTri* T;
    Fvector v[3];
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the rows it can draw, with the border and a
    // margin of 1 each side ( iFloor( lowest y + 2 ) - 1 .. iFloor( highest y + 2 ) + 1; very far or not a number =
    // all ): rasterize_rows skips it for rows outside ( it would draw none of them )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: рядки, які він може намалювати, з облямівкою й
    // запасом 1 з кожного боку ( iFloor( найменший y + 2 ) - 1 .. iFloor( найбільший y + 2 ) + 1; дуже далеко або не
    // число = усі ): rasterize_rows пропускає його для рядків поза ними ( він не намалював би жодного з них )
    int y_lo, y_hi;
};

class r4_occ_fine {
public:
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the interface.
    // resize: allocate the buffers for w x h cells + the stock 2-cell border on each side; nothing if the size is the
    //   same; below 1 cell = no buffer ( rasterize draws nothing, test says visible ).
    // width / height: the cells of the last resize.
    // clear: = occRasterizer::clear ( frame = nullptr, depth = the stock far value 1.0 ).
    // rasterize: = occRasterizer::rasterize: T->raster[0..2] are already in THIS buffer's cell space ( x 0..w,
    //   y 0..h, z = depth 0..1 ), as Render_DB transforms them for the stock buffer; returns what the stock returns
    //   ( the cells written ). T = the triangle of the HOM model itself: its address and its adjacent[] join the edges
    //   of neighbour triangles ( a copy of it breaks that ).
    // finish: = occRasterizer::propagade for level 0 only: the same crack fill and clamp, then float -> occD
    //   ( df_2_s32 ); no pyramid levels.
    // test: a viewport 0..1 rectangle + its nearest depth. The rectangle rounded OUTWARD to cells ( floor of the min,
    //   ceil of the max ), clamped to the buffer. TRUE = visible = at least one cell in it is farther than z, compared
    //   as the stock does at level 0 ( HOM.cpp r4_hom_box_worker: zt = df_2_s32up( z ) + 1, visible if zt < cell );
    //   FALSE = hidden.
    // Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - інтерфейс.
    // resize: виділити буфери на w x h комірок + стокову облямівку з 2 комірок з кожного боку; нічого, якщо розмір той
    //   самий; менше 1 комірки = буфера немає ( rasterize нічого не малює, test каже "видимий" ).
    // width / height: комірки останнього resize.
    // clear: = occRasterizer::clear ( трикутник = nullptr, глибина = стокове далеке значення 1.0 ).
    // rasterize: = occRasterizer::rasterize: T->raster[0..2] уже в просторі комірок ЦЬОГО буфера ( x 0..w, y 0..h,
    //   z = глибина 0..1 ), як Render_DB перетворює їх для стокового буфера; повертає те саме, що й стоковий ( записані
    //   комірки ). T = трикутник самої моделі HOM: його адреса і його adjacent[] з'єднують ребра сусідніх трикутників
    //   ( його копія це ламає ).
    // finish: = occRasterizer::propagade лише для рівня 0: те саме заповнення щілин і обмеження, потім float -> occD
    //   ( df_2_s32 ); без рівнів піраміди.
    // test: прямокутник області перегляду 0..1 + його найближча глибина. Прямокутник округлено НАЗОВНІ до комірок
    //   ( floor мінімуму, ceil максимуму ) і обмежено буфером. TRUE = видимий = хоча б одна комірка в ньому далі за z,
    //   порівняння як у стоковому на рівні 0 ( HOM.cpp r4_hom_box_worker: zt = df_2_s32up( z ) + 1, видимий, якщо
    //   zt < значення комірки ); FALSE = затулений.
    void resize(int w, int h);
    int width() const;
    int height() const;
    void clear();
    u32 rasterize(occTri* T);
    void finish();
    BOOL test(float x0, float y0, float x1, float y1, float z) const;
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b - for the log of the false hides only.
    // rect: the cells test() reads for a viewport 0..1 rectangle ( the same outward rounding and clamp ); false = no
    //   buffer.
    // cell: the triangle that gave the cell x 0..W-1, y 0..H-1 its depth ( after finish: the crack fill's too );
    //   nullptr = none ( the far depth ).
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b - лише для журналу хибних сховань.
    // rect: комірки, які test() читає для прямокутника області перегляду 0..1 ( те саме округлення назовні й
    //   обмеження ); false = буфера немає.
    // cell: трикутник, який дав комірці x 0..W-1, y 0..H-1 її глибину ( після finish: і заповнення щілин );
    //   nullptr = жодного ( далека глибина ).
    bool rect(float x0, float y0, float x1, float y1, int& cx0, int& cy0, int& cx1, int& cy1) const;
    const occTri* cell(int x, int y) const;
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - the same buffer drawn by several threads at once
    // ( r4_occ_fine_ruler.cpp, the real test ): each thread clears and draws its own rows, then finishes its own
    // columns. The cells are those of clear + rasterize + finish ( rasterize_rows steps through every row of a section
    // as rasterize does and draws only its rows; a drawn row reads only itself; finish reads only the cell's column ).
    // rows: the rows with the border ( dimH ). clear_rows: = clear for the rows [y0, y1) with the border.
    // rasterize_rows: = rasterize of each triangle in order ( T->raster = v ), only the rows [y0, y1) with the border;
    //   returns the cells written. finish_cols: = finish for the level-0 columns [x0, x1).
    //   Threads whose rows / columns do not overlap may run at once: they write nothing else.
    // diff: the level-0 cells that differ from o ( the check of the 5 s window ); u32( -1 ) = another size.
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - той самий буфер малюють кілька потоків разом
    // ( r4_occ_fine_ruler.cpp, справжня перевірка ): кожен потік очищає й малює свої рядки, потім завершує свої
    // стовпці. Клітинки - ті самі, що з clear + rasterize + finish ( rasterize_rows проходить кожен рядок секції, як
    // rasterize, і малює лише свої рядки; намальований рядок читає лише себе; finish читає лише стовпець клітинки ).
    // rows: рядки з облямівкою ( dimH ). clear_rows: = clear для рядків [y0, y1) з облямівкою.
    // rasterize_rows: = rasterize кожного трикутника по черзі ( T->raster = v ), лише рядки [y0, y1) з облямівкою;
    //   повертає записані клітинки. finish_cols: = finish для стовпців [x0, x1) рівня 0.
    //   Потоки, чиї рядки / стовпці не перетинаються, можуть працювати разом: іншого вони не пишуть.
    // diff: клітинки рівня 0, що відрізняються від o ( перевірка вікна 5 с ); u32( -1 ) = інший розмір.
    int rows() const;
    void clear_rows(int y0, int y1);
    u32 rasterize_rows(const r4_occ_fine_tri* t, u32 n, int y0, int y1);
    void finish_cols(int x0, int x1);
    u32 diff(const r4_occ_fine& o) const;

private:
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the state. Copied from the stock
    // xrRenderCommon\occRasterizer.h ( the buffers ) and xrRenderCommon\occRasterizer_core.cpp ( the file statics
    // currentTri, dwPixels, currentA / B / C and the functions i_order, i_section, i_scan ), X-Ray, sized at run time
    // by Ivan Danko: the same names; one set per buffer object instead of one set bound to the global Raster.
    // Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - стан. Скопійовано зі стокових
    // xrRenderCommon\occRasterizer.h ( буфери ) і xrRenderCommon\occRasterizer_core.cpp ( статичні змінні файлу
    // currentTri, dwPixels, currentA / B / C і функції i_order, i_section, i_scan ), X-Ray; розмір під час роботи
    // додав Ivan Danko: ті самі імена; один набір на кожен об'єкт буфера замість одного набору, прив'язаного до
    // глобального Raster.
    int W = 0;                   // cells across ( stock occ_dim_0 ) / комірки по ширині ( стоковий occ_dim_0 )
    int H = 0;                   // cells down ( stock occ_dim_0 ) / комірки по висоті ( стоковий occ_dim_0 )
    int dimW = 0;                // W + 4, with the border ( stock occ_dim ) / з облямівкою ( стоковий occ_dim )
    int dimH = 0;                // H + 4, with the border ( stock occ_dim ) / з облямівкою ( стоковий occ_dim )
    xr_vector<occTri*> bufFrame; // dimW x dimH ( stock bufFrame[occ_dim][occ_dim] )
    xr_vector<float> bufDepth;   // dimW x dimH ( stock bufDepth[occ_dim][occ_dim] )
    xr_vector<occD> bufDepth_0;  // W x H, level 0 / рівень 0 ( stock bufDepth_0[occ_dim_0][occ_dim_0] )
    occTri* currentTri = nullptr;
    u32 dwPixels = 0;
    float currentA[3] = {};
    float currentB[3] = {};
    float currentC[3] = {};

    void i_order(float* A, float* B, float* C);
    void i_section(int Sect, BOOL bMiddle);
    void i_scan(int curY, float leftX, float lhx, float rightX, float rhx, float startZ, float endZ);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the state of one thread's drawing ( currentTri,
    // dwPixels, currentA / B / C of rasterize, one set per call ) and its rows [y0, y1); s_order / s_section /
    // s_scan = i_order / i_section / i_scan on it, s_section draws only those rows
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: стан малювання одного потоку ( currentTri, dwPixels,
    // currentA / B / C з rasterize, один набір на виклик ) і його рядки [y0, y1); s_order / s_section / s_scan =
    // i_order / i_section / i_scan на ньому, s_section малює лише ці рядки
    struct scan {
        occTri* tri;
        u32 pixels;
        int y0, y1;
        float A[3], B[3], C[3];
    };
    static void s_order(scan& c, const float* A, const float* B, const float* C);
    void s_section(scan& c, int Sect, BOOL bMiddle);
    void s_scan(scan& c, int curY, float leftX, float lhx, float rightX, float rhx, float startZ, float endZ);
};
