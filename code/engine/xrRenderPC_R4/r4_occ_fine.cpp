// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the HOM occlusion buffer sized at run time
// ( r4_occ_fine.h ). The raster code is copied from the stock xrRenderCommon\occRasterizer.cpp and
// xrRenderCommon\occRasterizer_core.cpp ( X-Ray ), sized at run time by Ivan Danko: the same spans, edge connectors,
// half-step depth push, clip to the buffer and crack fill, line for line. Changed: the size is a member ( W / H instead
// of occ_dim_0, dimW / dimH instead of occ_dim ), the buffers are xr_vector members, the file statics of the core are
// members. Not copied: the pyramid levels 1-3 ( propagade_depth ) and the stock helpers that no code calls ( i_edge,
// i_test, i_test_micro, lesser, one_div_3, fillDW_8x ).
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - буфер затуляння HOM з розміром, заданим під
// час роботи ( r4_occ_fine.h ). Код растеризації скопійовано зі стокових xrRenderCommon\occRasterizer.cpp і
// xrRenderCommon\occRasterizer_core.cpp ( X-Ray ); розмір під час роботи додав Ivan Danko: ті самі відрізки рядків,
// з'єднувачі ребер, зсув глибини на пів кроку, обрізання межами буфера і заповнення щілин, рядок у рядок. Змінено:
// розмір - член класу ( W / H замість occ_dim_0, dimW / dimH замість occ_dim ), буфери - члени xr_vector, статичні
// змінні файлу ядра - члени класу. Не скопійовано: рівні піраміди 1-3 ( propagade_depth ) і стокові допоміжні функції,
// яких не викликає жоден код ( i_edge, i_test, i_test_micro, lesser, one_div_3, fillDW_8x ).
#include "stdafx.h"
#include "r4_occ_fine.h"
#include <algorithm>

namespace {
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the helpers of the raster code. Copied from the
// stock xrRenderCommon\occRasterizer_core.cpp ( BOTTOM / TOP, Vclamp, shared ) and xrRenderCommon\occRasterizer.h
// ( occRasterizer::df_2_s32 / df_2_s32up ), X-Ray, sized at run time by Ivan Danko: unchanged, local to this file.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - допоміжні функції коду растеризації.
// Скопійовано зі стокових xrRenderCommon\occRasterizer_core.cpp ( BOTTOM / TOP, Vclamp, shared ) і
// xrRenderCommon\occRasterizer.h ( occRasterizer::df_2_s32 / df_2_s32up ), X-Ray; розмір під час роботи додав
// Ivan Danko: без змін, локальні для цього файлу.
const int BOTTOM = 0, TOP = 1;

// Find the closest min/max pixels of a point
IC void Vclamp(int& v, int a, int b) {
    if (v < a)
        v = a;
    else if (v >= b)
        v = b - 1;
}
IC BOOL shared(occTri* T1, occTri* T2) {
    if (T1 == T2)
        return TRUE;
    if (T1->adjacent[0] == T2)
        return TRUE;
    if (T1->adjacent[1] == T2)
        return TRUE;
    if (T1->adjacent[2] == T2)
        return TRUE;
    return FALSE;
}

IC int df_2_s32(float d) { return iFloor(d * occQ_s32); }
IC int df_2_s32up(float d) { return iCeil(d * occQ_s32); }
} // namespace

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the size. The buffers for w x h cells + the stock
// 2-cell border on each side ( the stock occ_dim = occ_dim_0 + 4 ), in the cleared state ( clear ); level 0 = the value
// finish() gives a cleared buffer ( the far depth: a test before the first finish() says visible ). The same size =
// nothing. Below 1 cell = no buffer.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - розмір. Буфери на w x h комірок + стокова
// облямівка з 2 комірок з кожного боку ( стоковий occ_dim = occ_dim_0 + 4 ), в очищеному стані ( clear ); рівень 0 =
// значення, яке finish() дає очищеному буферу ( далека глибина: перевірка до першого finish() каже "видимий" ). Той
// самий розмір = нічого. Менше 1 комірки = буфера немає.
void r4_occ_fine::resize(int w, int h) {
    if (w < 1 || h < 1) {
        w = 0;
        h = 0;
    }
    if (w == W && h == H)
        return;
    W = w;
    H = h;
    dimW = W > 0 ? W + 4 : 0;
    dimH = H > 0 ? H + 4 : 0;
    bufFrame.assign(size_t(dimW) * size_t(dimH), nullptr);
    bufDepth.assign(size_t(dimW) * size_t(dimH), 1.f);
    bufDepth_0.assign(size_t(W) * size_t(H), df_2_s32(1.f));
}

int r4_occ_fine::width() const { return W; }

