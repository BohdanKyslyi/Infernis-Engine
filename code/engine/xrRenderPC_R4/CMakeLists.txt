cmake_minimum_required(VERSION 3.8)

project(xrRender_R4)

set(INTERFASE_IMPLEMENTATIONS_STATGRAPHRENDER ../xrRenderCommon/dxStatGraphRender.h
                                              ../xrRender/StatGraphRender.h
                                              ../xrRenderCommon/dxStatGraphRender.cpp)

set(CORE_TARGET r4_rendertarget.h
                r4_rendertarget_wallmarks.h
                r4_rendertarget.cpp
                r4_rendertarget_accum_direct.cpp
                r4_rendertarget_accum_omnipart_geom.cpp
                r4_rendertarget_accum_point.cpp
                r4_rendertarget_accum_point_geom.cpp
                r4_rendertarget_accum_reflected.cpp
                r4_rendertarget_accum_spot.cpp
                r4_rendertarget_accum_spot_geom.cpp
                r4_rendertarget_create_minmaxSM.cpp
                r4_rendertarget_draw_rain.cpp
                r4_rendertarget_draw_volume.cpp
                r4_rendertarget_enable_scissor.cpp
                r4_rendertarget_mark_msaa_edges.cpp
                r4_rendertarget_phase_accumulator.cpp
                r4_rendertarget_phase_bloom.cpp
                r4_rendertarget_phase_combine.cpp
                r4_rendertarget_phase_hdao.cpp
                r4_rendertarget_phase_luminance.cpp
                r4_rendertarget_phase_occq.cpp
                r4_rendertarget_phase_PP.cpp
                r4_rendertarget_phase_rain.cpp
                r4_rendertarget_phase_scene.cpp
                r4_rendertarget_phase_smap_D.cpp
                r4_rendertarget_phase_smap_S.cpp
                r4_rendertarget_phase_ssao.cpp
                r4_rendertarget_phase_ssfx.cpp
                r4_rendertarget_phase_sunshafts.cpp
                blender_ss_sunshafts.h
                blender_ss_sunshafts.cpp)

set(DETAILS ../xrRenderCommon/DetailManager.h
            ../xrRenderCommon/DetailModel.h
            ../xrRenderCommon/DetailManager.cpp
            ../xrRenderCommon/DetailManager_CACHE.cpp
            ../xrRenderCommon/DetailManager_Decompress.cpp
            ../xrRenderCommon/DetailManager_soft.cpp
            ../xrRenderCommon/DetailManager_VS.cpp
            ../xrRenderCommon/DetailModel.cpp
            ../xrRenderDX10/dx10DetailManager_VS.cpp
            # Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU"
            # Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU"
            r4_grass_gpu.cpp
            r4_grass_gpu.h)

set(KERNEL ../xrRenderDX10/DXCommonTypes.h
           stdafx.h
           ../xrRenderCommon/xrD3DDefs.h
           ../xrRenderCommon/xrRender_console.h
           stdafx.cpp
           ../xrRenderCommon/xrRender_console.cpp
           xrRender_R4.cpp
           script_unity_builds.cpp)

set(MODELS_VISUALS ../xrRenderDX10/3DFluid/dx103DFluidVolume.h
                   ../xrRenderCommon/FLOD.h
                   ../xrRenderCommon/FProgressive.h
                   ../xrRenderCommon/FSkinned.h
                   ../xrRenderCommon/FTreeVisual.h
                   ../xrRenderCommon/FVisual.h
                   ../xrRenderCommon/ParticleEffect.h
                   ../xrRenderCommon/ParticleEffectDef.h
                   ../xrRenderCommon/ParticleGroup.h
                   # Edited by Ivan Danko, 2026-11-17: FPS plan step 2 - the particle actions of Anomaly (Monolith), ported
                   # Змінено (Ivan Danko, 2026-11-17): крок 2 плану FPS - дії частинок з Anomaly (Monolith), перенесено
                   ../xrRenderCommon/ParticleEffectActions.h
                   ../xrRenderDX10/3DFluid/dx103DFluidVolume.cpp
                   ../xrRenderCommon/FLOD.cpp
                   ../xrRenderCommon/FProgressive.cpp
                   ../xrRenderCommon/FSkinned.cpp
                   ../xrRenderCommon/FTreeVisual.cpp
                   ../xrRenderCommon/FVisual.cpp
                   ../xrRenderCommon/ParticleEffect.cpp
                   ../xrRenderCommon/ParticleEffectDef.cpp
                   ../xrRenderCommon/ParticleGroup.cpp
                   # Edited by Ivan Danko, 2026-11-17: FPS plan step 2 - the particle actions of Anomaly (Monolith), ported
                   # Змінено (Ivan Danko, 2026-11-17): крок 2 плану FPS - дії частинок з Anomaly (Monolith), перенесено
                   ../xrRenderCommon/ParticleEffectActions.cpp)

set(INTERFASE_IMPLEMENTATIONS_WALLMARKARRAY ../xrRenderCommon/dxWallMarkArray.h
                                            ../xrRender/WallMarkArray.h
                                            ../xrRenderCommon/dxWallMarkArray.cpp)

