#pragma once

#include "light.h"
#include "light_package.h"

class CLight_DB {
private:
    xr_vector<ref_light> v_static;
    xr_vector<ref_light> v_hemi;

public:
    ref_light sun_original;
    ref_light sun_adapted;
    light_Package package;

public:
    CLight_DB() = default;
    ~CLight_DB() = default;

    void add_light(light* L);

    void Load(IReader* fs);
#if RENDER != R_R1
    void LoadHemi();
#endif
    void Unload();

    [[nodiscard]] light* Create();
    void Update();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut ( "r__shot_shadow_cut", Light_DB.cpp ) - the shadowed
    // weapon shot lights of this pass wait in v_shot; shot_cut_end keeps the shadow of the nearest ones, takes it away
    // from the others ( v_shot_cut ) and exports them all; shot_cut_restore gives the shadows back after the lamps
    // are drawn; shot_cut_forget drops a destroyed light from both lists
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - світла пострілів з тінню цього проходу чекають у
    // v_shot; shot_cut_end лишає тінь найближчим, забирає її в інших ( v_shot_cut ) і передає всі; shot_cut_restore
    // повертає тіні після малювання ламп; shot_cut_forget прибирає знищене світло з обох списків
    xr_vector<light*> v_shot;
    xr_vector<light*> v_shot_cut;
    void shot_cut_end();
    void shot_cut_restore();
    void shot_cut_forget(light* L);
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut, fix 2 ( review ) - shot_cut_end ran in this pass: a
    // shot light added later ( the transparent pass's walk, after the lamps were drawn ) goes the old way
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів, виправлення 2 ( перевірка ) - shot_cut_end уже був
    // у цьому проході: світло пострілу, додане пізніше ( обхід прозорого проходу, після ламп ), іде старим шляхом
    bool v_shot_closed{false};
#endif
};