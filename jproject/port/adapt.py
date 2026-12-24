"""Pinned, narrow source adapters; upstream checkout remains unchanged."""
from pathlib import Path
import hashlib, json

def prepare(src: Path, out: Path):
    out.mkdir(parents=True,exist_ok=True)
    changes={
      'module.cpp':('src/core/module.cpp', '            MemoryPatcher::OnGameLoaded();', '''            // Title-owned transaction, before guest entry and static patch decoding.
            if (lower_name == "eboot.bin") {
                std::vector<std::pair<uintptr_t,size_t>> mod_segments;
                for (u16 j=0;j<elf_header.e_phnum;++j) {
                    const auto& h=elf_pheader[j];
                    if(h.p_type==PT_LOAD && (h.p_flags&PF_EXEC))
                        mod_segments.emplace_back(base_virtual_addr+h.p_vaddr,h.p_filesz);
                }
                JStarsStageFrameProfile::enabled = JStarsPerformance::DetailedEnabled();
                if (JStarsNetworkInput::connection_online)
                    JStarsTraining::Live::around_native_battle_driver = &JStarsRollback::NativeBattleInput::RunLockstep;
                JStarsTraining::Live::Prepare(base_virtual_addr,base_size,JStarsMotionProbe::fast_r2_animations);
                if (JStarsGalleryReplay::enabled) JStarsGalleryReplayNative::Prepare(base_virtual_addr,base_size);
                if (JStarsTag::preview_enabled) {
                    JStarsVoicePool::Prepare(base_virtual_addr,base_size,JStarsTraining::Live::gate);
                }
                JStarsOnlineTeamLobby::Prepare(base_virtual_addr,base_size);
                JStarsAutoLock::Prepare(base_virtual_addr,base_size);
                JStarsAutoLockCamera::Prepare(base_virtual_addr,base_size);
                JStarsAutoLockControls::Prepare(base_virtual_addr,base_size);
                JStarsBattleCamera::Prepare(base_virtual_addr,base_size);
                if (JStarsNetworkInput::connection_online)
                    JStarsRollback::NativeBattleInput::PrepareLockstep(base_virtual_addr,base_size);
                JStarsStageVisibility::Prepare(base_virtual_addr,base_size);
                JStarsAirYaw::Prepare(base_virtual_addr,base_size);
                JStarsJustaway::Prepare(base_virtual_addr,base_size);
                JStarsTsunaStamina::Prepare(base_virtual_addr,base_size);
                JStarsLimitBurst::Prepare(base_virtual_addr,base_size,JStarsRate::mode,
                                          &JStarsTraining::Live::TeamFighters);
                JStarsEffortCounter::Prepare(base_virtual_addr,base_size);
                JStarsTagAssist::Prepare(base_virtual_addr,base_size);
                JStarsYusukeRecovery::Prepare(base_virtual_addr,base_size);
                JStarsLuffyLanding::Prepare();
                JStarsDeathBeam::Prepare(base_virtual_addr);
                JStarsCrumple::Prepare(base_virtual_addr,base_size);
                JStarsKenshinCancel::Prepare(base_virtual_addr,base_size);
                JStarsCharacterCharge::Prepare(base_virtual_addr);
                JStarsNube::Prepare(base_virtual_addr,base_size);
                JStarsAceSasuke::Prepare(base_virtual_addr,base_size);
                JStarsVegeta::Prepare(base_virtual_addr);
                JStarsCharacterBugfixes::Prepare(base_virtual_addr);
                JStarsToriko::Prepare(base_virtual_addr,base_size);
                JStarsNarutoAwakened::Prepare(base_virtual_addr,base_size);
                JStarsTsunaSpecials::Prepare(base_virtual_addr,base_size);
                JStarsToguro::Prepare(base_virtual_addr,base_size);
                JStarsColorPaletteRender::Prepare(base_virtual_addr,base_size,&JStarsYusukeRecovery::RetainsAwakenedModel);
                JStarsColorPaletteUi::Prepare(base_virtual_addr,base_size);
                JStarsMadaraTree::Prepare(base_virtual_addr,base_size);
                JStarsLuckymanSquare::Prepare(base_virtual_addr,base_size);
                JStarsKnockback::Prepare(base_virtual_addr,base_size);
                if (JStarsMotionProbe::fast_r2_animations || JStarsRate::mode == 60)
                    JStarsFriezaCharge::Prepare(base_virtual_addr,base_size);
                JStarsOpeningMovie::Prepare(base_virtual_addr,base_size);
                JStarsCustomBgm::Prepare(base_virtual_addr,base_size);
                JStarsControlSettingsMenu::Prepare(base_virtual_addr,base_size);
                JStarsDestroyedStage::Prepare(base_virtual_addr,base_size);
                JStarsVoltage::Prepare(base_virtual_addr,base_size);
                JStarsBurstTypes::Prepare(base_virtual_addr,base_size);
                JStarsStageFrameProfile::Prepare(base_virtual_addr,base_size);
                JStarsRollbackWorkerHooks::Prepare(base_virtual_addr,base_size);
                JStarsRollbackClockHooks::Prepare(base_virtual_addr,base_size);
                JStarsRollbackHealthHooks::Prepare(base_virtual_addr,base_size);
                JStarsBurstTypes::PrepareHealthRecovery(base_virtual_addr,base_size);
                JStarsRollbackHealthReconcileHooks::Prepare(base_virtual_addr,base_size);
                JStarsRollbackFighterLifecycleHooks::Prepare(base_virtual_addr,base_size);
                JStarsRollbackBattleScope::Prepare(base_virtual_addr,base_size);
                JStarsStageTrace::Prepare(base_virtual_addr,base_size);
                JStarsMotionProbe::Prepare(base_virtual_addr,base_size);
                JStarsReplus::Prepare(base_virtual_addr,base_size);
                JStarsNarutoGuard::Prepare(base_virtual_addr,base_size);
                JStarsRadialBlur::Prepare(base_virtual_addr,base_size);
                JStarsDualHud::Prepare(base_virtual_addr,base_size);
                JStarsGraphics::FrontendCanvas::Prepare(base_virtual_addr,base_size);
                JStarsGraphics::AspectRenderer::Prepare(base_virtual_addr,base_size);
                JStarsGraphics::PrepareMenuText(base_virtual_addr,base_size);
                JStarsGraphics::PrepareHudAspect(base_virtual_addr,base_size);
                std::ranges::sort(JStarsMods::plan.patches, {}, &JStarsMods::Patch::rva);
                JStarsMods::Apply(base_virtual_addr,base_size,mod_segments);
                JStarsGraphics::module_base.store(base_virtual_addr,std::memory_order_release);
                JStarsRate::Loaded(base_virtual_addr,base_size);
                JStarsOnline::LoadImage(base_virtual_addr,base_size);
                LOG_INFO(Loader, "JSTARS_MOD_TRANSACTION patches={}", JStarsMods::transaction.Count());
            }'''),
      'fs.cpp':('src/core/file_sys/fs.cpp', '''        if (auto mods = probe_overlay(host_folder, "-mods")) {
            stack.push_back(std::move(mods));
        }''', '''        // Only explicitly admitted, immutable per-session overrides.
        if (!JStarsMods::Overlay().empty()) {
            auto mods = CreateBackend(JStarsMods::Overlay(), true);
            JStarsMods::Require(bool(mods), "cannot mount override snapshot");
            stack.push_back(std::move(mods));
        }''')}
    evidence={}
    for name,(relative,before,after) in changes.items():
        original=(src/relative).read_text(encoding='utf-8')
        if original.count(before)!=1:raise RuntimeError('Pinned adapter anchor changed: '+relative)
        headers=('frame_rate.hpp','training_runtime.hpp','knockback_timing.hpp','auto_lock_on.hpp','auto_lock_controls.hpp','auto_lock_camera.hpp','stage_visibility.hpp')
        if name=='module.cpp':headers+=('menu_text_viewport.hpp','online_trace.hpp','online_team_lobby.hpp','replus_dash.hpp','replus_air_yaw.hpp','replus_tsuna_specials.hpp','replus_tsuna_stamina.hpp','replus_naruto_guard.hpp','radial_blur.hpp','local_dual_hud.hpp','replus_frieza_charge.hpp','replus_limit_burst.hpp','replus_effort_counter.hpp','replus_crumple.hpp','replus_kenshin_cancel.hpp','character_charge.hpp','madara_tree.hpp','replus_nube.hpp','tag_assist_runtime.hpp','yusuke_recovery.hpp','replus_luffy_landing.hpp','death_beam_repeat.hpp','stage_trace.hpp','destroyed_stage.hpp','opening_movie.hpp','rollback_worker_hooks.hpp','rollback_clock_hooks.hpp','rollback_health_hooks.hpp','rollback_health_timed_hooks.hpp')
        if name=='module.cpp':headers+=('rollback_health_reconcile_hooks.hpp',)
        if name=='module.cpp':headers+=('rollback_fighter_lifecycle_hooks.hpp',)
        if name=='module.cpp':headers+=('rollback_battle_scope_trace.hpp',)
        if name=='module.cpp':headers+=('voice_stream_pool.hpp','custom_bgm.hpp','gallery_replay_native.hpp')
        if name=='module.cpp':headers+=('control_settings_menu.hpp','frontend_canvas.hpp','aspect_renderer.hpp')
        if name=='module.cpp':headers+=('rollback_native_battle_input.hpp',)
        if name=='module.cpp':headers+=('replus_voltage.hpp','replus_justaway.hpp','replus_ace_sasuke.hpp','replus_vegeta.hpp','replus_character_bugfixes.hpp','replus_toriko.hpp','replus_naruto_awakened.hpp','replus_burst_types.hpp','replus_toguro.hpp','replus_color_palette_render.hpp','replus_color_palette_ui.hpp','replus_luckyman_square.hpp')
        result=''.join('#include "'+(Path(__file__).parent/header).as_posix()+'"\n'
                       for header in headers)+original.replace(before,after)
        from online_adapt import adapt_hosted_math
        if name=='module.cpp': result=adapt_hosted_math(result)
        dest=out/name
        if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
        evidence[name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/core/libraries/kernel/file_system.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    before='''    // Invalidate up to the actual number of bytes that could be read.
    const auto remaining = file->GetSize() - file->Tell();
    memory->InvalidateMemory(reinterpret_cast<VAddr>(buf), std::min<u64>(nbytes, remaining));
    if (file_buf.capacity() < nbytes) {
        file_buf.reserve(nbytes);
    }
    s64 bytes = file->Read(file_buf.data(), nbytes);
    if (bytes < 0) {
        return bytes;
    }
    std::memcpy(buf, file_buf.data(), bytes);'''
    after='''    if (file_buf.size() < nbytes) {
        file_buf.resize(nbytes);
    }
    if (nbytes == 0) return 0;
    const s64 bytes = file->Read(file_buf.data(), nbytes);
    if (bytes <= 0) return bytes;
    // Reading into staging gives the exact guest write range without a size query
    // that flushes the host stream between successive buffered reads on Proton.
    memory->InvalidateMemory(reinterpret_cast<VAddr>(buf), bytes);
    std::memcpy(buf, file_buf.data(), bytes);'''
    if original.count(before)!=1 or original.count('#include "kernel.h"')!=1:
        raise RuntimeError('Pinned guest read implementation changed')
    result=original.replace(before,after).replace('#include "kernel.h"', '#include "core/libraries/kernel/kernel.h"')
    dest=out/'file_system.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/core/libraries/avplayer/avplayer_source.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    anchor='    const auto attach_custom_io = [&]() {'
    # Windows native path.string() uses the active code page. FFmpeg's
    # filename API takes UTF-8, including when it opens a fallback path.
    open_host='''    const auto open_host = [&](const std::filesystem::path& file) {
        const auto filename = Common::FS::PathToUTF8String(file);
        LOG_INFO(Lib_AvPlayer, "Opening {} from host path {}", path, filename);
        const int result = avformat_open_input(&context, filename.c_str(), nullptr, nullptr);
        if (result < 0) {
            LOG_ERROR(Lib_AvPlayer, "Could not open {}: {} ({})", path, av_err2str(result), result);
        }
        return result >= 0;
    };

'''
    edits=[
        ('#include "common/alignment.h"', '#include "common/alignment.h"\n#include "common/path_util.h"'),
        (anchor,open_host+anchor),
        ('''                LOG_INFO(Lib_AvPlayer, "Opening {} directly from host path {}", path,
                         host->string());
                if (AVPLAYER_IS_ERROR(
                        avformat_open_input(&context, host->string().c_str(), nullptr, nullptr)))''',
         '                if (!open_host(*host))'),
        ('''            LOG_INFO(Lib_AvPlayer, "Opening {} via GetHostPath fallback {}", path,
                     filepath.string());
            if (AVPLAYER_IS_ERROR(
                    avformat_open_input(&context, filepath.string().c_str(), nullptr, nullptr)))''',
         '            if (!open_host(filepath))')]
    result=original
    for before,after in edits:
        if result.count(before)!=1:raise RuntimeError('Pinned movie file opener changed: '+relative)
        result=result.replace(before,after)
    dest=out/'avplayer_source.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/core/address_space.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    anchor='''        ASSERT_MSG(backing_handle, "{}", Common::GetLastErrorMsg());'''
    if original.count(anchor)!=1:raise RuntimeError('Pinned physical backing adapter anchor changed')
    result=original.replace(anchor,'''        if (!backing_handle) {
            const DWORD error = GetLastError();
            if (error == ERROR_NO_SYSTEM_RESOURCES || error == ERROR_COMMITMENT_LIMIT ||
                error == ERROR_NOT_ENOUGH_MEMORY) {
                LOG_WARNING(Core, "Physical backing of {} bytes hit Windows commit pressure ({}); trying a temporary file",
                            BackingSize, error);
                backing_handle = JStarsMemory::CreateTemporaryBacking(BackingSize);
            }
        }
        if (!backing_handle) {
            throw std::runtime_error("Unable to create Windows guest-memory backing (" +
                                     std::to_string(GetLastError()) + ")");
        }''')
    result=result.replace('#include "libraries/error_codes.h"','#include "core/libraries/error_codes.h"')
    result='#include "'+(Path(__file__).parent/'windows_memory_backing.hpp').as_posix()+'"\n'+result
    dest=out/'address_space.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/video_core/renderer_vulkan/vk_presenter.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    before='''        if (!swapchain.Present()) {
            swapchain.Recreate(window.GetWidth(), window.GetHeight());
        }'''
    after='''        if (!swapchain.Present()) {
            swapchain.Recreate(window.GetWidth(), window.GetHeight());
        } else if (!is_reusing_frame && is_game_frame) {
            JStarsGraphics::ReportRenderSize();
            JStarsFrames::Present();
        }'''
    if original.count(before)!=1:raise RuntimeError('Presenter adapter anchor changed')
    fit='''                const auto imgRect =
                    FitImage(game_width, game_height, (s32)contentArea.x, (s32)contentArea.y);'''
    if original.count(fit)!=1:raise RuntimeError('Presenter aspect adapter anchor changed')
    sizing='''    expected_frame_width = width;
    if (ratio > expected_ratio) {'''
    if original.count(sizing)!=1:raise RuntimeError('Presenter upscaling size anchor changed')
    result=''.join('#include "'+(Path(__file__).parent/header).as_posix()+'"\n'
                   for header in ('frame_metrics.hpp','graphics_settings.hpp'))
    result+=original.replace(before,after).replace(fit,'''                const auto presentation_aspect = JStarsGraphics::PresentationAspectSize();
                const auto imgRect = presentation_aspect && !Libraries::SystemService::IsSplashVisible()
                        ? FitImage(presentation_aspect->width, presentation_aspect->height,
                                   (s32)contentArea.x, (s32)contentArea.y)
                        : JStarsGraphics::stretch_output && !JStarsGraphics::aspect_ratio
                        ? vk::Rect2D{{0, 0}, {static_cast<u32>(std::max(0.f, contentArea.x)),
                                             static_cast<u32>(std::max(0.f, contentArea.y))}}
                        : FitImage(game_width, game_height, (s32)contentArea.x, (s32)contentArea.y);''')
    result=result.replace(sizing,'''    expected_frame_width = width;
    if (const auto aspect = JStarsGraphics::PresentationAspectSize()) {
        const auto rect = FitImage(aspect->width, aspect->height, width, height);
        expected_frame_width = rect.extent.width;
        expected_frame_height = rect.extent.height;
        return;
    }
    if (JStarsGraphics::stretch_output && !JStarsGraphics::aspect_ratio) {
        return;
    }
    if (ratio > expected_ratio) {''')
    from local_dual_adapt import presenter
    result=presenter(result)
    from presentation_latency_adapt import instrument_presenter
    result=instrument_presenter(result)
    dest=out/'vk_presenter.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/video_core/renderer_vulkan/vk_swapchain.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    from local_dual_adapt import swapchain
    from videoout_pacing_adapt import adapt_primary_mode
    result=adapt_primary_mode(swapchain(original))
    dest=out/'vk_swapchain.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/common/thread.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    from windows_timer_adapt import adapt_thread
    result=adapt_thread(original)
    dest=out/'thread.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/core/libraries/videoout/driver.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    from videoout_pacing_adapt import adapt_driver
    from local_dual_adapt import tag_flip_driver, tag_eop_flip
    result=tag_flip_driver(adapt_driver(original))
    from presentation_latency_adapt import instrument_videoout
    result=instrument_videoout(result)
    dest=out/'videoout_driver.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    relative='src/core/libraries/videoout/video_out.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    result=tag_eop_flip(original)
    dest=out/'video_out.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    from render_cost_adapt import adapt_render_cost
    evidence.update(adapt_render_cost(src,out))
    relative='src/video_core/buffer_cache/buffer_cache.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    residency_log='LOG_INFO(Render, "Making range start={}, end={} resident", backing.start, backing.end);'
    if original.count(residency_log)!=1:raise RuntimeError('Pinned buffer residency log changed')
    result=original.replace(residency_log,residency_log.replace('LOG_INFO','LOG_DEBUG'))
    from render_cache_adapt import buffer_cache as adapt_buffer_cache
    result=adapt_buffer_cache(result)
    dest=out/'buffer_cache.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:dest.write_text(result,encoding='utf-8')
    evidence[dest.name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    from render_image_lookup_adapt import adapt_image_lookup
    evidence.update(adapt_image_lookup(src,out))
    from controller_adapt import adapt_controllers
    evidence.update(adapt_controllers(src,out))
    from startup_cache_adapt import adapt_startup_cache
    evidence.update(adapt_startup_cache(src,out))
    from online_adapt import adapt_online
    evidence.update(adapt_online(src,out))
    (out/'adapters.json').write_text(json.dumps(evidence,indent=2))