set(CORE_TARGET_COLORMAP ../xrRenderCommon/ColorMapManager.h
                         ../xrRenderCommon/ColorMapManager.cpp)

set(INTERFASE_IMPLEMENTATIONS_RENDERDEVICERENDER ../xrRenderCommon/dxRenderDeviceRender.h
                                                 ../xrRender/RenderDeviceRender.h
                                                 ../xrRenderCommon/dxRenderDeviceRender.cpp)

set(DX9_TO_DX10_UTILS ../xrRenderDX10/dx10BufferUtils.h
                      ../xrRenderDX10/dx10StateUtils.h
                      ../xrRenderDX10/dx10TextureUtils.h
                      ../xrRenderDX10/dx10BufferUtils.cpp
                      ../xrRenderDX10/dx10StateUtils.cpp
                      ../xrRenderDX10/dx10TextureUtils.cpp)

set(INTERFASE_IMPLEMENTATIONS_THUNDERBOLTDESCRENDER ../xrRenderCommon/dxThunderboltDescRender.h
                                                    ../xrRender/ThunderboltDescRender.h
                                                    ../xrRenderCommon/dxThunderboltDescRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_CONSOLERENDER ../xrRender/ConsoleRender.h
                                            ../xrRenderCommon/dxConsoleRender.h
                                            ../xrRenderCommon/dxConsoleRender.cpp)

set(LIGHTS ../xrRenderCommon/Light_DB.h
           light_gi.h
           ../xrRenderCommon/Light_Package.h
           Light_Render_Direct.h
           light_smapvis.h
           ../xrRenderCommon/LightTrack.h
           SMAP_Allocator.h
           ../xrRenderCommon/light.cpp
           ../xrRenderCommon/Light_DB.cpp
           light_GI.cpp
           ../xrRenderCommon/Light_Package.cpp
           Light_Render_Direct.cpp
           Light_Render_Direct_ComputeXFS.cpp
           light_smapvis.cpp
           light_vis.cpp
           ../xrRenderCommon/LightTrack.cpp)

set(REFACTORED_EXECUTION__AND__3D_SHADERS_BLENDER ../xrRenderCommon/blenders/Blender.h
                                                  ../xrRenderCommon/blenders/Blender_CLSID.h
                                                  ../xrRenderCommon/blenders/Blender_Recorder.h
                                                  ../xrRenderCommon/tss.h
                                                  ../xrRenderCommon/tss_def.h
												  ../xrRenderCommon/Blender_rain.h
                                                  ../xrRenderCommon/Blender_rain.cpp
                                                  ../xrRenderCommon/blenders/Blender.cpp
                                                  ../xrRenderCommon/blenders/Blender_Palette.cpp
                                                  ../xrRenderCommon/blenders/Blender_Recorder.cpp
                                                  ../xrRenderCommon/Blender_Recorder_R2.cpp
                                                  ../xrRenderDX10/Blender_Recorder_R3.cpp
                                                  ../xrRenderCommon/Blender_Recorder_StandartBinding.cpp
                                                  ../xrRenderCommon/tss_def.cpp)

set(REFACTORED_INTERFACES ../xrRenderCommon/IRenderDetailModel.h
                          ../xrRender/RenderDetailModel.h)

set(STATEMANAGER ../xrRenderDX10/StateManager/dx10SamplerStateCache.h
                 ../xrRenderDX10/StateManager/dx10ShaderResourceStateCache.h
                 ../xrRenderDX10/StateManager/dx10State.h
                 ../xrRenderDX10/StateManager/dx10StateCache.h
                 ../xrRenderDX10/StateManager/dx10StateCacheImpl.h
                 ../xrRenderDX10/StateManager/dx10StateManager.h
                 ../xrRenderDX10/StateManager/dx10SamplerStateCache.cpp
                 ../xrRenderDX10/StateManager/dx10ShaderResourceStateCache.cpp
                 ../xrRenderDX10/StateManager/dx10State.cpp
                 ../xrRenderDX10/StateManager/dx10StateCache.cpp
                 ../xrRenderDX10/StateManager/dx10StateManager.cpp)

set(INTERFASE_IMPLEMENTATIONS_STATSRENDER ../xrRenderCommon/dxStatsRender.h
                                          ../xrRender/StatsRender.h
                                          ../xrRenderCommon/dxStatsRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_RENDERFACTORY ../xrRenderCommon/dxRenderFactory.h
                                            ../xrRender/RenderFactory.h
                                            ../xrRenderCommon/dxRenderFactory.cpp)

set(INTERFASE_IMPLEMENTATIONS_DEBUG ../xrRender/DebugShader.h
                                    ../xrRenderCommon/Debug/dxPixEventWrapper.h
                                    ../xrRenderCommon/Debug/dxPixEventWrapper.cpp)

set(VISIBILITY_HOM_OCCLUSION ../xrRenderCommon/HOM.h
                             ../xrRenderCommon/occRasterizer.h
                             ../xrRenderCommon/HOM.cpp
                             ../xrRenderCommon/occRasterizer.cpp
                             ../xrRenderCommon/occRasterizer_core.cpp
                             # Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the finer CPU occlusion buffers
                             # Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - дрібніші буфери затуляння CPU
                             r4_occ_fine.h
                             r4_occ_fine.cpp
                             r4_occ_fine_ruler.cpp)