int r4_occ_fine::height() const { return H; }

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - clear. Copied from the stock
// xrRenderCommon\occRasterizer.cpp ( X-Ray, occRasterizer::clear ), sized at run time by Ivan Danko: every cell of the
// buffer with its border = no triangle and the depth 1.0 ( the stock copies the bits of 1.f cell by cell: the same
// value ); level 0 is not touched ( finish() writes all of it ), as in the stock.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - очищення. Скопійовано зі стокового
// xrRenderCommon\occRasterizer.cpp ( X-Ray, occRasterizer::clear ); розмір під час роботи додав Ivan Danko: кожна
// комірка буфера з облямівкою = без трикутника і з глибиною 1.0 ( стоковий копіює біти 1.f комірку за коміркою: те саме
// значення ); рівень 0 не змінюється ( finish() пише його весь ), як у стоковому.
void r4_occ_fine::clear() {
    std::fill(bufFrame.begin(), bufFrame.end(), nullptr);
    std::fill(bufDepth.begin(), bufDepth.end(), 1.f);
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the vertices of the triangle ordered by Y and moved
// by the 2-cell border. Copied from the stock xrRenderCommon\occRasterizer_core.cpp ( X-Ray, i_order ), sized at run
// time by Ivan Danko: unchanged; the results go to this object's currentA / B / C.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - вершини трикутника, впорядковані за Y і
// зсунуті на облямівку з 2 комірок. Скопійовано зі стокового xrRenderCommon\occRasterizer_core.cpp ( X-Ray, i_order );
// розмір під час роботи додав Ivan Danko: без змін; результати йдуть до currentA / B / C цього об'єкта.
void r4_occ_fine::i_order(float* A, float* B, float* C) {
    float *min, *max, *mid;
    if (A[1] <= B[1]) {
        if (B[1] <= C[1]) {
            min = A;
            mid = B;
            max = C;
        } else // C < B
            if (A[1] <= C[1]) {
            min = A;
            mid = C;
            max = B;
        } else {
            min = C;
            mid = A;
            max = B;
        }
    } else // B < A
    {
        if (A[1] <= C[1]) {
            min = B;
            mid = A;
            max = C;
        } else // C < A
            if (B[1] <= C[1]) {
            min = B;
            mid = C;
            max = A;
        } else {
            min = C;
            mid = B;
            max = A;
        }
    }

    currentA[0] = min[0] + 2;
    currentB[0] = mid[0] + 2;
    currentC[0] = max[0] + 2;
    currentA[1] = min[1] + 2;
    currentB[1] = mid[1] + 2;
    currentC[1] = max[1] + 2;
    currentA[2] = min[2];
    currentB[2] = mid[2];
    currentC[2] = max[2];
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - one scan line of the triangle: the left connector,
// the span, the right connector. Copied from the stock xrRenderCommon\occRasterizer_core.cpp ( X-Ray, i_scan ), sized
// at run time by Ivan Danko: the clip in X and the row step are dimW instead of occ_dim, the buffers are this object's
// ( the stock takes them from the global Raster ); the rest unchanged.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - один рядок розгортки трикутника: лівий
// з'єднувач, відрізок, правий з'єднувач. Скопійовано зі стокового xrRenderCommon\occRasterizer_core.cpp ( X-Ray,
// i_scan ); розмір під час роботи додав Ivan Danko: обрізання по X і крок рядка - dimW замість occ_dim, буфери - цього
// об'єкта ( стоковий бере їх із глобального Raster ); решта без змін.
// Rasterize a scan line between given X point values, corresponding Z values and current color
void r4_occ_fine::i_scan(int curY, float leftX, float lhx, float rightX, float rhx, float startZ, float endZ) {
    // calculate span(s)
    float start_c = leftX + lhx;
    float end_c = rightX + rhx;

    float startR = leftX - lhx;
    float endR = rightX - rhx;

    float startT = startR, endT = end_c;
    float startX = start_c, endX = endR;
    if (start_c < startR) {
        startT = start_c;
        startX = startR;
    }
    if (end_c < endR) {
        endT = endR;
        endX = end_c;
    }

    // guard-banding and clipping
    int minT = iFloor(startT) - 1, maxT = iCeil(endT) + 1;
    Vclamp(minT, 1, dimW - 1);
    Vclamp(maxT, 1, dimW - 1);
    if (minT >= maxT)
        return;

    int minX = iCeil(startX), maxX = iFloor(endX);
    Vclamp(minX, 0, dimW);
    Vclamp(maxX, 0, dimW);
    int limLeft, limRight;
    if (minX > maxX) {
        limLeft = maxX;
        limRight = minX;
    } else {
        limLeft = minX;
        limRight = maxX;
    }

    // interpolate
    float lenR = endR - startR;
    float Zlen = endZ - startZ;
    float Z = startZ + (minT - startR) / lenR * Zlen;    // interpolate Z to the start
    float Zend = startZ + (maxT - startR) / lenR * Zlen; // interpolate Z to the end
    float dZ = (Zend - Z) / (maxT - minT);               // increment in Z / pixel wrt dX

    // Move to far my dz/5 to place the pixel at the center of face that it covers.
    // This will make sure that objects will not be clipped for just standing next to the home from
    // outside.
    Z += 0.5f * xr::abs(dZ);

    // gain access to buffers
    occTri** pFrame = bufFrame.data();
    float* pDepth = bufDepth.data();

    // left connector
    int i_base = curY * dimW;
    int i = i_base + minT;
    int limit = i_base + limLeft;
    for (; i < limit; i++, Z += dZ) {
        if (shared(currentTri, pFrame[i - 1])) {
            // float ZR = (Z+2*pDepth[i-1])*one_div_3;
            if (Z < pDepth[i]) {
                pFrame[i] = currentTri;
                pDepth[i] = __max(Z, pDepth[i - 1]);
                dwPixels++;
            }
        }
    }

    // compute the scanline
    limit = i_base + maxX;
    for (; i < limit; i++, Z += dZ) {
        if (Z < pDepth[i]) {
            pFrame[i] = currentTri;
            pDepth[i] = Z;
            dwPixels++;
        }
    }

    // right connector
    i = i_base + maxT - 1;
    limit = i_base + limRight;
    Z = Zend - dZ;
    for (; i >= limit; i--, Z -= dZ) {
        if (shared(currentTri, pFrame[i + 1])) {
            // float ZR = (Z+2*pDepth[i+1])*one_div_3;
            if (Z < pDepth[i]) {
                pFrame[i] = currentTri;
                pDepth[i] = __max(Z, pDepth[i + 1]);
                dwPixels++;
            }
        }
    }
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - one section of the triangle ( between the Y of two
// vertices ). Copied from the stock xrRenderCommon\occRasterizer_core.cpp ( X-Ray, i_section ), sized at run time by
// Ivan Danko: the clip in Y is dimH instead of occ_dim; the rest unchanged.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - одна секція трикутника ( між Y двох вершин ).
// Скопійовано зі стокового xrRenderCommon\occRasterizer_core.cpp ( X-Ray, i_section ); розмір під час роботи додав
// Ivan Danko: обрізання по Y - dimH замість occ_dim; решта без змін.
/*
Rasterises 1 section of the triangle a 'section' of a triangle is the portion of a triangle between
2 horizontal scan lines corresponding to 2 vertices of a triangle
p2.y >= p1.y, p1, p2 are start/end vertices
E1 E2 are the triangle edge differences of the 2 bounding edges for this section
*/
void r4_occ_fine::i_section(int Sect, BOOL bMiddle) {
    // Find the start/end Y pixel coord, set the starting pts for scan line ends
    int startY, endY;
    float *startp1, *startp2;
    float E1[3], E2[3];

    if (Sect == BOTTOM) {
        startY = iCeil(currentA[1]);
        endY = iFloor(currentB[1]) - 1;
        startp1 = startp2 = currentA;
        if (bMiddle)
            endY++;

        // check 'endY' for out-of-triangle
        int test = iFloor(currentC[1]);
        if (endY >= test)
            endY--;

        // Find the edge differences
        E1[0] = currentB[0] - currentA[0];
        E2[0] = currentC[0] - currentA[0];
        E1[1] = currentB[1] - currentA[1];
        E2[1] = currentC[1] - currentA[1];
        E1[2] = currentB[2] - currentA[2];
        E2[2] = currentC[2] - currentA[2];
    } else {
        startY = iCeil(currentB[1]);
        endY = iFloor(currentC[1]);
        startp1 = currentA;
        startp2 = currentB;
        if (bMiddle)
            startY--;

        // check 'startY' for out-of-triangle
        int test = iCeil(currentA[1]);
        if (startY < test)
            startY++;

        // Find the edge differences
        E1[0] = currentC[0] - currentA[0];
        E2[0] = currentC[0] - currentB[0];
        E1[1] = currentC[1] - currentA[1];
        E2[1] = currentC[1] - currentB[1];
        E1[2] = currentC[2] - currentA[2];
        E2[2] = currentC[2] - currentB[2];
    }
    Vclamp(startY, 0, dimH);
    Vclamp(endY, 0, dimH);
    if (startY >= endY)
        return;

    // Compute the inverse slopes of the lines, ie rate of change of X by Y
    float mE1 = E1[0] / E1[1];
    float mE2 = E2[0] / E2[1];

    // Initial Y offset for left and right (due to pixel rounding)
    float e1_init_dY = float(startY) - startp1[1], e2_init_dY = float(startY) - startp2[1];
    float t, leftX, leftZ, rightX, rightZ, left_dX, right_dX, left_dZ, right_dZ;

    // find initial values, step values
    if (((mE1 < mE2) && (Sect == BOTTOM)) || ((mE1 > mE2) && (Sect == TOP))) {
        // E1 is on the Left
        // Initial Starting values for left (from E1)
        t = e1_init_dY / E1[1]; // Initial fraction of offset
        leftX = startp1[0] + E1[0] * t;
        left_dX = mE1;
        leftZ = startp1[2] + E1[2] * t;
        left_dZ = E1[2] / E1[1];

        // Initial Ending values for right (from E2)
        t = e2_init_dY / E2[1]; // Initial fraction of offset
        rightX = startp2[0] + E2[0] * t;
        right_dX = mE2;
        rightZ = startp2[2] + E2[2] * t;
        right_dZ = E2[2] / E2[1];
    } else {
        // E2 is on left
        // Initial Starting values for left (from E2)
        t = e2_init_dY / E2[1]; // Initial fraction of offset
        leftX = startp2[0] + E2[0] * t;
        left_dX = mE2;
        leftZ = startp2[2] + E2[2] * t;
        left_dZ = E2[2] / E2[1];

        // Initial Ending values for right (from E1)
        t = e1_init_dY / E1[1]; // Initial fraction of offset
        rightX = startp1[0] + E1[0] * t;
        right_dX = mE1;
        rightZ = startp1[2] + E1[2] * t;
        right_dZ = E1[2] / E1[1];
    }

    // Now scan all lines in this section
    float lhx = left_dX / 2;
    leftX += lhx; // half pixel
    float rhx = right_dX / 2;
    rightX += rhx; // half pixel
    for (; startY <= endY; startY++) {
        // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the row dimH ( endY may be clamped to it ) is
        // past the buffer's end: not scanned ( the stock occRasterizer scans it into its next member; here the write
        // would go past the vectors ); a scan writes only its own row, so every other row stays the same
        // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: рядок dimH ( endY може бути обмежено до
        // нього ) - за кінцем буфера: не сканується ( стоковий occRasterizer сканує його в наступне поле; тут запис
        // пішов би за межі векторів ); сканування пише лише свій рядок, тож кожен інший рядок - той самий
        if (startY >= dimH)
            break;
        i_scan(startY, leftX, lhx, rightX, rhx, leftZ, rightZ);
        leftX += left_dX;
        rightX += right_dX;
        leftZ += left_dZ;
        rightZ += right_dZ;
    }
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - draw one triangle. Copied from the stock
// xrRenderCommon\occRasterizer_core.cpp ( X-Ray, occRasterizer::rasterize ), sized at run time by Ivan Danko: the same
// order of the vertices and the same two sections; the stock __stdcall wrappers i_section_b0 / b1 / t0 / t1 are called
// here directly as i_section( BOTTOM / TOP, 0 / 1 ). New: no buffer ( resize below 1 cell ) = nothing drawn, 0.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - намалювати один трикутник. Скопійовано зі
// стокового xrRenderCommon\occRasterizer_core.cpp ( X-Ray, occRasterizer::rasterize ); розмір під час роботи додав
// Ivan Danko: той самий порядок вершин і ті самі дві секції; стокові обгортки __stdcall i_section_b0 / b1 / t0 / t1 тут
// викликано напряму як i_section( BOTTOM / TOP, 0 / 1 ). Нове: буфера немає ( resize менше 1 комірки ) = нічого не
// намальовано, 0.
u32 r4_occ_fine::rasterize(occTri* T) {
    if (W <= 0 || H <= 0)
        return 0;
    // Order the vertices by Y
    currentTri = T;
    dwPixels = 0;
    i_order(&(T->raster[0].x), &(T->raster[1].x), &(T->raster[2].x));

    // Rasterize sections
    if (currentB[1] - iFloor(currentB[1]) > .5f) {
        i_section(BOTTOM, 1); // Rasterise First Section
        i_section(TOP, 0);    // Rasterise Second Section
    } else {
        i_section(BOTTOM, 0); // Rasterise First Section
        i_section(TOP, 1);    // Rasterise Second Section
    }
    return dwPixels;
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - finish the frame's buffer. Copied from the stock
// xrRenderCommon\occRasterizer.cpp ( X-Ray, occRasterizer::propagade, level 0 only ), sized at run time by Ivan Danko:
// the same crack fill ( a cell whose upper neighbour and the cell 1 or 2 rows below belong to one triangle or to two
// adjacent triangles takes their mean depth if that is nearer ), the same clamp to -1.99 .. 1.99, then float -> occD
// ( df_2_s32 ); the loops are H x W instead of occ_dim_0 x occ_dim_0, the row step is dimW instead of occ_dim. Not
// copied: the levels 1-3 ( propagade_depth ).
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - завершити буфер кадру. Скопійовано зі
// стокового xrRenderCommon\occRasterizer.cpp ( X-Ray, occRasterizer::propagade, лише рівень 0 ); розмір під час роботи
// додав Ivan Danko: те саме заповнення щілин ( комірка, у якої сусід зверху і комірка на 1 або 2 рядки нижче належать
// одному трикутнику або двом суміжним трикутникам, бере їхню середню глибину, якщо вона ближча ), те саме обмеження
// -1.99 .. 1.99, потім float -> occD ( df_2_s32 ); цикли - H x W замість occ_dim_0 x occ_dim_0, крок рядка - dimW
// замість occ_dim. Не скопійовано: рівні 1-3 ( propagade_depth ).
void r4_occ_fine::finish() {
    // Clip-and-propagade zero level
    occTri** pFrame = bufFrame.data();
    float* pDepth = bufDepth.data();
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int ox = x + 2, oy = y + 2;

            // Y2-connect
            int pos = oy * dimW + ox;
            int pos_up = pos - dimW;
            int pos_down = pos + dimW;
            int pos_down2 = pos_down + dimW;

            occTri* Tu1 = pFrame[pos_up];
            if (Tu1) {
                // We has pixel 1scan up
                if (shared(Tu1, pFrame[pos_down])) {
                    // We has pixel 1scan down
                    float ZR = (pDepth[pos_up] + pDepth[pos_down]) / 2;
                    if (ZR < pDepth[pos]) {
                        pFrame[pos] = Tu1;
                        pDepth[pos] = ZR;
                    }
                } else if (shared(Tu1, pFrame[pos_down2])) {
                    // We has pixel 2scan down
                    float ZR = (pDepth[pos_up] + pDepth[pos_down2]) / 2;
                    if (ZR < pDepth[pos]) {
                        pFrame[pos] = Tu1;
                        pDepth[pos] = ZR;
                    }
                }
            }

            //
            float d = pDepth[pos];
            clamp(d, -1.99f, 1.99f);
            bufDepth_0[y * W + x] = df_2_s32(d);
        }
    }
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the test of a viewport rectangle ( 0..1 ) and its
// nearest depth against level 0. The depth compare and the clamp to the buffer are the stock ones
// ( xrRenderCommon\occRasterizer.cpp occRasterizer::test / test_Level, HOM.cpp r4_hom_box_worker ):
// zt = df_2_s32up( z ) + 1, visible if zt < the cell. The rounding is not the stock one: the stock takes the nearest
// cell of each edge ( iFloor( v * dim + .5f ) ); here the rectangle is rounded OUTWARD: iFloor of the min, iCeil of the
// max, both cells included. So the test takes every cell the rectangle touches ( cell x = [x, x+1) of the raster
// space ) and never fewer cells than the stock rounding. No MT_SYNC ( the stock test_Level waits for the stock buffer;
// this buffer is ready when its writer has finished ). No buffer = visible.
// Написано (Ivan Danko, 2026-12-09): етап 5 відсікання, лінійка 8d-2a - перевірка прямокутника області перегляду
// ( 0..1 ) і його найближчої глибини за рівнем 0. Порівняння глибини й обмеження буфером стокові
// ( xrRenderCommon\occRasterizer.cpp occRasterizer::test / test_Level, HOM.cpp r4_hom_box_worker ):
// zt = df_2_s32up( z ) + 1, видимий, якщо zt < значення комірки. Округлення не стокове: стоковий бере найближчу комірку
// кожного краю ( iFloor( v * dim + .5f ) ); тут прямокутник округлено НАЗОВНІ: iFloor мінімуму, iCeil максимуму,
// обидві комірки включно. Так перевірка бере кожну комірку, якої торкається прямокутник ( комірка x = [x, x+1)
// простору растеризації ), і ніколи не бере менше комірок, ніж стокове округлення. Без MT_SYNC ( стоковий test_Level
// чекає на стоковий буфер; цей буфер готовий, коли потік, що пише, закінчив ). Буфера немає = видимий.
BOOL r4_occ_fine::test(float _x0, float _y0, float _x1, float _y1, float _z) const {
    if (W <= 0 || H <= 0)
        return TRUE;
    occD z = df_2_s32up(_z) + 1;
    int x0 = iFloor(_x0 * W);
    clamp(x0, 0, W - 1);
    int x1 = iCeil(_x1 * W);
    clamp(x1, x0, W - 1);
    int y0 = iFloor(_y0 * H);
    clamp(y0, 0, H - 1);
    int y1 = iCeil(_y1 * H);
    clamp(y1, y0, H - 1);

    const occD* depth = bufDepth_0.data();
    for (int y = y0; y <= y1; y++) {
        const occD* base = depth + y * W;
        const occD* it = base + x0;
        const occD* end = base + x1;
        for (; it <= end; it++)
            if (z < *it)
                return TRUE;
    }
    return FALSE;
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b - the cells of test() ( its rounding and clamp,
// copied ) and the triangle of one cell ( bufFrame inside the stock 2-cell border ); for the log of the false hides
// only.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b - комірки test() ( його округлення й обмеження,
// скопійовано ) і трикутник однієї комірки ( bufFrame усередині стокової облямівки з 2 комірок ); лише для журналу
// хибних сховань.
bool r4_occ_fine::rect(float _x0, float _y0, float _x1, float _y1, int& x0, int& y0, int& x1, int& y1) const {
    if (W <= 0 || H <= 0)
        return false;
    x0 = iFloor(_x0 * W);
    clamp(x0, 0, W - 1);
    x1 = iCeil(_x1 * W);
    clamp(x1, x0, W - 1);
    y0 = iFloor(_y0 * H);
    clamp(y0, 0, H - 1);
    y1 = iCeil(_y1 * H);
    clamp(y1, y0, H - 1);
    return true;
}

const occTri* r4_occ_fine::cell(int x, int y) const {
    return bufFrame[size_t(y + 2) * size_t(dimW) + size_t(x + 2)];
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b ( r4_occ_fine.h ) - the drawing by threads. rows /
// clear_rows: the rows of the buffer with its border, cleared as clear() does.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b ( r4_occ_fine.h ) - малювання потоками. rows /
// clear_rows: рядки буфера з облямівкою, очищаються, як у clear().
int r4_occ_fine::rows() const { return dimH; }

void r4_occ_fine::clear_rows(int y0, int y1) {
    if (y0 < 0)
        y0 = 0;
    if (y1 > dimH)
        y1 = dimH;
    if (y0 >= y1)
        return;
    const size_t b = size_t(y0) * size_t(dimW), e = size_t(y1) * size_t(dimW);
    std::fill(bufFrame.data() + b, bufFrame.data() + e, nullptr);
    std::fill(bufDepth.data() + b, bufDepth.data() + e, 1.f);
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - i_order on one thread's state: the same order and
// the same 2-cell shift ( a copy of r4_occ_fine::i_order above ).
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - i_order на стані одного потоку: той самий порядок і
// той самий зсув на 2 клітинки ( копія r4_occ_fine::i_order вище ).
void r4_occ_fine::s_order(scan& c, const float* A, const float* B, const float* C) {
    const float *min, *max, *mid;
    if (A[1] <= B[1]) {
        if (B[1] <= C[1]) {
            min = A;
            mid = B;
            max = C;
        } else // C < B
            if (A[1] <= C[1]) {
            min = A;
            mid = C;
            max = B;
        } else {
            min = C;
            mid = A;
            max = B;
        }
    } else // B < A
    {
        if (A[1] <= C[1]) {
            min = B;
            mid = A;
            max = C;
        } else // C < A
            if (B[1] <= C[1]) {
            min = B;
            mid = C;
            max = A;
        } else {
            min = C;
            mid = B;
            max = A;
        }
    }

    c.A[0] = min[0] + 2;
    c.B[0] = mid[0] + 2;
    c.C[0] = max[0] + 2;
    c.A[1] = min[1] + 2;
    c.B[1] = mid[1] + 2;
    c.C[1] = max[1] + 2;
    c.A[2] = min[2];
    c.B[2] = mid[2];
    c.C[2] = max[2];
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - i_scan on one thread's state ( a copy of
// r4_occ_fine::i_scan above: c.tri / c.pixels instead of currentTri / dwPixels ). Writes only the row curY.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - i_scan на стані одного потоку ( копія
// r4_occ_fine::i_scan вище: c.tri / c.pixels замість currentTri / dwPixels ). Пише лише рядок curY.
void r4_occ_fine::s_scan(scan& c, int curY, float leftX, float lhx, float rightX, float rhx, float startZ,
                         float endZ) {
    // calculate span(s)
    float start_c = leftX + lhx;
    float end_c = rightX + rhx;

    float startR = leftX - lhx;
    float endR = rightX - rhx;

    float startT = startR, endT = end_c;
    float startX = start_c, endX = endR;
    if (start_c < startR) {
        startT = start_c;
        startX = startR;
    }
    if (end_c < endR) {
        endT = endR;
        endX = end_c;
    }

    // guard-banding and clipping
    int minT = iFloor(startT) - 1, maxT = iCeil(endT) + 1;
    Vclamp(minT, 1, dimW - 1);
    Vclamp(maxT, 1, dimW - 1);
    if (minT >= maxT)
        return;

    int minX = iCeil(startX), maxX = iFloor(endX);
    Vclamp(minX, 0, dimW);
    Vclamp(maxX, 0, dimW);
    int limLeft, limRight;
    if (minX > maxX) {
        limLeft = maxX;
        limRight = minX;
    } else {
        limLeft = minX;
        limRight = maxX;
    }

    // interpolate
    float lenR = endR - startR;
    float Zlen = endZ - startZ;
    float Z = startZ + (minT - startR) / lenR * Zlen;    // interpolate Z to the start
    float Zend = startZ + (maxT - startR) / lenR * Zlen; // interpolate Z to the end
    float dZ = (Zend - Z) / (maxT - minT);               // increment in Z / pixel wrt dX

    // Move to far my dz/5 to place the pixel at the center of face that it covers.
    Z += 0.5f * xr::abs(dZ);

    // gain access to buffers
    occTri** pFrame = bufFrame.data();
    float* pDepth = bufDepth.data();
    occTri* const tri = c.tri;

    // left connector
    int i_base = curY * dimW;
    int i = i_base + minT;
    int limit = i_base + limLeft;
    for (; i < limit; i++, Z += dZ) {
        if (shared(tri, pFrame[i - 1])) {
            if (Z < pDepth[i]) {
                pFrame[i] = tri;
                pDepth[i] = __max(Z, pDepth[i - 1]);
                c.pixels++;
            }
        }
    }

    // compute the scanline
    limit = i_base + maxX;
    for (; i < limit; i++, Z += dZ) {
        if (Z < pDepth[i]) {
            pFrame[i] = tri;
            pDepth[i] = Z;
            c.pixels++;
        }
    }

    // right connector
    i = i_base + maxT - 1;
    limit = i_base + limRight;
    Z = Zend - dZ;
    for (; i >= limit; i--, Z -= dZ) {
        if (shared(tri, pFrame[i + 1])) {
            if (Z < pDepth[i]) {
                pFrame[i] = tri;
                pDepth[i] = __max(Z, pDepth[i + 1]);
                c.pixels++;
            }
        }
    }
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - i_section on one thread's state ( a copy of
// r4_occ_fine::i_section above ): the same rows and the same steps from row to row, but only the rows [c.y0, c.y1)
// are drawn ( the steps before c.y0 are still taken: the same values in the drawn rows ); a section outside them =
// nothing.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - i_section на стані одного потоку ( копія
// r4_occ_fine::i_section вище ): ті самі рядки й ті самі кроки від рядка до рядка, але малюються лише рядки
// [c.y0, c.y1) ( кроки до c.y0 усе одно робляться: ті самі значення в намальованих рядках ); секція поза ними =
// нічого.
void r4_occ_fine::s_section(scan& c, int Sect, BOOL bMiddle) {
    // Find the start/end Y pixel coord, set the starting pts for scan line ends
    int startY, endY;
    float *startp1, *startp2;
    float E1[3], E2[3];

    if (Sect == BOTTOM) {
        startY = iCeil(c.A[1]);
        endY = iFloor(c.B[1]) - 1;
        startp1 = startp2 = c.A;
        if (bMiddle)
            endY++;

        // check 'endY' for out-of-triangle
        int test = iFloor(c.C[1]);
        if (endY >= test)
            endY--;

        // Find the edge differences
        E1[0] = c.B[0] - c.A[0];
        E2[0] = c.C[0] - c.A[0];
        E1[1] = c.B[1] - c.A[1];
        E2[1] = c.C[1] - c.A[1];
        E1[2] = c.B[2] - c.A[2];
        E2[2] = c.C[2] - c.A[2];
    } else {
        startY = iCeil(c.B[1]);
        endY = iFloor(c.C[1]);
        startp1 = c.A;
        startp2 = c.B;
        if (bMiddle)
            startY--;

        // check 'startY' for out-of-triangle
        int test = iCeil(c.A[1]);
        if (startY < test)
            startY++;

        // Find the edge differences
        E1[0] = c.C[0] - c.A[0];
        E2[0] = c.C[0] - c.B[0];
        E1[1] = c.C[1] - c.A[1];
        E2[1] = c.C[1] - c.B[1];
        E1[2] = c.C[2] - c.A[2];
        E2[2] = c.C[2] - c.B[2];
    }
    Vclamp(startY, 0, dimH);
    Vclamp(endY, 0, dimH);
    if (startY >= endY)
        return;
    if (startY >= c.y1 || endY < c.y0)
        return; // none of this thread's rows / жодного рядка цього потоку

    // Compute the inverse slopes of the lines, ie rate of change of X by Y
    float mE1 = E1[0] / E1[1];
    float mE2 = E2[0] / E2[1];

    // Initial Y offset for left and right (due to pixel rounding)
    float e1_init_dY = float(startY) - startp1[1], e2_init_dY = float(startY) - startp2[1];
    float t, leftX, leftZ, rightX, rightZ, left_dX, right_dX, left_dZ, right_dZ;

    // find initial values, step values
    if (((mE1 < mE2) && (Sect == BOTTOM)) || ((mE1 > mE2) && (Sect == TOP))) {
        // E1 is on the Left
        // Initial Starting values for left (from E1)
        t = e1_init_dY / E1[1]; // Initial fraction of offset
        leftX = startp1[0] + E1[0] * t;
        left_dX = mE1;
        leftZ = startp1[2] + E1[2] * t;
        left_dZ = E1[2] / E1[1];

        // Initial Ending values for right (from E2)
        t = e2_init_dY / E2[1]; // Initial fraction of offset
        rightX = startp2[0] + E2[0] * t;
        right_dX = mE2;
        rightZ = startp2[2] + E2[2] * t;
        right_dZ = E2[2] / E2[1];
    } else {
        // E2 is on left
        // Initial Starting values for left (from E2)
        t = e2_init_dY / E2[1]; // Initial fraction of offset
        leftX = startp2[0] + E2[0] * t;
        left_dX = mE2;
        leftZ = startp2[2] + E2[2] * t;
        left_dZ = E2[2] / E2[1];

        // Initial Ending values for right (from E1)
        t = e1_init_dY / E1[1]; // Initial fraction of offset
        rightX = startp1[0] + E1[0] * t;
        right_dX = mE1;
        rightZ = startp1[2] + E1[2] * t;
        right_dZ = E1[2] / E1[1];
    }

    // Now scan all lines in this section ( only this thread's rows drawn / малюються лише рядки цього потоку )
    float lhx = left_dX / 2;
    leftX += lhx; // half pixel
    float rhx = right_dX / 2;
    rightX += rhx; // half pixel
    for (; startY <= endY; startY++) {
        if (startY >= c.y1)
            break;
        if (startY >= c.y0)
            s_scan(c, startY, leftX, lhx, rightX, rhx, leftZ, rightZ);
        leftX += left_dX;
        rightX += right_dX;
        leftZ += left_dZ;
        rightZ += right_dZ;
    }
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - rasterize for one thread's rows: each triangle in
// order, its vertices from t[ k ].v ( = T->raster ), the same choice of the two sections ( r4_occ_fine::rasterize ).
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - rasterize для рядків одного потоку: кожен
// трикутник по черзі, його вершини з t[ k ].v ( = T->raster ), той самий вибір двох секцій ( r4_occ_fine::rasterize ).
u32 r4_occ_fine::rasterize_rows(const r4_occ_fine_tri* t, u32 n, int y0, int y1) {
    if (W <= 0 || H <= 0)
        return 0;
    scan c;
    c.tri = nullptr;
    c.pixels = 0;
    c.y0 = y0;
    c.y1 = y1;
    for (u32 k = 0; k < n; ++k) {
        // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: a triangle whose rows ( y_lo .. y_hi ) miss
        // these rows draws none of them ( s_section ): skipped without its setup
        // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: трикутник, чиї рядки ( y_lo .. y_hi ) не
        // перетинають ці рядки, не малює жодного з них ( s_section ): пропускається без підготовки
        if (t[k].y_hi < y0 || t[k].y_lo >= y1)
            continue;
        c.tri = t[k].T;
        s_order(c, &(t[k].v[0].x), &(t[k].v[1].x), &(t[k].v[2].x));

        // Rasterize sections
        if (c.B[1] - iFloor(c.B[1]) > .5f) {
            s_section(c, BOTTOM, 1); // Rasterise First Section
            s_section(c, TOP, 0);    // Rasterise Second Section
        } else {
            s_section(c, BOTTOM, 0); // Rasterise First Section
            s_section(c, TOP, 1);    // Rasterise Second Section
        }
    }
    return c.pixels;
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - finish for the level-0 columns [x0, x1): the same
// crack fill, clamp and float -> occD as r4_occ_fine::finish above, row by row from the top; a cell reads only its
// own column ( the row above after its fill, the rows below before theirs: as finish does ).
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - finish для стовпців [x0, x1) рівня 0: те саме
// заповнення щілин, обмеження й float -> occD, що й r4_occ_fine::finish вище, рядок за рядком згори; клітинка читає
// лише свій стовпець ( рядок вище - після його заповнення, рядки нижче - до їхнього: як у finish ).
void r4_occ_fine::finish_cols(int x0, int x1) {
    if (x0 < 0)
        x0 = 0;
    if (x1 > W)
        x1 = W;
    occTri** pFrame = bufFrame.data();
    float* pDepth = bufDepth.data();
    for (int y = 0; y < H; y++) {
        for (int x = x0; x < x1; x++) {
            int ox = x + 2, oy = y + 2;

            // Y2-connect
            int pos = oy * dimW + ox;
            int pos_up = pos - dimW;
            int pos_down = pos + dimW;
            int pos_down2 = pos_down + dimW;

            occTri* Tu1 = pFrame[pos_up];
            if (Tu1) {
                // We has pixel 1scan up
                if (shared(Tu1, pFrame[pos_down])) {
                    // We has pixel 1scan down
                    float ZR = (pDepth[pos_up] + pDepth[pos_down]) / 2;
                    if (ZR < pDepth[pos]) {
                        pFrame[pos] = Tu1;
                        pDepth[pos] = ZR;
                    }
                } else if (shared(Tu1, pFrame[pos_down2])) {
                    // We has pixel 2scan down
                    float ZR = (pDepth[pos_up] + pDepth[pos_down2]) / 2;
                    if (ZR < pDepth[pos]) {
                        pFrame[pos] = Tu1;
                        pDepth[pos] = ZR;
                    }
                }
            }

            //
            float d = pDepth[pos];
            clamp(d, -1.99f, 1.99f);
            bufDepth_0[y * W + x] = df_2_s32(d);
        }
    }
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b - the check: the level-0 cells that differ.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b - перевірка: клітинки рівня 0, що відрізняються.
u32 r4_occ_fine::diff(const r4_occ_fine& o) const {
    if (W != o.W || H != o.H)
        return u32(-1);
    u32 n = 0;
    for (size_t i = 0, e = bufDepth_0.size(); i < e; ++i)
        n += bufDepth_0[i] != o.bufDepth_0[i] ? 1u : 0u;
    return n;
}
