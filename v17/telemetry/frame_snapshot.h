#pragma once
#include "../moteur3d_v17_render.h"
#include "optical_mode.h"
#include <QJsonObject>
namespace cse::telemetry {
struct SnapshotContext {
    int msaa=0,anisotropy=0,textureResolution=0,ramPercent=-1;
    uint64_t queued=0,rejected=0,triangles=0,materials=0,lights=0;
    bool sceneValid=false;
};
// No mutation, GPU query, disk or network access. Called once per sampling window.
inline QJsonObject frameSnapshot(const cse::v17render::Result& outcome,const QString& scene,const SnapshotContext& context){
    const auto& t=outcome.telemetryStats;
    QJsonObject d{{"backend",outcome.backendIndex},
    {"width",outcome.telemetryWidth},{"height",outcome.telemetryHeight},
    {"hour",double(outcome.telemetryHour)},{"shadow_hour",double(outcome.telemetryShadowHour)},
    {"eye_x",double(outcome.cameraPose.eye.x)},{"eye_y",double(outcome.cameraPose.eye.y)},{"eye_z",double(outcome.cameraPose.eye.z)},
    {"target_x",double(outcome.cameraPose.target.x)},{"target_y",double(outcome.cameraPose.target.y)},{"target_z",double(outcome.cameraPose.target.z)},{"fov",double(outcome.cameraPose.fov)},
    {"scene",scene},
    {"direct",outcome.directPresented},{"draw_calls",double(t.gpuDrawCalls)},
    {"rays",double(t.rays)},{"primary_samples",double(t.primarySamples)},
    {"bvh_nodes",double(t.nodes)},{"cpu_submit_ms",t.cpuSubmitMs},
    {"cpu_wait_ms",t.cpuMapWaitMs},{"gpu_timing_valid",t.gpuTimingValid},
    {"readback_buffers",int(t.readbackBufferCount)},
    {"escargot_gpu_valid",t.escProfile.gpuValid},
    {"escargot_optical_ms",t.escProfile.opticalGpuMs},
    {"escargot_vertices",double(t.escProfile.residentSubmittedVertices)}};
    
    d.insert("tests",double(t.tests));
    d.insert("aabb",double(t.aabb));
    d.insert("hits",double(t.hits));
    d.insert("sky",double(t.sky));
    d.insert("texels",double(t.texels));
    d.insert("depth_reads",double(t.depthReads));
    d.insert("shadow_rays",double(t.shadowRays));
    d.insert("simd_ray_packets",double(t.simdRayPackets));
    d.insert("simd_triangle_packets",double(t.simdTrianglePackets));
    d.insert("simd_texture_samples",double(t.simdTextureSamples));
    d.insert("simd_light_batches",double(t.simdLightBatches));
    d.insert("post_ms",double(t.postMs));
    d.insert("shadow_ms",double(t.shadowMs));
    d.insert("shadow_prefetch_hit",outcome.shadowPrefetchHit);
    d.insert("shadow_prefetch_wait_ms",outcome.shadowPrefetchWaitMs);
    d.insert("shadow_prefetch_compute_ms",outcome.shadowPrefetchComputeMs);
    d.insert("gpu_box_instances",double(t.gpuBoxInstances));
    d.insert("gpu_ellipse_instances",double(t.gpuEllipseInstances));
    d.insert("gpu_foliage_instances",double(t.gpuFoliageInstances));
    d.insert("luma_adaptive_zero_triangles",double(t.lumaAdaptiveZeroTriangles));
    d.insert("luma_adaptive_triangle_count",double(t.lumaAdaptiveTriangleCount));
    d.insert("cpu_pixel_convert_ms",double(t.cpuPixelConvertMs));
    d.insert("geometry_source_vertices",double(t.geometrySourceVertices));
    d.insert("geometry_unique_vertices",double(t.geometryUniqueVertices));
    d.insert("geometry_index_count",double(t.geometryIndexCount));
    d.insert("geometry_vertex_bytes",double(t.geometryVertexBytes));
    d.insert("geometry_index_bytes",double(t.geometryIndexBytes));
    d.insert("geometry_prepare_ms",double(t.geometryPrepareMs));
    d.insert("geometry_upload_ms",double(t.geometryUploadMs));
    d.insert("zmemory_texture_bytes",double(t.zMemoryTextureBytes));d.insert("zmemory_texture_baseline_bytes",double(t.zMemoryTextureBaselineBytes));
    d.insert("zmemory_normal_layers",int(t.zMemoryNormalLayers));d.insert("zmemory_roughness_layers",int(t.zMemoryRoughnessLayers));
    d.insert("zmemory_textures_compact",t.zMemoryTexturesCompact);d.insert("zmemory_grid_bytes",double(t.zMemoryGridBytes));
    d.insert("zmemory_grid_enabled",t.zMemoryGridEnabled);d.insert("zmemory_shared_ray_bytes",double(t.zMemorySharedRayBytes));
    d.insert("zmemory_shared_ray_used",t.zMemorySharedRayUsed);d.insert("zmemory_atlas_active",int(t.zMemoryAtlasActive));
    d.insert("zmemory_split_vertices",double(t.zMemorySplitVertices));d.insert("zmemory_depth_only_indices",double(t.zMemoryDepthOnlyIndices));
    d.insert("lt25_depth_runs",int(t.lt25DepthRuns));d.insert("lt25_depth_plan_used",t.lt25DepthPlanUsed);d.insert("lt25_depth_reordered",t.lt25DepthReordered);
    const auto& zt=t.zMemoryGpuTiming;d.insert("zmemory_gpu_valid",zt.valid);
    if(zt.valid){d.insert("zmemory_gpu_sample_frame",double(zt.frame));d.insert("zmemory_gpu_sample_age",double(zt.age));
        d.insert("zmemory_gpu_sample_hour",double(zt.hour));d.insert("zmemory_gpu_sample_eye_x",double(zt.eye[0]));d.insert("zmemory_gpu_sample_eye_y",double(zt.eye[1]));d.insert("zmemory_gpu_sample_eye_z",double(zt.eye[2]));
        d.insert("zmemory_gpu_sample_width",zt.width);d.insert("zmemory_gpu_sample_height",zt.height);
        d.insert("zmemory_gpu_compute_ms",zt.computeMs);d.insert("zmemory_gpu_optical_ms",zt.opticalMs);d.insert("zmemory_gpu_main_ms",zt.mainMs);d.insert("zmemory_gpu_copy_ms",zt.copyMs);d.insert("zmemory_gpu_total_ms",zt.totalMs);
        d.insert("lt25_depth_prepass_valid",zt.depthPrepassValid);
        if(zt.depthPrepassValid)d.insert("lt25_depth_prepass_ms",zt.depthPrepassMs);
        d.insert("lt2_pipeline_valid",zt.pipelineValid);
        if(zt.pipelineValid){d.insert("lt2_ia_vertices",double(zt.iaVertices));d.insert("lt2_ia_primitives",double(zt.iaPrimitives));d.insert("lt2_vs_invocations",double(zt.vsInvocations));d.insert("lt2_clip_invocations",double(zt.clipInvocations));d.insert("lt2_clip_primitives",double(zt.clipPrimitives));d.insert("lt2_ps_invocations",double(zt.psInvocations));}
    }
    d.insert("threads",double(t.threads));
    d.insert("dx_light_reference_count",double(t.dxLightReferenceCount));
    d.insert("dx_light_submitted_count",double(t.dxLightSubmittedCount));
    d.insert("planar_reflection_rendered",t.planarReflectionRendered);
    d.insert("luma_probe_lighting_enabled",t.lumaProbeLightingEnabled);
    d.insert("luma_adaptive_enabled",t.lumaAdaptiveEnabled);
    d.insert("geometry_preparation_enabled",t.geometryPreparationEnabled);
    d.insert("avx2",t.avx2);
    d.insert("dx_r001_enabled",t.dxR001Enabled);
    d.insert("escargot_map_ms",double(t.escProfile.mapMs));
    d.insert("escargot_allocation_ms",double(t.escProfile.allocationMs));
    d.insert("escargot_upload_ms",double(t.escProfile.uploadMs));
    d.insert("escargot_optical_submit_ms",double(t.escProfile.opticalSubmitMs));
    d.insert("escargot_wait_ms",double(t.escProfile.waitMs));
    d.insert("escargot_upload_bytes",double(t.escProfile.uploadBytes));
    d.insert("ze2_light_triangles",double(t.escProfile.ze2LitTriangles));
    d.insert("ze2_light_saved_triangles",double(t.escProfile.ze2SavedTriangles));
    d.insert("ze2_light_groups",double(t.escProfile.ze2LightGroups));
    d.insert("ze2_light_dispatch_skipped",t.escProfile.ze2LightDispatchSkipped);
    d.insert("lt25_light_block_hits",double(t.escProfile.lt25LightBlockHits));
    d.insert("lt25_light_block_misses",double(t.escProfile.lt25LightBlockMisses));
    d.insert("lt25_light_key_reset",t.escProfile.lt25LightKeyReset);
    d.insert("escargot_layer_pixels",double(t.escProfile.layerPixels));
    d.insert("escargot_scissor_pixels",double(t.escProfile.scissorPixels));
    d.insert("escargot_resident_geometry_bytes",double(t.escProfile.residentGeometryBytes));
    d.insert("escargot_draws",double(t.escProfile.draws));
    d.insert("escargot_cache_hit",t.escProfile.cacheHit);d.insert("escargot_completed",t.escProfile.completed);
    if(t.gpuTimingValid){d.insert("gpu_draw_ms",t.gpuDrawMs);d.insert("gpu_transfer_ms",t.gpuTransferMs);d.insert("gpu_total_ms",t.gpuTotalMs);}
    if(t.escProfile.gpuValid){d.insert("escargot_gpu_total_ms",t.escProfile.gpuTotalMs);d.insert("escargot_gpu_compute_ms",t.escProfile.computeGpuMs);d.insert("escargot_gpu_main_ms",t.escProfile.mainGpuMs);d.insert("escargot_gpu_copy_ms",t.escProfile.copyGpuMs);}
    
    d.insert("msaa",int(context.msaa));d.insert("anisotropy",int(context.anisotropy));d.insert("texture_resolution",context.textureResolution);
    d.insert("system_ram_percent",context.ramPercent);d.insert("queued_requests",double(context.queued));d.insert("rejected_frames",double(context.rejected));
    if(context.sceneValid){d.insert("scene_triangles",double(context.triangles));d.insert("scene_materials",double(context.materials));d.insert("scene_lights",double(context.lights));}
    d.insert("escargot_selected",outcome.telemetryEscargot);
    d.insert("edge_aa",outcome.telemetryEdgeAA);d.insert("progressive",outcome.telemetryProgressive);d.insert("denoise",outcome.telemetryDenoise);
    d.insert("samples",int(outcome.telemetrySamples));d.insert("bounces",int(outcome.telemetryBounces));
    d.insert("worker_ms",outcome.telemetryWallMs);d.insert("shadow_build_ms",outcome.telemetryShadowBuildMs);
    const auto& e=outcome.escargotTelemetry;d.insert("escargot_plan_valid",e.available);
    if(e.available){
    d.insert("escargot_plan_catalogue",double(e.catalogue));
    d.insert("escargot_plan_patches",double(e.patches));
    d.insert("escargot_plan_visible",double(e.visible));
    d.insert("escargot_plan_water",double(e.water));
    d.insert("escargot_plan_rays",double(e.rays));
    d.insert("escargot_plan_receivers",double(e.receivers));
    d.insert("escargot_plan_curved",double(e.curved));
    d.insert("escargot_plan_deferred",double(e.deferred));
    d.insert("escargot_plan_sources",double(e.sources));
    d.insert("escargot_plan_triangles",double(e.triangles));
    d.insert("escargot_plan_submitted_triangles",double(e.submittedTriangles));
    d.insert("escargot_plan_omitted",double(e.omitted));
    d.insert("escargot_plan_mini",double(e.mini));
    d.insert("escargot_plan_lighting_samples",double(e.lightingSamples));
    d.insert("escargot_plan_reused",e.reused);
    d.insert("escargot_plan_total_ms",double(e.totalMs));
    d.insert("escargot_async_rank_hits",double(e.asyncRankHits));
    d.insert("escargot_plan_receiver_ms",double(e.receiverMs));
    d.insert("escargot_plan_discover_ms",double(e.discoverMs));
    d.insert("escargot_plan_rank_ms",double(e.rankMs));
    d.insert("escargot_plan_cull_ms",double(e.cullMs));
    d.insert("escargot_plan_sort_ms",double(e.sortMs));
    d.insert("escargot_plan_emit_ms",double(e.emitMs));
    d.insert("escargot_plan_tested_objects",double(e.testedObjects));
    d.insert("escargot_plan_tested_triangles",double(e.testedTriangles));
    d.insert("escargot_plan_locked_kept",double(e.lockedKept));
    d.insert("escargot_plan_locked_lost",double(e.lockedLost));
    d.insert("escargot_plan_index_visits",double(e.indexVisits));
    d.insert("escargot_plan_distance_excluded",double(e.distanceExcluded));
    d.insert("escargot_plan_budget_cutoffs",double(e.budgetCutoffs));
    d.insert("escargot_resident_plan_signature",QString::number(static_cast<qulonglong>(e.residentPlanSignature),16).rightJustified(16,'0'));
    }
    d.insert("optical_mode",opticalMode(outcome.renderer,outcome.escargotTelemetry.available,
                                        outcome.zReflectEnabled));
    d.insert("lt2_enabled",t.lumaTrace2Enabled);d.insert("lt2_pending",t.lumaTrace2Pending);
    d.insert("lt2_prepare_enabled",outcome.lt2PrepEnabled);
    d.insert("lt2_prepare_hit",outcome.lt2PrepHit);
    d.insert("lt25_visibility_memo_hit",outcome.lt25VisibilityMemoHit);
    d.insert("lt25_fast_visibility",outcome.lt25FastVisibility);
    d.insert("lt2_prepare_visibility_used",t.lt2PreparedVisibilityUsed);d.insert("lt2_experimental_batch_used",t.lt2ExperimentalBatchUsed);
    d.insert("lt2_transparent_upload_reused",t.lt2TransparentUploadReused);
    d.insert("lt25_constant_uploads",double(t.lt25ConstantUploads));
    d.insert("lt25_constant_upload_skips",double(t.lt25ConstantUploadSkips));
    d.insert("lt25_constant_bytes_skipped",double(t.lt25ConstantBytesSkipped));
    d.insert("lt25_range_active",t.lt25RangeActive);d.insert("lt25_range_calls",double(t.lt25RangeCalls));
    d.insert("lt25_range_bytes",double(t.lt25RangeBytes));d.insert("lt25_range_full_bytes",double(t.lt25RangeFullBytes));
    d.insert("lt25_radiance_reused",t.lt25RadianceReused);
    d.insert("lt25_probe_reused",t.lt25ProbeReused);
    d.insert("lt25_surface_reused",t.lt25SurfaceReused);
    d.insert("lt2_present_ms",t.lt2PresentMs);
    d.insert("lt2_cpu_before_present_ms",t.lt2CpuBeforePresentMs);
    d.insert("lt2_prepare_visibility_chunks",double(t.lt2PreparedVisibilityChunks));
    d.insert("lt2_prepare_compute_ms",outcome.lt2PrepMs);
    d.insert("lt2_prepare_age_ms",outcome.lt2PrepAgeMs);
    d.insert("lt2_prepare_submitted",double(outcome.lt2PrepCounters.submitted));
    d.insert("lt2_prepare_replaced",double(outcome.lt2PrepCounters.replaced));
    d.insert("lt2_prepare_completed",double(outcome.lt2PrepCounters.completed));
    d.insert("lt2_prepare_hits",double(outcome.lt2PrepCounters.hits));
    d.insert("lt2_prepare_misses",double(outcome.lt2PrepCounters.misses));
    d.insert("lt2_prepare_executed",double(outcome.lt2PrepCounters.executed));
    d.insert("lt2_prepare_discarded",double(outcome.lt2PrepCounters.discarded));
    d.insert("lt2_prepare_failed",double(outcome.lt2PrepCounters.failed));
    d.insert("lt2_prepare_worker_total_ms",outcome.lt2PrepCounters.workMs);
    d.insert("lt15_enabled",t.lumaTrace15Enabled);d.insert("lt15_updated",t.lumaTrace15Updated);
    d.insert("lt15_charts",double(t.lumaTrace15Charts));d.insert("lt15_mapped",double(t.lumaTrace15Mapped));
    d.insert("lt15_visibility_cells",double(t.lumaTrace15VisibilityCells));d.insert("lt15_light_jobs",double(t.lumaTrace15LightJobs));
    d.insert("lt15_ray_cap",double(t.lumaTrace15RayCap));d.insert("lt15_budget_checks",double(t.lumaTrace15BudgetChecks));d.insert("lt15_blocker_checks",double(t.lumaTrace15BlockerChecks));
    d.insert("lt2_screen_active",t.lumaTrace2ScreenActive);d.insert("lt2_applied_budget",double(t.lumaTrace2AppliedBudget));
    d.insert("lt2_submitted",double(t.lumaTrace2Submitted));d.insert("lt2_capacity",double(t.lumaTrace2Capacity));
    d.insert("lt2_cached_slots",double(t.lumaTrace2Cached));
    d.insert("lt2_active_slots",double(t.lumaTrace2Active));
    d.insert("lt2_desired_slots",double(t.lumaTrace2Desired));
    d.insert("lt2_incident_receivers",double(t.lumaTrace2IncidentReceivers));
    if(t.lumaTrace2Enabled)for(int level=0;level<5;++level)
        d.insert(QStringLiteral("lt2_level_%1").arg(level),double(t.lumaTrace2Levels[size_t(level)]));
    d.insert("msaa_requested",context.msaa);d.insert("anisotropy_requested",context.anisotropy);
    if(t.rasterMsaaActual){d.insert("msaa_actual",int(t.rasterMsaaActual));d.insert("backend_msaa_requested",int(t.rasterMsaaRequested));}
    if(t.rasterAnisotropyActual>0)d.insert("anisotropy_actual",double(t.rasterAnisotropyActual));
    if(t.rasterPresentMode)d.insert("present_mode_code",int(t.rasterPresentMode));
    return d;
}
}