set(MODELS ../xrRenderCommon/ModelPool.h
           ../xrRenderCommon/ModelPool.cpp)

set(INTERFASE_IMPLEMENTATIONS_ENVIRONMENTRENDER ../xrRenderCommon/dxEnvironmentRender.h
                                                ../xrRender/EnvironmentRender.h
                                                ../xrRenderCommon/dxEnvironmentRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_LENSFLARE ../xrRenderCommon/dxLensFlareRender.h
                                        ../xrRender/LensFlareRender.h
                                        ../xrRenderCommon/dxLensFlareRender.cpp)

set(REFACTORED_BACKEND ../xrRenderDX10/dx10R_Backend_Runtime.h
                       ../xrRenderCommon/FVF.h
                       ../xrRenderCommon/R_Backend.h
                       ../xrRenderCommon/R_Backend_hemi.h
                       R_Backend_LOD.h
                       ../xrRenderCommon/R_Backend_Runtime.h
                       ../xrRenderCommon/R_Backend_tree.h
                       ../xrRenderCommon/R_Backend_xform.h
                       ../xrRenderCommon/R_DStreams.h
                       ../xrRenderCommon/R_Backend.cpp
                       ../xrRenderCommon/R_Backend_DBG.cpp
                       ../xrRenderCommon/R_Backend_hemi.cpp
                       R_Backend_LOD.cpp
                       ../xrRenderCommon/R_Backend_Runtime.cpp
                       ../xrRenderCommon/R_Backend_tree.cpp
                       ../xrRenderCommon/R_Backend_xform.cpp
                       ../xrRenderCommon/R_DStreams.cpp)

set(INTERFASE_IMPLEMENTATIONS_MSAARENDER ../xrRenderDX10/MSAA/dx10MSAABlender.h
                                         ../xrRenderDX10/MSAA/dx10MSAABlender.cpp)

set(WALLMARKS ../xrRenderCommon/WallmarksEngine.h
              ../xrRenderCommon/WallmarksEngine.cpp)

set(SHADING_TEMPLATES_DX10_RAIN "../xrRenderDX10/DX10 Rain/dx10RainBlender.h"
                                "../xrRenderDX10/DX10 Rain/dx10RainBlender.cpp")

set(INTERFASE_IMPLEMENTATIONS_UI_UISHADER ../xrRenderCommon/dxUIShader.h
                                          ../xrRender/UIShader.h
                                          ../xrRenderCommon/dxUIShader.cpp)

set(VISIBILITY_SECTOR_PORTAL ../xrRenderCommon/r__sector.h
                             ../xrRenderCommon/r__sector.cpp
                             ../xrRenderCommon/r__sector_traversal.cpp)

set(INTERFASE_IMPLEMENTATIONS_UI_UISEQUENCEVIDEOITEM ../xrRenderCommon/dxUISequenceVideoItem.h
                                                     ../xrRender/UISequenceVideoItem.h
                                                     ../xrRenderCommon/dxUISequenceVideoItem.cpp)

set(INTERFASE_IMPLEMENTATIONS_APPLICATIONRENDER ../xrRender/ApplicationRender.h
                                                ../xrRenderCommon/dxApplicationRender.h
                                                ../xrRenderCommon/dxApplicationRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_THUNDERBOLTRENDER ../xrRenderCommon/dxThunderboltRender.h
                                                ../xrRender/ThunderboltRender.h
                                                ../xrRenderCommon/dxThunderboltRender.cpp)

set(REFACTORED_STATS_MANAGER ../xrRenderCommon/stats_manager.h
                             ../xrRenderCommon/stats_manager.cpp)

set(REFACTORED_HW ../xrRenderCommon/HW.h
                  ../xrRenderCommon/HWCaps.h
                  ../xrRenderDX10/dx10HW.cpp
                  ../xrRenderCommon/HWCaps.cpp)

set(REFACTORED_EXECUTION__AND__3D_VISUALS_SKELETON ../xrRenderCommon/Animation.h
                                                   ../xrRender/Kinematics.h
                                                   ../xrRender/KinematicsAnimated.h
                                                   ../xrRenderCommon/SkeletonAnimated.h
                                                   ../xrRenderCommon/SkeletonCustom.h
                                                   ../xrRenderCommon/SkeletonX.h
                                                   ../xrRenderCommon/Animation.cpp
                                                   ../xrRenderCommon/SkeletonAnimated.cpp
                                                   ../xrRenderCommon/SkeletonCustom.cpp
                                                   ../xrRenderCommon/SkeletonRigid.cpp
                                                   ../xrRenderCommon/SkeletonX.cpp)

set(INTERFASE_IMPLEMENTATIONS_FONTRENDER ../xrRenderCommon/dxFontRender.h
                                         ../xrRender/FontRender.h
                                         ../xrRenderCommon/dxFontRender.cpp)

set(SHADING_TEMPLATES_R1 ../xrRenderCommon/Blender_detail_still.h
                         "../xrRenderCommon/Blender_Lm(EbB).h"
                         ../xrRenderCommon/Blender_Model_EbB.h
                         ../xrRenderCommon/Blender_Screen_SET.h
                         ../xrRenderCommon/Blender_tree.h
                         ../xrRenderCommon/Blender_detail_still.cpp
                         "../xrRenderCommon/Blender_Lm(EbB).cpp"
                         ../xrRenderCommon/Blender_Model_EbB.cpp
                         ../xrRenderCommon/Blender_Screen_SET.cpp
                         ../xrRenderCommon/Blender_tree.cpp)

