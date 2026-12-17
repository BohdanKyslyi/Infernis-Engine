#pragma once
// Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( KB culling_system.md "Stage 4 design" ). While a
// shadowed lamp's search runs in the main view, every visual put into the draw maps is tested: can its shadow reach
// the visible part of the view? Only counted ( "r__caster_ruler 1" + "cpu_frame_stats 1" ): nothing is skipped, the
// same picture. The test: the shadow region of the visual's sphere ( a cone from the lamp, widened by 16 shadow map
// texels ) between its nearest possible point and the far corner of the lamp's shadow view, held in the hull of two
// spheres; "cut-able" = both spheres outside one side plane of the camera ( moved out by the shadow lookup offset )
// and the region farther than 2 m from the camera.
// Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( база знань culling_system.md "Stage 4 design" ).
// Поки триває пошук лампи з тінню в головному виді, кожен візуал, що йде до карт малювання, перевіряється: чи може
// його тінь дістати видиму частину виду? Лише підрахунок ( "r__caster_ruler 1" + "cpu_frame_stats 1" ): нічого не
// пропускається, та сама картинка. Перевірка: область тіні сфери візуала ( конус від лампи, розширений на 16 текселів
// карти тіні ) між її найближчою можливою точкою і дальнім кутом тіньового виду лампи, вміщена в оболонку двох сфер;
// "можна відсікти" = обидві сфери поза однією бічною площиною камери ( відсунутою на зсув читання тіні ) і область
// далі ніж 2 м від камери.

class light;
class dxRender_Visual;

extern int ps_r__caster_ruler;            // xrRender_console.cpp: 0 = off, 1 = counted
// Written by Ivan Danko, 2026-12-15: culling step 2.2 - the cut ( r4_caster_static / r4_caster_dynamic return true:
// the insert is skipped )
// Створено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - зріз ( r4_caster_static / r4_caster_dynamic повертають
// true: вставка пропускається )
extern int ps_r__caster_cut; // xrRender_console.cpp: 0 = off, 1 = the cut
extern bool r4_caster_armed;              // true = a lamp's search runs and its visuals are counted
extern dxRender_Visual* r4_caster_parent; // the skeleton whose child visuals go in now ( its sphere is used )

void r4_caster_arm(light* L);              // before a lamp's search ( r2_R_lights.cpp render_lights )
void r4_caster_disarm();                   // after that search
// Edited by Ivan Danko, 2026-12-15: culling step 2.2 - true = "r__caster_cut 1" and the visual is cut-able: its
// insert is skipped ( was void: counted only )
// Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - true = "r__caster_cut 1" і візуал можна відсікти: його
// вставка пропускається ( було void: лише підрахунок )
bool r4_caster_static(dxRender_Visual* V); // r_dsgraph_insert_static: a visual of the level ( its world sphere )
bool r4_caster_dynamic(dxRender_Visual* V, const Fvector& center, const Fmatrix* xf); // r_dsgraph_insert_dynamic
void r4_caster_ruler_print(double frames); // the 5 s line ( r4_R_render.cpp, "cpu_frame_stats 1" )

// The child visuals of a skeleton are tested with the skeleton's own sphere ( add_leafs_Dynamic ): a child's sphere
// is its rest pose, the skeleton's comes from the boxes of its bones.
// Дочірні візуали скелета перевіряються з власною сферою скелета ( add_leafs_Dynamic ): сфера дочірнього візуала -
// з пози спокою, сфера скелета - з обмежувальних рамок його кісток.
struct r4_caster_parent_scope {
    dxRender_Visual* prev;
    explicit r4_caster_parent_scope(dxRender_Visual* v) : prev(r4_caster_parent) {
        if (r4_caster_armed)
            r4_caster_parent = v;
    }
    ~r4_caster_parent_scope() { r4_caster_parent = prev; }
    r4_caster_parent_scope(const r4_caster_parent_scope&) = delete;
    r4_caster_parent_scope& operator=(const r4_caster_parent_scope&) = delete;
};
