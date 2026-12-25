-- Reuse IE's skinned, HUD-aware vertex stage. The dial has its own pixel stage.
function normal(shader, t_base, t_second, t_detail)
    shader:begin("model_scope_lense", "model_rg_exo_panel")
        :fog(false)
        :zb(true, true)
        :blend(true, blend.srcalpha, blend.invsrcalpha)
        :aref(false, 0)
        :sorting(2, true)
        :distort(false)
    shader:dx10texture("s_base", t_base)
    shader:dx10sampler("smp_base")
end