set(REFACTORED_EXECUTION__AND__3D_DEBUGDRAW ../xrRenderCommon/D3DUtils.h
                                            ../xrRender/DrawUtils.h
                                            ../xrRenderCommon/du_box.h
                                            ../xrRenderCommon/du_cone.h
                                            ../xrRenderCommon/du_cylinder.h
                                            ../xrRenderCommon/du_sphere.h
                                            ../xrRenderCommon/du_sphere_part.h
                                            ../xrRenderCommon/D3DUtils.cpp
                                            ../xrRenderCommon/du_box.cpp
                                            ../xrRenderCommon/du_cone.cpp
                                            ../xrRenderCommon/du_cylinder.cpp
                                            ../xrRenderCommon/du_sphere.cpp
                                            ../xrRenderCommon/du_sphere_part.cpp)

set(SHADING_TEMPLATES_3DFLUID ../xrRenderDX10/3DFluid/dx103DFluidBlenders.h
                              ../xrRenderDX10/3DFluid/dx103DFluidData.h
                              ../xrRenderDX10/3DFluid/dx103DFluidEmitters.h
                              ../xrRenderDX10/3DFluid/dx103DFluidGrid.h
                              ../xrRenderDX10/3DFluid/dx103DFluidManager.h
                              ../xrRenderDX10/3DFluid/dx103DFluidObstacles.h
                              ../xrRenderDX10/3DFluid/dx103DFluidRenderer.h
                              ../xrRenderDX10/3DFluid/dx103DFluidBlenders.cpp
                              ../xrRenderDX10/3DFluid/dx103DFluidData.cpp
                              ../xrRenderDX10/3DFluid/dx103DFluidEmitters.cpp
                              ../xrRenderDX10/3DFluid/dx103DFluidGrid.cpp
                              ../xrRenderDX10/3DFluid/dx103DFluidManager.cpp
                              ../xrRenderDX10/3DFluid/dx103DFluidObstacles.cpp
                              ../xrRenderDX10/3DFluid/dx103DFluidRenderer.cpp)

set(REFACTORED_EXECUTION__AND__3D_VISUALS ../xrRenderCommon/dxParticleCustom.h
                                          ../xrRenderCommon/FBasicVisual.h
                                          ../xrRenderCommon/FHierrarhyVisual.h
                                          ../xrRender/ParticleCustom.h
                                          ../xrRender/RenderVisual.h
                                          ../xrRenderCommon/dxParticleCustom.cpp
                                          ../xrRenderCommon/FBasicVisual.cpp
                                          ../xrRenderCommon/FHierrarhyVisual.cpp)

set(STRIPIFIER ../xrRenderCommon/NvTriStrip.h
               ../xrRenderCommon/NvTriStripObjects.h
               ../xrRenderCommon/VertexCache.h
               ../xrRenderCommon/xrStripify.h
               ../xrRenderCommon/NvTriStrip.cpp
               ../xrRenderCommon/NvTriStripObjects.cpp
               ../xrRenderCommon/VertexCache.cpp
               ../xrRenderCommon/xrStripify.cpp)

set(INTERFASE_IMPLEMENTATIONS_FACTORYPTR ../xrRender/FactoryPtr.h)

set(REFACTORED_EXECUTION__AND__3D_SHADERS_SHADERMANAGER ../xrRenderCommon/ETextureParams.h
                                                        ../xrRenderCommon/ResourceManager.h
                                                        ../xrRenderCommon/ShaderResourceTraits.h
                                                        ../xrRenderCommon/TextureDescrManager.h
                                                        ../xrEngine/ai_script_lua_debug.cpp
                                                        ../xrEngine/ai_script_lua_extension.cpp
                                                        ../xrRenderDX10/dx10ResourceManager_Resources.cpp
                                                        ../xrRenderDX10/dx10ResourceManager_Scripting.cpp
                                                        ../xrRenderCommon/ETextureParams.cpp
                                                        ../xrRenderCommon/ResourceManager.cpp
                                                        ../xrRenderCommon/ResourceManager_Loader.cpp
                                                        ../xrRenderCommon/ResourceManager_Reset.cpp
                                                        ../xrRenderCommon/TextureDescrManager.cpp)
set_source_files_properties(../xrRenderDX10/dx10ResourceManager_Scripting.cpp PROPERTIES HEADER_FILE_ONLY TRUE)

set(UTILS ../xrRenderCommon/Utils/dxHashHelper.h
          ../xrRenderCommon/Utils/dxHashHelper.cpp)

