// SPDX-FileCopyrightText: 2026 Project Recomp contributors
// SPDX-FileCopyrightText: 2025-2026 shadPS4 Emulator Project (initialization sequence)
// SPDX-License-Identifier: GPL-2.0-or-later
// Adapted from src/main.cpp at the revision in upstream.lock.json.
#include "title_gate.hpp"
#include "mods.hpp"
#include "controller_bridge.hpp"
#include "controller_tests.hpp"
#include "controller_profiles.hpp"
#include "battle_control_settings.hpp"
#include "profile_lock.hpp"
#include "frame_metrics.hpp"
#include "graphics_settings.hpp"
#include "hud_aspect.hpp"
#include "menu_text_viewport.hpp"
#include "frame_rate.hpp"
#include "adventure_timing.hpp"
#include "knockback_timing.hpp"
#include "startup_credits.hpp"
#include "training_runtime.hpp"
#include "gallery_replay_native.hpp"
#include "replus_effort_counter.hpp"
#include "destroyed_stage.hpp"
#include "training_tools_overlay.hpp"
#include "custom_bgm.hpp"
#include "replus_color_palette_assets.hpp"
#include "replus_color_palette_overlay.hpp"
#include "common/singleton.h"
#include "input/controller.h"
#include "mod_fs_test.hpp"
#include "common/path_util.h"
#include "recomplauncher_paths.hpp"
#include "core/file_sys/fs.h"
#include <iostream>
#include <optional>
#include <vector>
#include "common/key_manager.h"
#include "common/logging/log.h"
#include "core/debugger.h"
#include "core/emulator_settings.h"
#include "core/ipc/ipc.h"
#include "core/user_settings.h"
#include "emulator.h"
#include "online_trace.hpp"
#include "online_build_identity.hpp"
#include "online_data_identity.hpp"
#include "private_server.hpp"
#include "shadnet/server_probe.h"
#include "gameplay_route_probe.hpp"
#include "latency_probe.hpp"
#include "replus_dash.hpp"
#include "replus_air_yaw.hpp"
#include "replus_naruto_guard.hpp"
#include "radial_blur.hpp"
#include "local_dual_hud.hpp"
#include "local_dual_perf.hpp"
#include "auto_lock_on.hpp"
#include "auto_lock_controls.hpp"
#include "auto_lock_camera.hpp"
#include "stage_visibility.hpp"
#include "stage_frame_profile.hpp"
#include "rollback_trace_runtime.hpp"
#include "rollback_worker_hooks.hpp"
#include "rollback_worker_copy_trace.hpp"
#include "rollback_battle_scope_trace.hpp"
#include "rollback_clock_trace.hpp"
#include "rollback_health_trace.hpp"
#include "release_gameplay_policy.hpp"
#include <bit>
static void add_internal_resolution_patches(JStarsGraphics::WindowSize size) {
    // Keep the scene, composition and flip buffers at the same extent.
    // Preserve RDX, which holds the original display-mode ID for +08.
    auto output=JStarsMods::Hex("488b9578ffffff41c747180000000041c7471c00000000909090909090");
    std::memcpy(output.data()+11,&size.width,sizeof(size.width));
    std::memcpy(output.data()+19,&size.height,sizeof(size.height));
    JStarsMods::plan.patches.push_back({"builtin-graphics:output-size",0x37592a,
        JStarsMods::Hex("488d055fdf1c00488b9578ffffff8b0cd041894f188b44d0044189471c"),
        std::move(output)});
    auto add = [](size_t rva, const char* original, uint32_t dimension) {
        auto bytes=JStarsMods::Hex("b800000000");
        std::memcpy(bytes.data()+1,&dimension,sizeof(dimension));
        JStarsMods::plan.patches.push_back(
            {"builtin-graphics:scene-size",rva,JStarsMods::Hex(original),std::move(bytes)});
    };
    add(0x375947,"428b44eda0",size.width);
    add(0x375950,"428b44eda4",size.height);
    if(!JStarsGraphics::aspect_ratio && JStarsGraphics::IsWide(size)){
        JStarsMods::plan.patches.push_back({"builtin-graphics:wide-aspect",0x335ace,
            JStarsMods::Hex("c5fa10057a272500c3"),JStarsMods::Hex("eb0790909090909090")});
    }
    auto& patches=JStarsMods::plan.patches;
    std::ranges::sort(patches,{},&JStarsMods::Patch::rva);
}
namespace JStarsRenderCache {int VerifyLayouts();}
static int run_title(int argc,char* argv[]) {
    try {
        if(argc==2 && std::string_view(argv[1])=="--verify-release-policy"){
            std::cout<<JStarsReleasePolicy::Marker<<'\n';return 0;
        }
        if(argc==2 && std::string(argv[1])=="--verify-render-cache")return JStarsRenderCache::VerifyLayouts();
        if(argc==2 && std::string(argv[1])=="--controller-probe")return JStarsInput::Probe();
        if(argc==2 && std::string(argv[1])=="--test-controllers")return JStarsControllerTests();
        if(argc==2 && std::string_view(argv[1])=="--test-controller-profiles")return JStarsControllerProfileTests();
        if(argc==2 && std::string_view(argv[1])=="--controller-config-probe")return JStarsControllerProbe::Run();
        if(argc==2 && std::string(argv[1])=="--test-gameplay-route")return JStarsGameplay::ProbeRoute();
        if(argc==3 && std::string(argv[1])=="--test-latency-loopback"){
            JStarsLatency::Probe(std::filesystem::u8path(argv[2]));
            std::quick_exit(0);
        }
        if(argc==2 && std::string(argv[1])=="--version") {
            std::cout<<"J-Stars Project Recomp Windows compatibility runtime (architecture pivot)\nshadPS4 "<<JSTARS_CORE_REV<<"\n";return 0;
        }
        if(argc==3 && std::string(argv[1])=="--test-mod-filesystem")return JStarsModFsTest(std::filesystem::u8path(argv[2]));
        std::filesystem::path game,firmware,override_root,mod_config,session;std::optional<bool> fullscreen,fps;bool append_log=false;int wait_pid=0,frame_rate=30;std::vector<std::string> guest_args;
        std::filesystem::path shader_cache_directory, launcher_hud;
        bool skip_startup_credits=true;
        std::string online_server;
        bool validate_game=false, probe_online=false, public_shadnet=false, trace_latency=false;
        // Opt-in capture through the regular launcher/account flow. Validation
        // still exits before tracing starts; normal releases keep it disabled.
        if(const auto* value=std::getenv("JSTARS_TRACE_LATENCY"))
            trace_latency=std::string_view(value)=="1";
        unsigned short online_port=31313, webapi_port=0;
        std::optional<int> hosted_frame_rate;
        bool global_signin_preview=false;
        bool naruto_clone_test=false;
        bool destroyed_variant=false;
        bool rollback_phase_trace=false;
        bool rollback_clock_steps=false;
        bool rollback_health_steps=false;
        bool rollback_worker_copy=false;
        bool rollback_battle_scope=false;
        std::string_view distribution_ruleset;
        std::optional<JStarsGraphics::WindowSize> window_size;
        std::optional<JStarsGraphics::WindowSize> internal_resolution;
        std::string_view aspect_label;
        bool legacy_text_size=false;
        std::optional<bool> dual_window;
        std::optional<bool> tag_battle;
        std::optional<bool> vsync, fsr;
        std::optional<bool> rcas, hdr;
        std::optional<int> rcas_attenuation;
        bool borderless=false;
        for(int i=1;i<argc;++i){std::string arg=argv[i];
            if(arg=="--game" || arg=="-g") {JStars::check(i+1<argc,"--game requires a path");game=std::filesystem::path(reinterpret_cast<const char8_t*>(argv[++i]));}
            else if(arg=="--firmware") {JStars::check(i+1<argc,"--firmware requires a directory");firmware=std::filesystem::path(reinterpret_cast<const char8_t*>(argv[++i]));}
            else if(arg=="--override-root"){JStars::check(i+1<argc,"--override-root requires a directory");override_root=std::filesystem::path(reinterpret_cast<const char8_t*>(argv[++i]));}
            else if(arg=="--shader-cache-dir" || arg=="--launcher-hud") {
                JStars::check(i+1<argc,"shader cache and launcher HUD options require a path");
                auto path=std::filesystem::u8path(argv[++i]);
                JStars::check(path.is_absolute(),"shader cache and launcher HUD paths must be absolute");
                if (arg=="--shader-cache-dir") shader_cache_directory=std::move(path);
                else launcher_hud=std::move(path);
            }
            else if(arg=="--log-append")append_log=true;
            else if(arg=="--mods" || arg=="--session-dir") {JStars::check(i+1<argc,"mod/session option requires path");auto p=std::filesystem::u8path(argv[++i]);if(arg=="--mods")mod_config=p;else session=p;}
            else if(arg=="--"){for(++i;i<argc;++i)guest_args.emplace_back(argv[i]);break;}
            else if(arg=="--fullscreen"){fullscreen=true;borderless=false;}
            else if(arg=="--borderless"){fullscreen=true;borderless=true;}
            else if(arg=="--windowed"){fullscreen=false;borderless=false;}
            else if(arg=="--window-size"){
                JStars::check(i+1<argc,"--window-size requires WIDTHxHEIGHT");
                window_size=JStarsGraphics::ParseWindowSize(argv[++i]);
                JStars::check(window_size.has_value(),"--window-size requires WIDTHxHEIGHT, within 640x360 to 8192x8192");
            }
            else if(arg=="--aspect"){
                JStars::check(i+1<argc,"--aspect requires fit or stretch");
                const std::string_view value=argv[++i];
                JStars::check(value=="fit"||value=="stretch","--aspect accepts fit or stretch");
                JStarsGraphics::stretch_output=value=="stretch";
            }
            else if(arg=="--aspect-ratio"){
                JStars::check(i+1<argc,"--aspect-ratio requires 16:9, 21:9, 32:9 or 4:3");
                aspect_label=argv[++i];
                JStarsGraphics::aspect_ratio=JStarsGraphics::ParseAspectRatio(aspect_label);
                JStars::check(JStarsGraphics::aspect_ratio.has_value(),"unknown --aspect-ratio");
            }
            else if(arg=="--hud-aspect"){
                JStars::check(i+1<argc,"--hud-aspect requires original or fit");
                const std::string_view value=argv[++i];
                JStars::check(value=="original"||value=="fit","--hud-aspect accepts original or fit");
                JStarsGraphics::hud_fit_aspect=value=="fit";
            }
            else if(arg=="--internal-resolution"){
                JStars::check(i+1<argc,"--internal-resolution requires a preset or WIDTHxHEIGHT");
                const std::string_view value=argv[++i];
                internal_resolution=JStarsGraphics::ParseInternalResolution(value);
                JStars::check(value=="original" || internal_resolution.has_value(),
                              "invalid --internal-resolution preset or dimensions");
            }
            else if(arg=="--text-size"){
                JStars::check(i+1<argc,"--text-size requires 100, 125 or 150");
                const std::string_view value=argv[++i];
                JStars::check(value=="100"||value=="125"||value=="150","--text-size accepts 100, 125 or 150");
                // Accept settings saved by older launchers. Stock text uses
                // the game's own size and layout at every render resolution.
                legacy_text_size=true;
            }
            else if(arg=="--dual-window"){
                JStars::check(i+1<argc,"--dual-window requires on or off");
                const std::string_view value=argv[++i];
                JStars::check(value=="on" || value=="off","--dual-window accepts on or off");
                dual_window=value=="on";
            }
            else if(arg=="--tag-battle"){
                JStars::check(i+1<argc,"--tag-battle requires on or off");
                const std::string_view value=argv[++i];
                JStars::check(value=="on" || value=="off","--tag-battle accepts on or off");
                tag_battle=value=="on";
            }
            else if(arg=="--vsync"){
                JStars::check(i+1<argc,"--vsync requires on or off");
                const std::string_view value=argv[++i];
                JStars::check(value=="on"||value=="off","--vsync accepts on or off");
                vsync=value=="on";
            }
            else if(arg=="--upscaling"){
                JStars::check(i+1<argc,"--upscaling requires linear or fsr");
                const std::string_view value=argv[++i];
                JStars::check(value=="linear"||value=="fsr","--upscaling accepts linear or fsr");
                fsr=value=="fsr";
            }
            else if(arg=="--fsr-sharpening"){
                JStars::check(i+1<argc,"--fsr-sharpening requires off, strong, medium or mild");
                const std::string_view value=argv[++i];
                JStars::check(value=="off" || value=="strong" || value=="medium" || value=="mild",
                              "--fsr-sharpening accepts off, strong, medium or mild");
                rcas=value!="off";
                if(*rcas)rcas_attenuation=value=="strong"?0:value=="medium"?1000:2000;
            }
            else if(arg=="--hdr"){
                JStars::check(i+1<argc,"--hdr requires on or off");
                const std::string_view value=argv[++i];
                JStars::check(value=="on" || value=="off","--hdr accepts on or off");
                hdr=value=="on";
            }
            else if(arg=="--show-fps")fps=true;
            else if(arg=="--radial-blur-off")JStarsRadialBlur::visible.store(false, std::memory_order_relaxed);
            else if(arg=="--training")JStarsTraining::Live::enabled=true;
            else if(arg=="--effort-counter")JStarsEffortCounter::enabled=true;
            else if(arg=="--naruto-clone-test")naruto_clone_test=true;
            else if(arg=="--rollback-phase-trace")rollback_phase_trace=true;
            else if(arg=="--rollback-clock-steps")rollback_clock_steps=true;
            else if(arg=="--rollback-health-steps")rollback_health_steps=true;
            else if(arg=="--rollback-worker-copy")rollback_worker_copy=true;
            else if(arg=="--rollback-battle-scope")rollback_battle_scope=true;
            else if(arg=="--trace-online")JStarsOnline::trace_enabled=true;
            else if(arg=="--local-friendly-duel")JStarsOnline::local_duel=true;
            else if(arg=="--trace-latency")trace_latency=true;
            else if(arg=="--training-free-camera") JStarsTraining::Live::free_camera_feature=true;
            else if(arg=="--auto-lock-on") JStarsAutoLock::enabled=true;
            else if(arg=="--stage-variant"){
                JStars::check(i+1<argc,"--stage-variant requires normal or destroyed");
                const std::string_view value=argv[++i];
                JStars::check(value=="normal" || value=="destroyed","--stage-variant requires normal or destroyed");
                destroyed_variant=value=="destroyed";
            }
            else if(arg=="--hide-battle-minimap") JStarsDualHud::hidden_widgets |= 1;
            else if(arg=="--hide-battle-targets") JStarsDualHud::hidden_widgets |= 2;
            else if(arg=="--hide-battle-clock") JStarsDualHud::hidden_widgets |= 4;
            else if(arg=="--trace-movement")JStarsMotionProbe::enabled=true;
            else if(arg=="--momo-instant-air-square")JStarsMotionProbe::momo_instant_air_square=true;
            else if(arg=="--saiki-flight-prototype"){
                JStars::check(JStarsMotionProbe::saiki_flight_prototype.empty() && i+1<argc,
                              "select one Saiki flight prototype directory");
                JStarsMotionProbe::saiki_flight_prototype=argv[++i];
            }
            else if(arg=="--probe-clone-model")JStarsMotionProbe::probe_clone_model=true;
            else if(arg=="--distribution-ruleset"){
                JStars::check(distribution_ruleset.empty() && i+1<argc,"select one distribution ruleset");
                distribution_ruleset=argv[++i];
                JStars::check(distribution_ruleset=="original" || distribution_ruleset=="replus" ||
                              distribution_ruleset=="relite",
                              "distribution ruleset must be original, relite, or replus");
            }
            else if(arg=="--replus-air-yaw")JStarsAirYaw::enabled=true;
            else if(arg=="--replus-run-turn")JStarsAirYaw::run_enabled=true;
            else if(arg=="--replus-dash-percent"){
                JStars::check(i+1<argc,"--replus-dash-percent requires 100, 110, 115, or 120");
                const std::string_view value=argv[++i];
                JStars::check(value=="100" || value=="110" || value=="115" || value=="120",
                              "--replus-dash-percent accepts 100, 110, 115, or 120");
                JStarsReplus::dash_percent=static_cast<unsigned>(std::stoi(argv[i]));
            }
            else if(arg=="--validate-game")validate_game=true;
            else if(arg=="--probe-online")probe_online=true;
            else if(arg=="--global-signin-bridge" || arg=="--global-gameplay-bridge"){
                JStars::check(online_server.empty() && i+1<argc,"select one online mode and supply its bridge port");
                const std::string_view port=argv[++i];
                unsigned value=0;
                const auto result=std::from_chars(port.data(),port.data()+port.size(),value);
                JStars::check(result.ec==std::errc{} && result.ptr==port.data()+port.size() &&
                              value>=1024 && value<=65535,"invalid local bridge port");
                online_server="127.0.0.1";
                online_port=static_cast<unsigned short>(value);
                global_signin_preview=true;
                JStarsGameplay::native_battle=arg=="--global-gameplay-bridge";
                JStarsOnline::control_plane_only=!JStarsGameplay::native_battle;
                JStarsOnline::friendly_formats=JStarsGameplay::native_battle;
            }
            else if(arg=="--force-gameplay-relay")JStarsGameplay::force_relay=true;
            else if(arg=="--global-webapi-bridge"){
                JStars::check(!webapi_port && i+1<argc,"supply one local WebAPI bridge port");
                const std::string_view port=argv[++i];
                unsigned value=0;
                const auto result=std::from_chars(port.data(),port.data()+port.size(),value);
                JStars::check(result.ec==std::errc{} && result.ptr==port.data()+port.size() &&
                              value>=1024 && value<=65535,"invalid local WebAPI bridge port");
                webapi_port=static_cast<unsigned short>(value);
            }
            else if(arg=="--hosted-frame-rate"){
                JStars::check(!hosted_frame_rate && i+1<argc,"supply one hosted frame rate");
                const std::string_view value=argv[++i];
                JStars::check(value=="30" || value=="60","--hosted-frame-rate accepts only 30 or 60");
                hosted_frame_rate=value=="60"?60:30;
            }
            else if(arg=="--public-shadnet"){
                // Use upstream shadNet discovery, signaling and P2P directly.
                // Private route tickets and the JRE gateway are NOT available on public shadNet.
                JStars::check(online_server.empty(),"select exactly one online server");
                online_server="srv.shadps4.net";
                online_port=31313;
                public_shadnet=true;
                JStarsOnline::public_service=true;
                JStarsOnline::friendly_formats=true;
                JStarsGameplay::native_battle=false;
                JStarsOnline::control_plane_only=false;
            }
            else if(arg=="--online-loopback" || arg=="--private-server-ipv4"){
                JStars::check(online_server.empty(),"select exactly one online server");
                if(arg=="--online-loopback"){
                    online_server="127.0.0.1";
                    JStarsOnline::friendly_formats=true;
                }else{
                    JStars::check(i+1<argc && JStarsOnline::IsPrivateIPv4(argv[i+1]),
                                  "--private-server-ipv4 requires a private IPv4 literal (10/8, 172.16/12 or 192.168/16)");
                    online_server=argv[++i];
                    JStarsOnline::friendly_formats=true;
                }
                JStarsOnline::trace_enabled=true;
            }
            else if(arg=="--hide-fps")fps=false;
            else if(arg=="--skip-startup-credits") {JStars::check(i+1<argc,"--skip-startup-credits requires true or false");std::string value=argv[++i];JStars::check(value=="true"||value=="false","--skip-startup-credits accepts true or false");skip_startup_credits=value=="true";}
            else if(arg=="--frame-rate"){JStars::check(i+1<argc,"--frame-rate requires 30 or 60");std::string value=argv[++i];JStars::check(value=="30"||value=="60","--frame-rate accepts only 30 or 60");frame_rate=value=="60"?60:30;}
            else if(arg=="--wait-for-pid"){JStars::check(i+1<argc,"--wait-for-pid requires a PID");wait_pid=std::stoi(argv[++i]);}
            else if(arg=="--help") {
                std::cout<<"jstars_runtime --game <game-folder> [--firmware <modules-folder>] "
                    "[--windowed|--fullscreen|--borderless] [--window-size WIDTHxHEIGHT] "
                    "[--aspect-ratio 16:9|21:9|32:9|4:3] [--hud-aspect original|fit] "
                    "[--internal-resolution original|900p|1080p|1440p|4k|WIDTHxHEIGHT] "
                    "[--vsync on|off] [--upscaling linear|fsr] [--fsr-sharpening off|strong|medium|mild] [--hdr on|off] "
                    "[--show-fps] [--radial-blur-off] [--frame-rate 30|60] [--trace-online] [--trace-latency] [--trace-movement] [--effort-counter] [--naruto-clone-test] [--rollback-phase-trace] [--rollback-clock-steps] [--rollback-health-steps] "
                    "[--rollback-worker-copy] [--rollback-battle-scope] "
                    "[--online-loopback|--private-server-ipv4 ADDRESS|--global-signin-bridge PORT|--public-shadnet] "
                    "[--global-gameplay-bridge PORT --global-webapi-bridge PORT --hosted-frame-rate 30|60] "
                    "[--validate-game|--probe-online]\n";
                return 0;
            }
            else throw std::runtime_error("unknown option: "+arg);
        }
        const bool online=!online_server.empty();
        JStarsNetworkInput::connection_online=online;
        JStarsNetworkInput::enabled=online;
        const bool rollback_diagnostics=rollback_phase_trace||rollback_clock_steps||rollback_health_steps||
            rollback_worker_copy||rollback_battle_scope;
        JStars::check(!rollback_diagnostics || (!online && !session.empty() && !trace_latency),
                      "Rollback diagnostics mode requires an isolated offline session without latency capture");
        JStars::check(!rollback_clock_steps||!JStarsTraining::Live::enabled,
                      "--rollback-clock-steps requires the native match timer without Training overrides");
        JStars::check(!rollback_health_steps||(!JStarsTraining::Live::enabled&&!naruto_clone_test),
                      "--rollback-health-steps requires the native health update without Training or clone overrides");
        JStars::check(!rollback_battle_scope||(!JStarsTraining::Live::enabled&&!naruto_clone_test),
                      "--rollback-battle-scope requires native battle without Training or clone overrides");
        JStarsKnockback::networked=online;
        const bool distribution=!distribution_ruleset.empty();
        JStars::check(!distribution || JStarsReleasePolicy::Finished(naruto_clone_test,
            JStarsMotionProbe::probe_clone_model,!JStarsMotionProbe::saiki_flight_prototype.empty(),
            false,rollback_diagnostics,JStarsMotionProbe::momo_instant_air_square),
            "Unfinished mechanics are disabled in distribution builds");
        JStarsDestroyedStage::enabled=distribution_ruleset=="replus";
        JStarsDestroyedStage::force_destroyed=destroyed_variant;
        JStars::check(!destroyed_variant || distribution_ruleset=="replus","Destroyed stages require Re:+");
        if(naruto_clone_test){
            JStars::check(!online && distribution_ruleset=="replus" && !session.empty(),
                          "--naruto-clone-test requires an isolated offline Re:+ session");
            JStars::check(!JStarsMotionProbe::probe_clone_model,
                          "--naruto-clone-test uses its own clone pool; --probe-clone-model is unavailable");
            JStarsNarutoClone::development_enabled=true;
            JStarsNarutoClone::maximum_per_owner=3;
        }
        if (JStarsEffortCounter::enabled) {
            JStars::check(distribution_ruleset == "replus",
                          "--effort-counter requires Re:+");
            JStarsTraining::Live::observe_battle_tick = &JStarsEffortCounter::BattleTick;
            JStarsTraining::Live::observe_fighter_input = &JStarsEffortCounter::ObserveFighterInput;
            JStarsEffortCounter::training_input=&JStarsTraining::Live::TrainingOwnsCpuInput;
            JStarsLimitBurst::training_input=&JStarsTraining::Live::TrainingOwnsCpuInput;
            JStarsEffortCounter::training_auto_counter=&JStarsTraining::Live::TrainingAutomaticEffort;
            JStarsEffortCounter::training_counter_used=&JStarsTraining::Live::TrainingDefenseUsed;
            JStarsLimitBurst::training_auto_burst=&JStarsTraining::Live::TrainingAutomaticBurst;
            JStarsLimitBurst::training_burst_used=&JStarsTraining::Live::TrainingDefenseUsed;
        }
        JStarsTag::preview_enabled=distribution_ruleset=="replus" &&
            tag_battle.value_or(JStarsTraining::Live::enabled);
        JStarsNetworkInput::tag_enabled=JStarsTag::preview_enabled;
        if(JStarsTag::preview_enabled){
            JStarsJumpStartup::tag_sidestep_direction=&JStarsTraining::Live::TagSidestepDirection;
            JStarsAirYaw::tag_entry_facing=&JStarsTraining::Live::ReadTagEntryFacing;
            JStarsReplus::tag_entry_direction=&JStarsTraining::Live::ReadTagEntryDirection;
        }
        const bool relite=distribution_ruleset=="relite";
        const bool distribution_online=distribution && JStarsOnline::friendly_formats;
        JStarsRadialBlur::available=!online || distribution_online;
        JStarsDualView::enabled=(!online || distribution_online) &&
            dual_window.value_or(relite || distribution_ruleset=="replus");
        JStars::check(JStarsRadialBlur::available || JStarsRadialBlur::visible.load(std::memory_order_relaxed),
                      "radial blur configuration requires offline play or the public distribution");
        if(distribution){
            JStars::check((!online || distribution_online) && !session.empty() &&
                          mod_config.empty() && override_root.empty() && guest_args.empty() &&
                          !JStarsAirYaw::enabled && !JStarsAirYaw::run_enabled && JStarsReplus::dash_percent==100,
                          "distribution rulesets require an isolated session and fixed gameplay settings");
            const bool replus=distribution_ruleset=="replus";
            JStars::check(!JStarsTraining::Live::enabled || (replus || relite),
                          "Training requires Re:+ or Re:Lite; it applies only to local battles");
            JStarsAirYaw::enabled=JStarsAirYaw::run_enabled=JStarsOnlineCompat::LocalSteering(replus,online);
            JStarsReplus::dash_percent=replus?115:100;
        }else{
            JStars::check((!JStarsAirYaw::enabled && !JStarsAirYaw::run_enabled) ||
                          (!online && !session.empty() && frame_rate==30),
                          "development steering flags require an isolated offline 30 FPS session");
            JStars::check(JStarsReplus::dash_percent==100 || (!online && !session.empty()),
                          "Re:+ dash tuning requires an isolated offline session");
        }
        JStars::check(!JStarsMotionProbe::enabled || (!online && !trace_latency && !session.empty()),
                      "--trace-movement requires an isolated offline session without latency capture");
        JStars::check(!JStarsMotionProbe::momo_instant_air_square ||
                      (JStarsMotionProbe::enabled && JStarsTraining::Live::enabled &&
                       !online && distribution_ruleset == "replus"),
                      "Momotaro instant Air Square requires offline Re:+ Training with movement tracing");
        if(!JStarsNarutoClone::development_enabled)JStarsMotionProbe::probe_clone_model=false;
        JStars::check(!JStarsMotionProbe::probe_clone_model ||
                          (JStarsMotionProbe::enabled && JStarsTraining::Live::enabled && !online &&
                           distribution_ruleset == "replus"),
                      "Second clone requires offline Re:+ Training with movement tracing");
        JStarsMotionProbe::second_clone_allowed = [] {
            const auto& training = JStarsTraining::Live::session;
            return training.phase() == JStarsTraining::Phase::Battle &&
                   training.Owns(JStarsTraining::Live::token);
        };
        if (!JStarsMotionProbe::saiki_flight_prototype.empty()) {
            JStars::check(JStarsMotionProbe::enabled && JStarsTraining::Live::enabled &&
                          !online && distribution_ruleset == "replus",
                          "Saiki flight requires offline Re:+ Training with movement tracing");
            JStarsMotionProbe::saiki_flight_allowed = JStarsMotionProbe::second_clone_allowed;
        }
        if (distribution_ruleset == "replus" ||
            JStarsTraining::Live::enabled || !JStarsMotionProbe::saiki_flight_prototype.empty() ||
            JStarsMotionProbe::momo_instant_air_square)
            JStarsLatency::route_pad_buttons = [](int handle, int local_player, uint32_t buttons) {
                JStarsDestroyedStage::ObservePad(local_player,buttons);
                if (JStarsMotionProbe::fast_r2_animations) {
                    const auto action_buttons=JStarsBattleControls::Remap(buttons,JStarsBattleControls::Get(local_player));
                    JStarsMotionProbe::ObserveExtraJumpPad(local_player, action_buttons);
                    JStarsMotionProbe::ObserveLandingPad(local_player, action_buttons);
                    JStarsEffortCounter::ObservePad(local_player, action_buttons);
                }
                if (JStarsTraining::Live::enabled)
                    JStarsTraining::Live::ObserveResetChord(handle, buttons);
                if (!JStarsMotionProbe::saiki_flight_prototype.empty())
                    JStarsMotionProbe::ObserveSaikiPad(handle, buttons);
                return JStarsTraining::Live::RouteTagPad(local_player, buttons);
            };
        JStars::check(!webapi_port || (JStarsGameplay::native_battle && webapi_port!=online_port),
                      "WebAPI bridge requires a separate native battle bridge");
        JStars::check(!hosted_frame_rate || JStarsGameplay::native_battle,
                      "Hosted frame rate requires a native battle bridge");
        JStars::check(!JStarsGameplay::native_battle || frame_rate==hosted_frame_rate.value_or(30),
                      "Frame rate must match the hosted matchmaking lane");
        JStars::check(!JStarsGameplay::native_battle || !distribution || webapi_port,
                      "Hosted online requires a separate WebAPI bridge");
        JStars::check(!JStarsGameplay::force_relay || (JStarsGameplay::native_battle && !distribution),
                      "Forced relay is available only in the developer gameplay bridge");
        JStars::check(!public_shadnet || (!webapi_port && !global_signin_preview &&
                       !JStarsGameplay::native_battle && !JStarsOnline::control_plane_only),
                      "public shadNet cannot use the private gateway or route tickets");
        const auto server_port=online_server+":"+std::to_string(online_port);
        const auto probe_server=[&] {
            const auto probe=ShadNet::ProbeServer(online_server,online_port);
            if(probe.result!=ShadNet::ProbeResult::Ok)
                throw std::runtime_error("shadNet server at "+server_port+" failed protocol preflight");
        };
        if(probe_online){
            JStars::check(online && !validate_game,"--probe-online requires an explicit server option");
            probe_server();
            std::cout<<(public_shadnet ? "JSTARS_PUBLIC_SHADNET_PREFLIGHT " :
                                             "JSTARS_ONLINE_PREFLIGHT ")
                     <<server_port<<" protocol=OK (login/matchmaking/WebAPI not tested)\n";
            return 0;
        }
        JStars::check(!game.empty(),"use the Project Recomp GUI or provide --game <folder>");
        auto eboot=JStars::validated_eboot(game);
        if (distribution) {
            try {
                JStarsColorPalette::art = JStarsColorPalette::Art::Load(eboot.parent_path());
                JStarsColorPalette::enabled = true;
                JStarsColorPaletteUi::private_selector_only = online;
                std::printf("JSTARS_COLOR_PALETTE enabled=1 offline=%d art=local cosmetic=local\n", int(!online));
            } catch (const std::exception& error) {
                std::fprintf(stderr, "JSTARS_COLOR_PALETTE unavailable: %s\n", error.what());
            }
        }
        if(!validate_game) JStarsControllerProfiles::Configure();
        const auto user_dir=Common::FS::GetUserPath(Common::FS::PathType::UserDir);
        const auto managed_data=JStarsRecompLauncher::Configure(user_dir);
        if (!validate_game) {
            JStarsBattleControls::Configure(user_dir, JStarsAutoLock::enabled);
            JStarsAutoLock::use_profiles = true;
            JStarsBattleCamera::enabled = true;
        }
        if (!shader_cache_directory.empty()) {
            shader_cache_directory=std::filesystem::weakly_canonical(shader_cache_directory);
            JStars::check(shader_cache_directory!=shader_cache_directory.root_path(),
                          "choose a folder for shader cache storage");
            std::filesystem::create_directories(shader_cache_directory);
            Common::FS::SetUserPath(Common::FS::PathType::CacheDir, shader_cache_directory);
            std::cout<<"JSTARS_SHADER_CACHE_DIR "<<Common::FS::PathToUTF8String(shader_cache_directory)<<'\n';
        }
        if(!validate_game){
            try{JStarsCustomBgm::Configure(user_dir);}
            catch(const std::exception&){std::puts("JSTARS_CUSTOM_BGM folder unavailable");}
        }
        if(rollback_diagnostics){
            JStars::check(std::filesystem::is_directory(session/"profile/user") &&
                          std::filesystem::equivalent(user_dir,session/"profile/user"),
                          "Rollback diagnostics mode requires the copied session profile");
        }
        if(JStarsTraining::Live::enabled || (distribution && !validate_game)){
            JStarsTraining::Live::ConfigureTrainingSave(user_dir);
            // The core closes the game with quick_exit, which skips destructors.
            std::at_quick_exit([]{JStarsTraining::Live::training_save.Close();});
        }
        if(online){
            JStars::check((distribution_online || frame_rate==30) &&
                          mod_config.empty() && (!JStarsTraining::Live::enabled || distribution_online) &&
                          override_root.empty() && guest_args.empty() &&
                          (distribution_online || global_signin_preview || (!internal_resolution && !legacy_text_size)),
                          "unsupported online configuration");
            JStars::check(!session.empty() && std::filesystem::is_directory(session/"profile/user") &&
                          std::filesystem::equivalent(user_dir,session/"profile/user"),
                          "online development requires the copied probe profile");
        }
        JStars::check(mod_config.empty()||!session.empty(),"--mods requires an isolated --session-dir");
        JStarsMods::Configure(mod_config,session);
        JStarsRate::Configure(frame_rate);
        JStarsAdventureTiming::Configure(frame_rate);
        if(distribution && !validate_game && mod_config.empty() && override_root.empty()){
            namespace gallery=JStarsGalleryReplay;
            namespace native=JStarsGalleryReplayNative;
            namespace replay_input=JStarsGalleryReplayInput;
            try{
                gallery::Identity identity;
                identity.runtime=JStarsOnlineCompat::ExecutableDigest();
                identity.gameplay=JStarsOnlineCompat::GameDataDigest(
                    game,user_dir/"jre-online-data-digest.json");
                identity.ruleset=distribution_ruleset=="replus"?1:distribution_ruleset=="relite"?2:0;
                identity.hz=static_cast<uint8_t>(frame_rate);
                const auto features=JStarsReleasePolicy::GameplayFeatures(JStarsTag::preview_enabled,
                    JStarsEffortCounter::enabled,JStarsDestroyedStage::enabled);
                gallery::timeline.Configure(identity,features);
                native::storage_root=user_dir/"gallery-replays";
                native::capture=[](std::span<const uint8_t> stock){return gallery::timeline.Capture(stock);};
                native::load=[](std::span<const uint8_t> payload){return gallery::timeline.Load(payload);};
                native::reset=[](){gallery::timeline.Reset();};
                replay_input::playback=[]() noexcept {return gallery::timeline.Playing();};
                replay_input::playback_online=[]() noexcept {return gallery::timeline.OnlineOrigin();};
                replay_input::read_role=[](int actor) noexcept {
                    const auto input=gallery::timeline.RoleFor(JStarsTraining::Live::GalleryActorKey(actor));
                    return input?replay_input::Role{input->route,input->device}:replay_input::Role{};
                };
                replay_input::read_signal=[](int actor,replay_input::Signal type,uint8_t detail) noexcept {
                    if(type==replay_input::Signal::LockVisible)
                        detail=static_cast<uint8_t>(JStarsTraining::Live::GalleryActorKey(detail));
                    return gallery::timeline.ReadSignal(JStarsTraining::Live::GalleryActorKey(actor),type,detail);
                };
                replay_input::write_signal=[](int actor,replay_input::Signal type,uint8_t detail,uint8_t value) noexcept {
                    if(gallery::timeline.Current()!=gallery::Status::Recording)return;
                    if(type==replay_input::Signal::LockVisible)
                        detail=static_cast<uint8_t>(JStarsTraining::Live::GalleryActorKey(detail));
                    gallery::timeline.RecordSignal(JStarsTraining::Live::GalleryActorKey(actor),type,detail,value);
                };
                gallery::enabled=true;
            }catch(const std::exception& e){
                std::fprintf(stderr,"JSTARS_GALLERY_REPLAY unavailable: %s\n",e.what());
            }
        }
        if(online && distribution){
            JStarsOnlineCompat::Digest identity{};
            // Launcher title probes do not connect or start a match. Do the
            // first full content read only for real online startup, then reuse
            // the install/file-metadata checked profile cache on later starts.
            if(!validate_game)identity=JStarsOnlineCompat::CombineDataIdentity(
                JStarsOnlineCompat::ExecutableDigest(),game,user_dir/"jre-online-data-digest.json");
            JStarsOnlineCompat::Configure(distribution_ruleset,frame_rate,JStarsOnline::local_duel,
                identity,JStarsReleasePolicy::GameplayFeatures(JStarsTag::preview_enabled,
                    JStarsEffortCounter::enabled,false)); // Stage variants are only available in local battles.
            std::cout<<"JSTARS_ONLINE_COMPAT ruleset="<<distribution_ruleset<<" hz="<<frame_rate
                     <<" local_steering="<<JStarsAirYaw::enabled<<" features="<<JStarsOnlineCompat::profile.gameplay_features
                     <<" exact_build=1 legacy_join=0\n";
        }
        JStars::check(!JStarsOnline::local_duel ||
            (online_server=="127.0.0.1" && !public_shadnet && frame_rate==30 && !session.empty()),
            "local Friendly Duel requires an isolated 30 FPS loopback test");
        JStarsOnline::roster_trace_enabled=online && JStarsOnline::trace_enabled;
        JStarsTraining::Live::dummy_hz=frame_rate;
        JStarsStageVisibility::enabled=!online;
        JStarsAutoLockCamera::Configure(JStarsAutoLock::enabled);
        JStarsAutoLockControls::observe_select=nullptr;
        if (distribution_ruleset == "replus") {
            JStarsMotionProbe::fast_r2_animations = true;
            JStarsLatency::replus_guard_priority = true;
            JStarsNarutoGuard::frame_rate = frame_rate;
            JStarsNarutoClone::persist_after_combo = JStarsNarutoClone::development_enabled;
        }
        JStarsStartup::Configure(skip_startup_credits);
        if (JStarsDualView::enabled) {
            // Keep the game's boot-time render size tied to Graphics. The
            // presenter crops the two camera regions only on local battle frames.
            JStarsDualView::preserve_source_pixels = true;
            if (!hdr.value_or(false)) JStarsDualHud::Load(managed_data.empty() ? launcher_hud :
                managed_data/"cache"/"local-solo-hud.bin");
        }
        const auto requested_resolution = internal_resolution;
        internal_resolution = JStarsGraphics::HostedRenderTarget(
            internal_resolution, JStarsGameplay::native_battle, frame_rate);
        if (requested_resolution && internal_resolution &&
            requested_resolution->width != internal_resolution->width) {
            std::cout << "JSTARS_GRAPHICS internal=" << requested_resolution->width << 'x'
                      << requested_resolution->height << " effective=" << internal_resolution->width
                      << 'x' << internal_resolution->height << " reason=hosted_60_headroom\n";
        }
        if(const auto ratio=JStarsGraphics::aspect_ratio){
            constexpr JStarsGraphics::WindowSize stock{1280,720};
            const auto extent=JStarsGraphics::ResolveAspectResolution(internal_resolution.value_or(stock),*ratio);
            if(internal_resolution || extent.width!=stock.width || extent.height!=stock.height)
                internal_resolution=extent;
            if(!window_size && !fullscreen.value_or(false))
                window_size=JStarsGraphics::ResolveAspectResolution(stock,*ratio);
            JStarsGraphics::stretch_output=false;
            std::cout<<"JSTARS_GRAPHICS_ASPECT ratio="<<aspect_label
                     <<" target="<<extent.width<<'x'<<extent.height
                     <<" hud="<<(JStarsGraphics::hud_fit_aspect?"fit":"original")<<'\n';
        }
        JStarsGraphics::guest_resolution = internal_resolution;
        if(internal_resolution)add_internal_resolution_patches(*internal_resolution);
        if(validate_game){
            std::cout<<"JSTARS_VERIFIED_TITLE CUSA01593 01.02";
            if(distribution)std::cout<<" ruleset="<<distribution_ruleset<<" fps="<<frame_rate
                                     <<" mode="<<(public_shadnet?"public":JStarsGameplay::native_battle?"hosted":online?"private":"offline")
                                     <<" dash="<<JStarsReplus::dash_percent
                                     <<" early_dash_startup="<<JStarsAirYaw::run_enabled
                                     <<" training="<<JStarsTraining::Live::enabled
                                     <<" dual_window="<<JStarsDualView::enabled
                                     <<" clone_test="<<JStarsNarutoClone::development_enabled
                                     <<" tag_battle="<<JStarsTag::preview_enabled
                                     <<" effort_counter="<<JStarsEffortCounter::enabled
                                     <<" auto_lock_on="<<JStarsAutoLock::enabled
                                     <<" completed_replus="<<JStarsMotionProbe::fast_r2_animations
                                     <<" stage_variants="<<JStarsDestroyedStage::enabled
                                     <<" friendly_formats="<<JStarsOnline::friendly_formats
                                     <<" experimental_mechanics=0 tsuna_extra_jump=0";
            if(distribution||rollback_phase_trace)std::cout<<" rollback_phase_trace="<<int(rollback_phase_trace);
            if(rollback_clock_steps)std::cout<<" rollback_clock_steps=1";
            if(rollback_health_steps)std::cout<<" rollback_health_steps=1";
            if(rollback_worker_copy)std::cout<<" rollback_worker_copy=1";
            if(rollback_battle_scope)std::cout<<" rollback_battle_scope=1";
            std::cout<<'\n';
            return 0;
        }
        std::cout<<"JSTARS_STARTUP SkipStartupCredits="<<(skip_startup_credits?"true":"false")<<'\n';
        std::cout<<"JSTARS_FRAME_RATE mode="<<frame_rate<<" experimental="<<(frame_rate==60)<<'\n';
        std::cout<<"JSTARS_DETAILED_PERF enabled="<<JStarsPerformance::DetailedEnabled()<<" opt_in=JSTARS_DETAILED_PERF\n";
        if(JStarsReplus::dash_percent!=100)
            std::cout<<"JSTARS_REPLUS_DASH percent="<<JStarsReplus::dash_percent<<'\n';
        if(JStarsAirYaw::enabled) std::cout<<"JSTARS_REPLUS_AIR_YAW experimental=1\n";
        if(JStarsAirYaw::run_enabled) std::cout<<"JSTARS_REPLUS_RUN_TURN experimental=1\n";
        if(!session.empty()){
            // Keep per-present formatting and disk flushes off the online render path.
            if(!online || trace_latency || JStarsPerformance::DetailedEnabled() || JStarsDualView::PresentHitchEnabled())
                JStarsFrames::Start(session/"host-present-intervals.csv");
            JStarsDualView::StartPerformanceLog(session/"frame-performance.log");
            JStarsDualView::PerformanceRecord("JSTARS_HUD_CONFIG launcher_hidden_mask=%u training=%d\n",
                JStarsDualHud::hidden_widgets,int(JStarsTraining::Live::enabled));
        }
        if(trace_latency){
            JStars::check(!session.empty(),"--trace-latency requires --session-dir");
            JStarsLatency::Start(session/"online-latency.csv");
        }
        if(JStarsMotionProbe::enabled) JStarsLatency::Start(session/"movement-trace.csv");
        if(rollback_phase_trace){
            JStars::check(JStarsRollbackTraceRuntime::Start(session,unsigned(frame_rate)),
                          "could not start rollback phase diagnostics");
            JStarsTraining::Live::observe_native_phase=&JStarsRollbackTraceRuntime::Phase;
            JStarsStageFrameProfile::observe_operation=&JStarsRollbackTraceRuntime::Operation;
            JStarsRollbackWorkerHooks::observe=&JStarsRollbackTraceRuntime::WorkerBoundary;
            std::cout<<"JSTARS_ROLLBACK_PHASE_TRACE enabled=1 phases=1,2,3,4 dispatch=1 "
                         "driver=1 phase4=1 queued_worker_callbacks=1 worker_capture_start=driver batch_wait=1 "
                         "worker_completion_proven=0 lifetime_tracking=0 live_restore=0 incomplete=1\n";
        }
        if(rollback_clock_steps){
            JStars::check(JStarsRollbackClockTrace::Start(session,unsigned(frame_rate)),
                          "could not start rollback clock diagnostics");
            JStarsRollbackClockHooks::observe=&JStarsRollbackClockTrace::Record;
            std::cout<<"JSTARS_ROLLBACK_CLOCK_STEPS enabled=1 scope=clock_component live_restore=0\n";
        }
        if(rollback_health_steps){
            JStars::check(JStarsRollbackHealthTrace::Start(session,unsigned(frame_rate)),
                          "could not start rollback health diagnostics");
            JStarsRollbackHealthHooks::observe=&JStarsRollbackHealthTrace::Record;
            std::cout<<"JSTARS_ROLLBACK_HEALTH_STEPS enabled=1 scope=fighter_hp live_restore=0\n";
        }
        if(rollback_worker_copy){
            JStars::check(JStarsRollbackWorkerCopyTrace::Recorder::Start(session,unsigned(frame_rate)),
                          "could not start rollback worker copy diagnostics");
            JStarsTraining::Live::observe_native_phase=&JStarsRollbackWorkerCopyTrace::Phase;
            JStarsRollbackWorkerHooks::observe=&JStarsRollbackWorkerCopyTrace::WorkerBoundary;
            JStarsRollbackWorkerHooks::observe_copy=&JStarsRollbackWorkerCopyTrace::ObserveCopy;
            JStarsRollbackWorkerHooks::observe_copy_submit=&JStarsRollbackWorkerCopyTrace::ObserveSubmission;
            JStarsRollbackHealthHooks::observe_fighter_ranges=&JStarsRollbackWorkerCopyTrace::ObserveFighterRanges;
            std::cout<<"JSTARS_ROLLBACK_WORKER_COPY enabled=1 callback=SpJobCopy submission_tokens=1 fighter_ranges="
                     <<int(rollback_health_steps)<<" live_restore=0\n";
        }
        if(rollback_battle_scope){
            JStars::check(JStarsRollbackBattleScope::Recorder::Start(session,unsigned(frame_rate)),
                          "could not start rollback battle scope diagnostics");
            if(rollback_clock_steps)JStarsRollbackClockHooks::observe=&JStarsRollbackBattleScope::RecordClock;
            if(rollback_health_steps)JStarsRollbackHealthHooks::observe=&JStarsRollbackBattleScope::RecordHealth;
            if(JStarsTraining::Live::observe_native_phase)
                JStarsTraining::Live::observe_native_phase=&JStarsRollbackBattleScope::Phase;
            else JStarsRollbackBattleScope::needs_driver_hook=true;
            JStarsRollbackFighterLifecycleHooks::observe=&JStarsRollbackBattleScope::ObserveLifecycle;
            JStarsRollbackParticle::observe_worker=&JStarsRollbackBattleScope::ObserveParticle;
            JStarsRollbackWorkerHooks::observe_ui=&JStarsRollbackBattleScope::ObserveUi;
            JStarsRollbackWorkerHooks::observe_sort=&JStarsRollbackBattleScope::ObserveSort;
            JStarsRollbackWorkerHooks::observe_sort_submit=&JStarsRollbackBattleScope::ObserveSortSubmission;
            JStarsRollbackArena::observe=&JStarsRollbackBattleScope::ObserveArena;
            std::cout<<"JSTARS_ROLLBACK_BATTLE_SCOPE enabled=1 fighter_lifecycle=1 particle_ranges=1 ui_dispatch=1 "
                        "environment_sort_ranges=1 sort_arena_epochs=1 live_restore=0\n";
        }
        std::cout<<"JSTARS_MOD_PLAN "<<JStarsMods::Json(JStarsMods::plan.order).dump()<<'\n';
        if(!override_root.empty())JStars::check(JStars::validated_eboot(override_root)==eboot,"restart root must match the validated game folder");
        if(wait_pid>0)Core::Debugger::WaitForPid(wait_pid);
        JStarsProfileLock profile_lock(Common::FS::GetUserPath(Common::FS::PathType::UserDir).parent_path());
        Common::Log::Setup("jstars-runtime.log");
        IPC::Instance().Init();KeyManager::GetInstance()->LoadFromFile();
        EmulatorSettings.Load();
        if (!managed_data.empty()) {
            EmulatorSettings.SetHomeDir({});
            EmulatorSettings.SetFontsDir({});
            EmulatorSettings.SetAddonInstallDir({});
        }
        UserSettings.Load();
        if (JStarsColorPalette::enabled) {
            const auto user_id = UserManagement.GetDefaultUser().user_id;
            JStarsColorPalette::BindSave(EmulatorSettings.GetHomeDir() / std::to_string(user_id) /
                                         "savedata/CUSA01593");
        }
        // Dedicated offline baseline. Per-title overrides are bypassed so these
        // measured compatibility settings survive Emulator::Run's Load(title).
        EmulatorSettings.SetConfigMode(ConfigMode::Global);
        // Reuse the native version/profile-checked shader and pipeline database.
        // The isolated offline profile previously inherited its disabled default,
        // making each fresh process compile encountered pipelines again in battle.
        // This driver/profile-checked cache is render-only. Online profiles
        // must not inherit the disabled default and recompile during battle.
        // WarmUp still completes before guest entry, in both session modes.
        EmulatorSettings.SetPipelineCacheEnabled(true);
        JStarsDualView::PerformanceRecord("JSTARS_PIPELINE_CACHE enabled=1 storage=native_per_title warmup=native\n");
        EmulatorSettings.SetCopyGpuBuffers(true);
        EmulatorSettings.SetVblankFrequency(60); // Display clock unchanged in both modes.
        EmulatorSettings.SetNullGPU(false);
        EmulatorSettings.SetHdrAllowed(false);
        if(window_size){
            EmulatorSettings.SetWindowWidth(window_size->width);
            EmulatorSettings.SetWindowHeight(window_size->height);
        }
        if(online){
            probe_server();
            EmulatorSettings.SetShadNetServer(server_port);
            EmulatorSettings.SetShadNetWebApiServer(webapi_port ?
                "http://127.0.0.1:"+std::to_string(webapi_port) :
                global_signin_preview ? "" : "http://"+online_server+":31315");
            // Public mode deliberately leaves normal shadPS4 RequestSignalingInfos,
            // UDP signaling and P2P transport enabled. JRE's private Route stays disabled.
            if(public_shadnet) std::puts("JSTARS_NETWORK public-shadnet upstream P2P; private relay unavailable");
            EmulatorSettings.SetUPnPEnabled(false);
            EmulatorSettings.SetP2PPort(0);
        }
        EmulatorSettings.SetConnectedToNetwork(online);
        EmulatorSettings.SetShadNetEnabled(online);
        EmulatorSettings.SetShadNetSessionDisabled(!online);
        Core::FileSys::MntPoints::ignore_game_patches=true;
        LOG_INFO(Loader, "JSTARS_VERIFIED_TITLE CUSA01593 01.02 sha256=d43b7b5db10b5808c06691b27ef0ce1b5d27da6b1e07d811db5bea125ceaed54");
        LOG_INFO(Config, "JSTARS_ISOLATED_USER_ROOT {}", Common::FS::PathToUTF8String(Common::FS::GetUserPath(Common::FS::PathType::UserDir)));
        if(fullscreen)EmulatorSettings.SetFullScreen(*fullscreen);
        if(borderless)EmulatorSettings.SetFullScreenMode("Borderless");
        if(vsync)EmulatorSettings.SetPresentMode(*vsync?"Fifo":"Immediate");
        if(fsr)EmulatorSettings.SetFsrEnabled(*fsr);
        if(rcas)EmulatorSettings.SetRcasEnabled(*rcas);
        if(rcas_attenuation)EmulatorSettings.SetRcasAttenuation(*rcas_attenuation);
        if(hdr)EmulatorSettings.SetHdrAllowed(*hdr);
        if(fps)EmulatorSettings.SetShowFpsCounter(*fps);
        if(!firmware.empty()){JStars::check(std::filesystem::is_directory(firmware),"firmware directory does not exist");EmulatorSettings.SetSysModulesDir(firmware);}
        EmulatorSettings.Save();
        LOG_INFO(Config, "JSTARS_GRAPHICS window={}x{} fullscreen={} mode={} aspect={} present={} fsr={}",
            EmulatorSettings.GetWindowWidth(), EmulatorSettings.GetWindowHeight(),
            EmulatorSettings.IsFullScreen(), EmulatorSettings.GetFullScreenMode(),
            JStarsGraphics::stretch_output?"stretch":"fit",
            EmulatorSettings.GetPresentMode(), EmulatorSettings.IsFsrEnabled());
        auto* emulator=Common::Singleton<Core::Emulator>::Instance();
        emulator->executableName=argv[0];emulator->waitForDebuggerBeforeRun=false;
        static JStarsTraining::TrainingToolsOverlay training_overlay;
        static JStarsOnline::ChannelFormatOverlay channel_overlay;
        static JStarsColorPaletteUi::Overlay color_palette_overlay;
        if (JStarsColorPalette::enabled) ImGui::Layer::AddLayer(&color_palette_overlay);
        if(JStarsOnline::friendly_formats)ImGui::Layer::AddLayer(&channel_overlay);
        if(JStarsTraining::Live::enabled){
            JStarsTraining::Live::read_step_input=[] {
                const auto& controllers=*Common::Singleton<Input::GameControllers>::Instance();
                return (static_cast<uint32_t>(controllers[0]->ReadState().buttonsState)&0x20u)!=0;
            };
            ImGui::Layer::AddLayer(&training_overlay);
        }
        // An implicit root makes the core reinterpret a folder ending in "-patch"
        // as an overlay and switch /app0 to a different, unverified sibling.
#ifdef JSTARS_PRIVATE_ROLLBACK
        struct StopCommandObserver {
            ~StopCommandObserver() { JStarsRollback::HostedCommands::observer.Stop(); }
        } stop_command_observer;
#endif
        emulator->Run(eboot,guest_args,eboot.parent_path(),{},{},append_log);
        if(JStarsCustomBgm::enabled)JStarsCustomBgm::audio.Shutdown();
        if(JStarsTraining::Live::enabled){
            std::lock_guard lock(JStarsTraining::Live::gate);
            JStarsTraining::Live::SaveTrainingPreferences();
        }
        JStarsTraining::Live::training_save.Close();
        return 0;
    }catch(const std::exception& error){std::cerr<<"Project Recomp: "<<error.what()<<'\n';return 1;}
}

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
int main() {
    SetConsoleOutputCP(CP_UTF8);
    int count=0;auto wide=CommandLineToArgvW(GetCommandLineW(),&count);
    if(!wide)return 1;
    std::vector<std::string> utf8;utf8.reserve(count);
    for(int i=0;i<count;++i){auto text=std::filesystem::path(wide[i]).u8string();utf8.emplace_back(text.begin(),text.end());}
    LocalFree(wide);std::vector<char*> args;for(auto& text:utf8)args.push_back(text.data());
    return run_title(count,args.data());
}
#else
int main(int argc,char* argv[]){return run_title(argc,argv);}
#endif