set(CORE ../xrRenderCommon/PSLibrary.h
         ../xrRenderCommon/QueryHelper.h
         r2_types.h
         r4.h
         # Edited by Ivan Danko, 2026-11-14: item 9 stage E point 4 - the shader build ahead on all cores
         # Змінено (Ivan Danko, 2026-11-14): пункт 9 етап E пункт 4 - збирання шейдерів наперед на всіх ядрах
         r4_shader_prebuild.h
         # Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the render parts
         # Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини рендеру
         r4_frame_parts.h
         r4_R_sun_support.h
         ../xrRenderCommon/r__dsgraph_structure.h
         ../xrRenderCommon/r__dsgraph_types.h
         ../xrRenderCommon/r__occlusion.h
         ../xrRenderCommon/r__pixel_calculator.h
         ../xrRenderCommon/r_sun_cascades.h
         ../xrRenderDX10/dx10Texture.cpp
         ../xrRenderCommon/PSLibrary.cpp
         r2_blenders.cpp
         r2_R_calculate.cpp
         r2_R_lights.cpp
         r2_R_sun.cpp
         r2_sector_detect.cpp
         r2_test_hw.cpp
         r4.cpp
         # Edited by Ivan Danko, 2026-11-14: item 9 stage E point 4 - the shader build ahead on all cores
         # Змінено (Ivan Danko, 2026-11-14): пункт 9 етап E пункт 4 - збирання шейдерів наперед на всіх ядрах
         r4_shader_prebuild.cpp
         # Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the video memory ( DXGI 1.4 )
         # Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - відеопам'ять ( DXGI 1.4 )
         r4_vram_query.cpp
         r4_loader.cpp
         r4_R_rain.cpp
         r4_R_render.cpp
         r4_R_sun_support.cpp
         ../xrRenderCommon/r__dsgraph_build.cpp
         ../xrRenderCommon/r__dsgraph_render.cpp
         ../xrRenderCommon/r__dsgraph_render_lods.cpp
         ../xrRenderCommon/r__occlusion.cpp
         ../xrRenderCommon/r__pixel_calculator.cpp
         ../xrRenderCommon/r__screenshot.cpp
         ../xrRenderCommon/tga.cpp)

set(REFACTORED_EXECUTION__AND__3D_SHADERS_RESOURCES ComputeShader.h
                                                    CSCompiler.h
                                                    ../xrRenderDX10/dx10ConstantBuffer.h
                                                    ../xrRenderDX10/dx10ConstantBuffer_impl.h
                                                    ../xrRenderCommon/r_constants.h
                                                    ../xrRenderCommon/SH_Atomic.h
                                                    ../xrRenderCommon/SH_Constant.h
                                                    ../xrRenderCommon/SH_Matrix.h
                                                    ../xrRenderCommon/SH_RT.h
                                                    ../xrRenderCommon/SH_Texture.h
                                                    ../xrRenderCommon/Shader.h
                                                    ComputeShader.cpp
                                                    CSCompiler.cpp
                                                    ../xrRenderDX10/dx10ConstantBuffer.cpp
                                                    ../xrRenderDX10/dx10r_constants.cpp
                                                    ../xrRenderDX10/dx10SH_RT.cpp
                                                    ../xrRenderDX10/dx10SH_Texture.cpp
                                                    ../xrRenderCommon/r_constants.cpp
                                                    ../xrRenderCommon/SH_Atomic.cpp
                                                    ../xrRenderCommon/SH_Constant.cpp
                                                    ../xrRenderCommon/SH_Matrix.cpp
                                                    ../xrRenderCommon/Shader.cpp)

set(INTERFASE_IMPLEMENTATIONS_OBJECTSPACERENDER ../xrRenderCommon/dxObjectSpaceRender.h
                                                ../xrRender/ObjectSpaceRender.h
                                                ../xrRenderCommon/dxObjectSpaceRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_RAINRENDER ../xrRenderCommon/dxRainRender.h
                                         ../xrRender/RainRender.h
                                         ../xrRenderCommon/dxRainRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_DEBUG_DEBUGRENDER ../xrRender/DebugRender.h
                                                ../xrRenderCommon/dxDebugRender.h
                                                ../xrRenderCommon/dxDebugRender.cpp)

set(INTERFASE_IMPLEMENTATIONS_UI_UIRENDER ../xrRenderCommon/dxUIRender.h
                                          ../xrRender/UIRender.h
                                          ../xrRenderCommon/dxUIRender.cpp)

set(REFACTORED_EXECUTION__AND__3D_SHADERS_RESOURCES_DX10_R_SHADER ../xrRenderDX10/dx10r_constants_cache.h
                                                                  ../xrRenderCommon/r_constants_cache.h
                                                                  ../xrRenderDX10/dx10r_constants_cache.cpp)

set(SHADING_TEMPLATES blender_bloom_build.h
                      ../xrRenderCommon/Blender_BmmD.h
                      blender_combine.h
                      blender_deffer_aref.h
                      blender_deffer_flat.h
                      blender_deffer_model.h
                      ../xrRenderCommon/Blender_Editor_Selection.h
                      ../xrRenderCommon/Blender_Editor_Wire.h
                      blender_light_direct.h
                      blender_light_mask.h
                      blender_light_occq.h
                      blender_light_point.h
                      blender_light_reflected.h
                      blender_light_spot.h
                      blender_luminance.h
                      ../xrRenderCommon/Blender_Particle.h
                      blender_ssao.h
                      blender_ssfx.h
                      dx11HDAOCSBlender.h
                      dx11MinMaxSMBlender.h
                      ../xrRenderCommon/uber_deffer.h
                      ../xrRenderCommon/rendertarget_raindrops.cpp
                      blender_bloom_build.cpp
                      ../xrRenderCommon/Blender_BmmD.cpp
                      blender_combine.cpp
                      blender_deffer_aref.cpp
                      blender_deffer_flat.cpp
                      blender_deffer_model.cpp
                      ../xrRenderCommon/Blender_Editor_Selection.cpp
                      ../xrRenderCommon/Blender_Editor_Wire.cpp
                      blender_light_direct.cpp
                      blender_light_mask.cpp
                      blender_light_occq.cpp
                      blender_light_point.cpp
                      blender_light_reflected.cpp
                      blender_light_spot.cpp
                      blender_luminance.cpp
                      ../xrRenderCommon/Blender_Particle.cpp
                      blender_ssao.cpp
                      blender_ssfx.cpp
                      dx11HDAOCSBlender.cpp
                      dx11MinMaxSMBlender.cpp
                      ../xrRenderCommon/uber_deffer.cpp)

set(REFACTORED_EXECUTION__AND__3D_GAMMA ../xrRenderCommon/xr_effgamma.h
                                        ../xrRenderCommon/xr_effgamma.cpp)

source_group("Interfase implementations\\StatGraphRender" FILES ${INTERFASE_IMPLEMENTATIONS_STATGRAPHRENDER})
source_group("Core_Target" FILES ${CORE_TARGET})
source_group("Details" FILES ${DETAILS})
source_group("Kernel" FILES ${KERNEL})
source_group("Models\\Visuals" FILES ${MODELS_VISUALS})
source_group("Interfase implementations\\WallMarkArray" FILES ${INTERFASE_IMPLEMENTATIONS_WALLMARKARRAY})
source_group("Core_Target\\ColorMap" FILES ${CORE_TARGET_COLORMAP})
source_group("Interfase implementations\\RenderDeviceRender" FILES ${INTERFASE_IMPLEMENTATIONS_RENDERDEVICERENDER})
source_group("dx9 to dx10 Utils" FILES ${DX9_TO_DX10_UTILS})
source_group("Interfase implementations\\ThunderboltDescRender" FILES ${INTERFASE_IMPLEMENTATIONS_THUNDERBOLTDESCRENDER})
source_group("Interfase implementations\\ConsoleRender" FILES ${INTERFASE_IMPLEMENTATIONS_CONSOLERENDER})
source_group("Lights" FILES ${LIGHTS})
source_group("Refactored\\Execution &amp; 3D\\Shaders\\Blender" FILES ${REFACTORED_EXECUTION__AND__3D_SHADERS_BLENDER})
source_group("Refactored\\Interfaces" FILES ${REFACTORED_INTERFACES})
source_group("StateManager" FILES ${STATEMANAGER})
source_group("Interfase implementations\\StatsRender" FILES ${INTERFASE_IMPLEMENTATIONS_STATSRENDER})
source_group("Interfase implementations\\RenderFactory" FILES ${INTERFASE_IMPLEMENTATIONS_RENDERFACTORY})
source_group("Interfase implementations\\Debug" FILES ${INTERFASE_IMPLEMENTATIONS_DEBUG})
source_group("Visibility\\HOM Occlusion" FILES ${VISIBILITY_HOM_OCCLUSION})
source_group("Models" FILES ${MODELS})
source_group("Interfase implementations\\EnvironmentRender" FILES ${INTERFASE_IMPLEMENTATIONS_ENVIRONMENTRENDER})
source_group("Interfase implementations\\LensFlare" FILES ${INTERFASE_IMPLEMENTATIONS_LENSFLARE})
source_group("Refactored\\Backend" FILES ${REFACTORED_BACKEND})
source_group("Interfase implementations\\MSAARender" FILES ${INTERFASE_IMPLEMENTATIONS_MSAARENDER})
source_group("Wallmarks" FILES ${WALLMARKS})
source_group("Shading templates\\DX10 Rain" FILES ${SHADING_TEMPLATES_DX10_RAIN})
source_group("Interfase implementations\\UI\\UIShader" FILES ${INTERFASE_IMPLEMENTATIONS_UI_UISHADER})
source_group("Visibility\\Sector/Portal" FILES ${VISIBILITY_SECTOR_PORTAL})
source_group("Interfase implementations\\UI\\UISequenceVideoItem" FILES ${INTERFASE_IMPLEMENTATIONS_UI_UISEQUENCEVIDEOITEM})
source_group("Interfase implementations\\ApplicationRender" FILES ${INTERFASE_IMPLEMENTATIONS_APPLICATIONRENDER})
source_group("Interfase implementations\\ThunderboltRender" FILES ${INTERFASE_IMPLEMENTATIONS_THUNDERBOLTRENDER})
source_group("Refactored\\stats_manager" FILES ${REFACTORED_STATS_MANAGER})
source_group("Refactored\\HW" FILES ${REFACTORED_HW})
source_group("Refactored\\Execution &amp; 3D\\Visuals\\Skeleton" FILES ${REFACTORED_EXECUTION__AND__3D_VISUALS_SKELETON})
source_group("Interfase implementations\\FontRender" FILES ${INTERFASE_IMPLEMENTATIONS_FONTRENDER})
source_group("Shading templates\\R1" FILES ${SHADING_TEMPLATES_R1})
source_group("Refactored\\Execution &amp; 3D\\DebugDraw" FILES ${REFACTORED_EXECUTION__AND__3D_DEBUGDRAW})
source_group("Shading templates\\3dFluid" FILES ${SHADING_TEMPLATES_3DFLUID})
source_group("Refactored\\Execution &amp; 3D\\Visuals" FILES ${REFACTORED_EXECUTION__AND__3D_VISUALS})
source_group("Stripifier" FILES ${STRIPIFIER})
source_group("Interfase implementations\\FactoryPtr" FILES ${INTERFASE_IMPLEMENTATIONS_FACTORYPTR})
source_group("Refactored\\Execution &amp; 3D\\Shaders\\ShaderManager" FILES ${REFACTORED_EXECUTION__AND__3D_SHADERS_SHADERMANAGER})
source_group("Utils" FILES ${UTILS})
source_group("Core" FILES ${CORE})
source_group("Refactored\\Execution &amp; 3D\\Shaders\\Resources" FILES ${REFACTORED_EXECUTION__AND__3D_SHADERS_RESOURCES})
source_group("Interfase implementations\\ObjectSpaceRender" FILES ${INTERFASE_IMPLEMENTATIONS_OBJECTSPACERENDER})
source_group("Interfase implementations\\RainRender" FILES ${INTERFASE_IMPLEMENTATIONS_RAINRENDER})
source_group("Interfase implementations\\Debug\\DebugRender" FILES ${INTERFASE_IMPLEMENTATIONS_DEBUG_DEBUGRENDER})
source_group("Interfase implementations\\UI\\UIRender" FILES ${INTERFASE_IMPLEMENTATIONS_UI_UIRENDER})
source_group("Refactored\\Execution &amp; 3D\\Shaders\\Resources\\dx10_R_shader" FILES ${REFACTORED_EXECUTION__AND__3D_SHADERS_RESOURCES_DX10_R_SHADER})
source_group("Shading templates" FILES ${SHADING_TEMPLATES})
source_group("Refactored\\Execution &amp; 3D\\Gamma" FILES ${REFACTORED_EXECUTION__AND__3D_GAMMA})

# Edited by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR 3.1.4 upscaler of AMD FidelityFX SDK
# 1.1.4 (MIT): AMD's host code ( code/3rd-party/FidelityFX, byte-exact copies ) and our DX11 backend
# and session for it ( r4_fsr3_dx11.*, r4_fsr3.*, the compiled shaders in r4_fsr3_dx11_shaders.h )
# Змінено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - апскейлер FSR 3.1.4 з AMD FidelityFX SDK 1.1.4
# (MIT): код хоста AMD ( code/3rd-party/FidelityFX, точні копії ) і наш DX11-бекенд та сесія для нього
# ( r4_fsr3_dx11.*, r4_fsr3.*, скомпільовані шейдери в r4_fsr3_dx11_shaders.h )
set(FSR3 ../../3rd-party/FidelityFX/src/components/fsr3upscaler/ffx_fsr3upscaler.cpp
         ../../3rd-party/FidelityFX/src/shared/ffx_assert.cpp
         ../../3rd-party/FidelityFX/src/shared/ffx_message.cpp
         ../../3rd-party/FidelityFX/src/shared/ffx_object_management.cpp
         r4_fsr3_dx11.cpp
         r4_fsr3_dx11.h
         r4_fsr3_dx11_shaders.h
         r4_fsr3.cpp
         r4_fsr3.h
         # Edited by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR frame hook-up ( with stdafx.h )
         # Змінено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - підключення FSR до кадру ( з stdafx.h )
         r4_fsr3_frame.cpp
         r4_fsr3_frame.h
         # Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the two sizes of the frame ( with stdafx.h )
         # Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - два розміри кадру ( з stdafx.h )
         r4_scale.cpp
         r4_scale.h)
source_group("FSR3" FILES ${FSR3})

link_directories(${DXSDK_LIB_DIR})
add_definitions(-DATIMGPUD_DLL -DXRRENDER_R4_EXPORTS -DUSE_DX11 -D_SECURE_SCL=0)

# TODO: change precise to fast after msvc bug fix
add_compile_options(/fp:precise /GR "/Yustdafx.h")
set_source_files_properties(stdafx.cpp PROPERTIES COMPILE_FLAGS /Yc)
# Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - DXGI 1.4 needs the Windows SDK
# headers, the precompiled header has the old DirectX SDK ones
# Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - DXGI 1.4 потребує заголовків
# Windows SDK, у попередньо скомпільованому заголовку - старі заголовки DirectX SDK
set_source_files_properties(r4_vram_query.cpp PROPERTIES COMPILE_FLAGS /Y-)
# Edited by Ivan Danko, 2026-12-02: FSR step, stage 1 - AMD's code and our FSR files do not include
# the engine's precompiled header ( stdafx.h )
# Змінено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - код AMD і наші файли FSR не включають
# попередньо скомпільований заголовок рушія ( stdafx.h )
set_source_files_properties(../../3rd-party/FidelityFX/src/components/fsr3upscaler/ffx_fsr3upscaler.cpp
                            ../../3rd-party/FidelityFX/src/shared/ffx_assert.cpp
                            ../../3rd-party/FidelityFX/src/shared/ffx_message.cpp
                            ../../3rd-party/FidelityFX/src/shared/ffx_object_management.cpp
                            r4_fsr3_dx11.cpp
                            r4_fsr3.cpp
                            PROPERTIES COMPILE_FLAGS /Y-)

add_library(xrRender_R4 SHARED ${REFACTORED_EXECUTION__AND__3D_SHADERS_RESOURCES_DX10_R_SHADER}
                               ${DX9_TO_DX10_UTILS}
                               ${INTERFASE_IMPLEMENTATIONS_UI_UISHADER}
                               ${INTERFASE_IMPLEMENTATIONS_UI_UIRENDER}
                               ${INTERFASE_IMPLEMENTATIONS_FACTORYPTR}
                               ${REFACTORED_INTERFACES}
                               ${INTERFASE_IMPLEMENTATIONS_THUNDERBOLTRENDER}
                               ${LIGHTS}
                               ${REFACTORED_EXECUTION__AND__3D_SHADERS_RESOURCES}
                               ${INTERFASE_IMPLEMENTATIONS_DEBUG}
                               ${REFACTORED_EXECUTION__AND__3D_VISUALS_SKELETON}
                               ${DETAILS}
                               ${REFACTORED_STATS_MANAGER}
                               ${WALLMARKS}
                               ${INTERFASE_IMPLEMENTATIONS_THUNDERBOLTDESCRENDER}
                               ${INTERFASE_IMPLEMENTATIONS_WALLMARKARRAY}
                               ${INTERFASE_IMPLEMENTATIONS_FONTRENDER}
                               ${REFACTORED_EXECUTION__AND__3D_SHADERS_BLENDER}
                               ${INTERFASE_IMPLEMENTATIONS_STATGRAPHRENDER}
                               ${KERNEL}
                               ${VISIBILITY_SECTOR_PORTAL}
                               ${INTERFASE_IMPLEMENTATIONS_RENDERDEVICERENDER}
                               ${CORE}
                               ${REFACTORED_EXECUTION__AND__3D_GAMMA}
                               ${CORE_TARGET_COLORMAP}
                               ${INTERFASE_IMPLEMENTATIONS_ENVIRONMENTRENDER}
                               ${INTERFASE_IMPLEMENTATIONS_RAINRENDER}
                               ${UTILS}
                               ${VISIBILITY_HOM_OCCLUSION}
                               ${INTERFASE_IMPLEMENTATIONS_RENDERFACTORY}
                               ${INTERFASE_IMPLEMENTATIONS_STATSRENDER}
                               ${INTERFASE_IMPLEMENTATIONS_OBJECTSPACERENDER}
                               ${SHADING_TEMPLATES_DX10_RAIN}
                               ${SHADING_TEMPLATES}
                               ${REFACTORED_BACKEND}
                               ${STRIPIFIER}
                               ${INTERFASE_IMPLEMENTATIONS_APPLICATIONRENDER}
                               ${INTERFASE_IMPLEMENTATIONS_LENSFLARE}
                               ${SHADING_TEMPLATES_R1}
                               ${MODELS_VISUALS}
                               ${REFACTORED_EXECUTION__AND__3D_DEBUGDRAW}
                               ${INTERFASE_IMPLEMENTATIONS_DEBUG_DEBUGRENDER}
                               ${MODELS}
                               ${CORE_TARGET}
                               ${INTERFASE_IMPLEMENTATIONS_CONSOLERENDER}
                               ${INTERFASE_IMPLEMENTATIONS_UI_UISEQUENCEVIDEOITEM}
                               ${STATEMANAGER}
                               ${REFACTORED_EXECUTION__AND__3D_SHADERS_SHADERMANAGER}
                               ${REFACTORED_EXECUTION__AND__3D_VISUALS}
                               ${INTERFASE_IMPLEMENTATIONS_MSAARENDER}
                               ${REFACTORED_HW}
                               ${SHADING_TEMPLATES_3DFLUID}
                               # Edited by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR3 files
                               # Змінено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - файли FSR3
                               ${FSR3})
target_include_directories(xrRender_R4 PUBLIC ${DXSDK_INCLUDE_DIR}
                                       PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# Edited by Ivan Danko, 2026-12-02: FSR step, stage 1 - the AMD FidelityFX SDK headers
# ( <FidelityFX/host/...>, <FidelityFX/gpu/...> ) and AMD's shared folder ( ffx_object_management.h )
# Змінено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - заголовки AMD FidelityFX SDK
# ( <FidelityFX/host/...>, <FidelityFX/gpu/...> ) і спільна тека AMD ( ffx_object_management.h )
target_include_directories(xrRender_R4 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../3rd-party/FidelityFX/include
                                               ${CMAKE_CURRENT_SOURCE_DIR}/../../3rd-party/FidelityFX/src/shared)
target_link_libraries(xrRender_R4 nvapi dxguid d3dx11 D3DCompiler d3d11 ${DXSDK_LIB_DIR}/dxgi.lib dxerr d3d10 d3dx9 xrEngine xrCPU_Pipe xrParticles)