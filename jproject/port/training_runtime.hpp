// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_hooks.hpp"
#include "replus_auxiliary.hpp"
#include "training_menu.hpp"
#include "training_text.hpp"
#include "frontend_canvas_state.hpp"
#include "training_clock.hpp"
#include "training_completion.hpp"
#include "training_continuation.hpp"
#include "training_pause.hpp"
#include "training_preferences.hpp"
#include "training_hud_probe.hpp"
#include "hud_snapshot.hpp"
#include "latency_trace.hpp"
#include "native_input_latency.hpp"
#include "online_trace.hpp"
#include "online_match_trace.hpp"
#include "friendly_match_format.hpp"
#include "online_palette.hpp"
#include "network_gameplay_input.hpp"
#include "online_tag_commands.hpp"
#include "tag_network_camera.hpp"
#include "frame_rate.hpp"
#include "local_dual_view.hpp"
#include "local_dual_perf.hpp"
#include "stage_frame_profile.hpp"
#include "replus_burst_state.hpp"
#include "replus_tsuna_specials.hpp"
#include "gallery_replay_state.hpp"
#include "gallery_replay_native.hpp"
#include "training_camera_pose.hpp"
#include "battle_button_translation.hpp"
#include "battle_camera_speed.hpp"
#include <chrono>
#include <cmath>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <limits>
#include <optional>
#include <utility>

namespace JStarsTraining::Live {
// All callbacks execute synchronously on the original caller. This lock only
// protects host ownership records; it is recursive for original nested calls.
inline std::recursive_mutex gate;
inline bool enabled=false;
inline bool diagnostic_output=true;
inline uintptr_t base=0,menu=0,submenu=0,render_context=0;
inline Session session;
inline BattleToken token;
inline thread_local uintptr_t admitted_rule=0;
inline unsigned text_reports=0,verdict_reports=0,stock_rearm_reports=0;
inline int tag_menu_rows=0;
inline std::atomic<int> tag_players{};
inline std::array<bool,2> training_tag_partners{true,true};
// Campaign selectors keep the original CPU class in the native roster. Only
// the selected player-side partner is a Tag reserve; scripted enemies stay native.
struct CampaignTagChoice {
    int context{},leader{-1},partner{-1};
    bool selected{};
    bool Ready()const{return selected && leader>=0 && partner>=0;}
};
inline CampaignTagChoice campaign_tag_choice;
inline bool tag_player_only{};
inline void SaveTrainingRoleChoices();
inline void ResetTrainingRoleComparisons();
inline std::optional<std::array<JStarsTag::BattleTeam,2>> tag_roster;
inline std::array<JStarsTag::DirectionEdge,2> tag_pad_edges;
inline std::array<std::atomic<bool>,2> tag_pad_down{};
inline std::array<std::optional<JStarsTag::Direction>,2> tag_pending_directions;
inline std::atomic<uint32_t> gallery_roster_keys{};
inline std::array<unsigned,2> network_tag_code{};
inline JStarsOnlineTagCommands::Consumer applied_tag_commands;
inline uintptr_t tag_clock=0;
inline uintptr_t tag_select_roster=0;
inline bool tag_communication_hidden=false;
inline bool tag_menu_return_pending=false;
inline std::atomic<uint64_t> tag_active_pair{};
inline std::array<std::atomic<uint32_t>,2> tag_step_pairs{};
struct TagNamePlayback {int actor=-1;uintptr_t voice=0,stream=0;};
inline std::array<TagNamePlayback,4> tag_name_playback{};
inline unsigned tag_voice_reports=0;
inline std::atomic<int> tag_expected_panel[2]{{-1},{-1}};
inline std::atomic<int> tag_entry_actor[2]{{-1},{-1}};
inline std::array<std::atomic<uintptr_t>,2> tag_entry_transform{};
inline std::array<std::atomic<int>,2> tag_no_push{{-1,-1}};
inline std::array<std::atomic<int>,2> tag_hidden_trap{{-1,-1}};
inline std::array<std::atomic<int>,2> tag_stationary_exit{{-1,-1}};

struct TagPose {
    alignas(16) std::array<float,4> position;
    alignas(16) std::array<float,4> facing;
};
struct TagNeutralRun {
    JStarsTag::NeutralHandoffTimer timer;
    TagPose reserve_pose;
    TagPose entrance;
    JStarsTag::Direction direction;
    bool boundary_entry{};
    bool finish_beam{};
    std::array<int,2> opponent_locks{-1,-1};
};
struct TagTeamState {
    JStarsTag::TagState tag;
    std::array<JStarsTag::Stamina,2> stamina{};
    std::optional<TagNeutralRun> transition;
    struct AssistRun {
        JStarsTag::AssistSkill skill;
        TagPose reserve_pose;
        unsigned ticks{};
        bool finished{};
    };
    std::optional<AssistRun> assist;
    int suspended_actor=-1;
    unsigned trap_wait=0;
    bool trap_started=false;
    int retreating_actor=-1;
    unsigned retreat_frames=0;
    bool retreat_started=false;
    bool finishing_beam=false;
    unsigned entry_frames=0;
    alignas(16) std::array<float,4> entry_facing{};
    std::array<float,4> entry_direction{};
    std::array<float,4> entry_origin{};
    float entry_travel=0.f;
    int boundary_actor=-1;
    unsigned boundary_ticks=0;
    uintptr_t local_slot_field=0;
    int original_local_slot=-1;
    unsigned cpu_tag_wait{};
    bool cpu_controlled{};
    bool cpu_last_tag_attack{};
    bool cpu_next_second_skill{};
};
inline std::array<TagTeamState,2> tag_teams;
struct TagOpponentLockTransfer {
    int actor=-1,outgoing=-1,incoming=-1;
    uintptr_t component{};
    unsigned updates{};
    bool neutral=false,confirmed=false;
};
inline std::array<std::array<TagOpponentLockTransfer,2>,2> tag_opponent_locks{};
inline std::atomic<bool> tag_lock_transfer_pending{};
struct TagCooldownHud {
    uintptr_t context{};
    float x{},y{},scale{};
    uint32_t color=0xffffffff;
    uintptr_t portrait{},cross{};
    uint8_t portrait_flags{},cross_flags{};
    std::array<float,4> portrait_color{};
    std::array<float,2> cross_offset{};
    bool cross_borrowed=false;
};
inline std::array<TagCooldownHud,2> tag_cooldown_hud;
// The floating glyph is removed; the exported native panel artwork can carry
// the user's divider without a separate screen-space anchor.
inline constexpr bool TagCooldownDividerVisible=false;
inline unsigned tag_setup_frames=0;
inline bool tag_ready=false;
inline std::array<bool,2> tag_presentation_reserve{};
inline bool (*prepare_tag_assist)(int,JStarsTag::AssistSkill){};
inline bool (*start_tag_assist)(int,JStarsTag::AssistSkill){};
inline JStarsTag::AssistProgress (*query_tag_assist)(int){};
inline void (*advance_tag_assist)(int,unsigned){};
inline void (*stop_tag_assist)(int){};
inline void (*reset_tag_assists)(){};

inline void ResetTagObservation(){
    ResetTrainingRoleComparisons();
    tag_name_playback={};tag_voice_reports=0;
    if(reset_tag_assists)reset_tag_assists();
    tag_active_pair.store(0,std::memory_order_relaxed);
    for(size_t team=0;team<tag_teams.size();++team){
        tag_step_pairs[team].store(0,std::memory_order_relaxed);
        tag_expected_panel[team].store(-1,std::memory_order_relaxed);
        tag_entry_actor[team].store(-1,std::memory_order_relaxed);
        tag_entry_transform[team].store(0,std::memory_order_relaxed);
        tag_no_push[team].store(-1,std::memory_order_relaxed);
        tag_hidden_trap[team].store(-1,std::memory_order_relaxed);
        tag_stationary_exit[team].store(-1,std::memory_order_relaxed);
        tag_pad_down[team].store(false,std::memory_order_relaxed);
    }
    tag_roster.reset();
    tag_select_roster=0;
    tag_pad_edges={};network_tag_code={};
    JStarsOnlineTagCommands::accepted.store(0,std::memory_order_release);
    applied_tag_commands={};
    tag_pending_directions={};
    tag_opponent_locks={};
    tag_lock_transfer_pending.store(false,std::memory_order_relaxed);
    tag_communication_hidden=false;
    tag_teams={};
    tag_cooldown_hud={};
    tag_setup_frames=0;
    tag_ready=false;
    tag_presentation_reserve={};
}
// Diagnostic-only counters: capped sampling, no changes to gameplay state.
inline uint64_t postko_verdict_observations=0;

inline int original_clock_seconds=0;
inline EntryHook init_hook,dispatch_hook,widget_hook,render_hook,clock_ctor_hook,clock_hook,rule_hook,verdict_hook;
inline EntryHook tag_setup_hook,tag_player_edit_hook,tag_setup_text_hook,tag_compare_text_hook;
inline EntryHook tag_select_roster_hook;
inline EntryHook tag_card_role_hook;
inline EntryHook tag_marker_hook,tag_player_panel_hook;
inline EntryHook tag_cooldown_hud_hook;
inline EntryHook tag_stream_voice_hook,tag_action_voice_hook,tag_voice_stop_hook;
inline EntryHook tag_burst_collect_hook,tag_lifecycle_event_hook;
inline EntryHook tag_body_push_hook;
inline EntryHook tag_camera_lock_hook,tag_camera_effect_hook,tag_target_prune_hook;
inline EntryHook tag_camera_transition_hook,tag_camera_follow_hook;
inline EntryHook pause_layout_hook,pause_confirm_hook,pause_cancel_hook,pause_index_hook,pause_text_hook,pause_input_hook;
inline EntryHook quick_select_handoff_hook;
inline PauseMenus pause_menus;
using NativeSelectSeat=std::array<int,11>;
struct TrainingQuickSelect {
    QuickSelection selection;
    QuickSelection initial;
    std::array<NativeSelectSeat,6> seats{};
    std::array<int,8> stage_settings{};
};
inline TrainingQuickSelect quick_select_draft;
inline std::optional<TrainingQuickSelect> quick_select_pending;
// Logical CPU slots are opponent 1, opponent 2, then the player's native ally.
// Actor IDs are resolved from live classes; helpers/assists never enter here.
inline std::array<DummyBehavior,3> cpu_behaviors{};
// The native damage bank uses 64 for automatic get-up and 65 for ukemi.
// Both are damage-family actions, but Cross must be released on entry.
inline constexpr bool TrainingRecoveryHitstun(int action){
    return JStarsTag::IsHitReaction(action) && action!=64 && action!=65;
}
struct TrainingRecoveryMash {
    int actor=-1;
    bool pressed=false;
    void Advance(int id,bool hitstun){
        if(!hitstun || id<0){*this={};return;}
        pressed=actor!=id || !pressed;
        actor=id;
    }
    bool Pressed(int id)const{return actor==id && pressed;}
    bool Command(int id){
        // Damage can begin after the tick-level sampling but before input
        // publication. Arm the first press immediately and keep duplicates stable.
        if(actor!=id)Advance(id,true);
        return Pressed(id);
    }
};
struct CpuActivityState {
    RecoveryGuard recovery;
    DummyDrill drill;
    bool pulse{};
    unsigned effort_gesture{};
    TrainingRecoveryMash mash;
};
inline std::array<CpuActivityState,3> cpu_activity{};
// Primary aliases preserve the existing recording/combat adapter interface.
inline auto& dummy_behavior=cpu_behaviors[0];
inline auto& dummy_recovery_guard=cpu_activity[0].recovery;
inline auto& dummy_drill=cpu_activity[0].drill;
inline auto& dummy_drill_pulse=cpu_activity[0].pulse;
inline auto& dummy_effort_gesture=cpu_activity[0].effort_gesture;
inline unsigned dummy_hz=60;
inline DummyTape dummy_tape;
inline std::atomic<bool> dummy_tape_running{};
inline std::array<HealthSetting,2> training_health;
struct HealthRecoveryState {
    uintptr_t fighter{};
    int last_health{};
    StaminaRecovery clock;
};
inline std::array<HealthRecoveryState,2> health_recovery{};
inline std::array<MeterSelection,4> meter_settings;
inline int player_fighter=-1;
inline std::array<int,3> controllable_cpu_ids{-1,-1,-1};
inline std::atomic<unsigned> controlled_cpus{};
inline unsigned dummy_tape_slot=0;
inline int TrainingCpuSlot(int actor){
    if(actor>=0)for(size_t i=0;i<controllable_cpu_ids.size();++i)
        if(controllable_cpu_ids[i]==actor)return int(i);
    return -1;
}
inline int TrainingTapeActor(){return dummy_tape_slot<3?controllable_cpu_ids[dummy_tape_slot]:-1;}
inline bool TrainingTapeControlled(){return dummy_tape_slot<3 && (controlled_cpus.load()&(1u<<dummy_tape_slot));}
inline std::atomic<TapeMode> dummy_tape_status{TapeMode::Idle};
inline std::array<unsigned,32> reset_neutral_ticks{};
inline bool menu_reset_requested=false;
inline EntryHook health_damage_hook;
inline void StopDummyTape(){
    dummy_tape.Stop();dummy_tape_running=false;dummy_tape_status=TapeMode::Idle;
}
inline void ResetDummySettings(){
    cpu_behaviors={};cpu_activity={};dummy_tape_slot=0;
    controlled_cpus=0;reset_neutral_ticks={};
    StopDummyTape();dummy_tape.Reset();training_health={};health_recovery={};meter_settings={};menu_reset_requested=false;
}
inline TrainingTools tool_settings;
inline std::atomic<bool> tools_requested{};
inline void PublishTools(){
    tools_requested.store(tool_settings.speed!=TrainingSpeed::Normal ||
                          tool_settings.action_states || tool_settings.hitboxes);
    JStarsLatency::training_step_owns_dpad_right=false;
}
inline TrainingCadence tool_cadence;
inline TrainingToolFrame tool_frame;
inline thread_local TrainingToolFrame tool_capture;
inline BattleToken tool_capture_token;
inline void* tool_scheduler=nullptr;
inline bool tool_tick_skipped=false;
inline thread_local bool capture_attack_shapes=false;
inline bool (*read_step_input)()=nullptr;
inline EntryHook battle_tick_hook,battle_collision_hook,battle_finalize_hook;
inline EntryHook native_battle_driver_hook,native_battle_phase_four_hook;
inline void (*observe_battle_tick)(const void*, bool){};
inline void (*after_battle_tick)(){};
inline void (*observe_fighter_input)(const void*){};
// Configure before guest entry and keep the observer alive until producers
// stop. This observes native invocations only; it is not a worker barrier.
inline void (*observe_native_phase)(uint32_t,void*,bool) noexcept{};
struct NativePhaseObservation {
    decltype(observe_native_phase) observer;
    uint32_t rva;void* object;
    NativePhaseObservation(uint32_t site,void* native_object) noexcept:
        observer(observe_native_phase),rva(site),object(native_object){
        if(observer)observer(rva,object,true);
    }
    NativePhaseObservation(const NativePhaseObservation&)=delete;
    NativePhaseObservation& operator=(const NativePhaseObservation&)=delete;
    ~NativePhaseObservation(){if(observer)observer(rva,object,false);}
};
inline EntryHook attack_segment_hook,attack_capsule_hook,attack_box_hook;
inline bool restart_pending=false;
inline uintptr_t restart_clock_owner=0;
inline BattleToken placed_pair{};
inline BattleToken spawn_sample_token{};
inline std::array<int,2> spawn_ids{-1,-1};
inline std::array<std::array<float,4>,2> spawn_points{};
inline std::array<float,2> previous_spawn_height{};
inline unsigned settled_spawn_samples=0;
inline std::atomic<bool> reset_chord_down{};
inline std::atomic<uint64_t> reset_chord_presses{};
inline uint64_t consumed_reset_press=0;
inline BattleToken cpu_roster_token{};
inline std::array<int,4> cpu_fighters{-1,-1,-1,-1};
inline EntryHook cpu_input_hook;
inline EntryHook online_battle_config_hook;
inline EntryHook online_roster_builder_hook;
inline EntryHook online_duel_resources_hook;
inline thread_local bool online_duel_roster_rejected{};
inline EntryHook online_channel_tick_hook,online_friendly_enter_hook,online_ranked_enter_hook;
inline EntryHook online_channel_create_hook,online_channel_search_hook;
inline EntryHook online_team_copy_hook;
inline ResourceSettings resource_settings;
inline std::array<StaminaRecovery,32> stamina_recovery;
inline EntryHook stamina_hook,burst_duration_hook,support_cooldown_hook,ultimate_charge_hook;
inline bool (*hold_burst_timer)(const void*){};
inline unsigned resource_reports=0;
inline unsigned resource_admissions=0;
inline HudSettings hud_settings;
inline TrainingPreferenceWriter training_save;
inline std::optional<TrainingPreferences> saved_training;
inline const HudSettings& ReplayHudSettings(){
    static const auto visible=[] {HudSettings settings;settings.Apply(HudPreset::Visible);return settings;}();
    return saved_training?saved_training->hud:visible;
}
template<class Edit>
inline void PublishTrainingPreferences(bool preserve_saved,Edit edit){
    try{
        auto snapshot=std::make_unique<TrainingPreferences>();
        if(preserve_saved && saved_training)*snapshot=*saved_training;
        edit(*snapshot);
        saved_training.emplace(*snapshot);
        training_save.Submit(std::move(snapshot));
    }catch(const std::exception& e){
        std::fprintf(stderr,"JSTARS_TRAINING save-snapshot-failed %s\n",e.what());
    }
}
inline void SaveReplayHudSettings(const HudSettings& settings){
    // The shared HUD preference is the only field Replay may edit.
    PublishTrainingPreferences(true,[&](TrainingPreferences& p){p.hud=settings;});
}
inline void SaveTrainingPreferences(){
    if(!enabled || !training_save.Configured() || !session.Owns(token))return;
    PublishTrainingPreferences(false,[](TrainingPreferences& p){
        p.rules=session.settings();
        p.resources=resource_settings;
        p.hud=hud_settings;
        p.tools=tool_settings;
        p.behavior=dummy_behavior;
        p.controlled=controlled_cpus.load();
        p.health=training_health;
        p.tape=dummy_tape;
        p.tag_partners=training_tag_partners;
        p.secondary_behaviors={cpu_behaviors[1],cpu_behaviors[2]};
        p.record_target=dummy_tape_slot;
    });
}
inline void SaveTrainingRoleChoices(){
    if(!enabled || !training_save.Configured())return;
    // Selection has no battle token. Change only its durable class choices.
    PublishTrainingPreferences(true,[](TrainingPreferences& p){p.tag_partners=training_tag_partners;});
}
inline void RestoreTrainingPreferences(){
    if(!saved_training)return;
    const auto& p=*saved_training;
    session.RestoreRules(p.rules);resource_settings=p.resources;hud_settings=p.hud;
    tool_settings=p.tools;cpu_behaviors={p.behavior,p.secondary_behaviors[0],p.secondary_behaviors[1]};
    controlled_cpus=p.controlled;dummy_tape_slot=p.record_target;
    training_health=p.health;dummy_tape=p.tape;dummy_tape.Stop();
    for(auto& h:training_health)h.pending=h.mode!=HealthMode::Normal;
    health_recovery={};
    cpu_activity={};stamina_recovery={};
}
inline void ConfigureTrainingSave(const std::filesystem::path& user){
    saved_training=training_save.Open(user/"training-settings.json");
    training_tag_partners=saved_training?saved_training->tag_partners:std::array<bool,2>{true,true};
}
inline EntryHook hud_hook;
inline unsigned hud_reports=0;
// HUD performance modes are selected once at launch by JSTARS_HUD_PROBE.
// Unhooked still retains the general menu text renderer needed for Training.
inline HudProbeMode hud_probe_mode=HudProbeMode::Filtered;
struct HudProbeMetrics {
    std::uint64_t hud_calls=0, hud_ns=0;
    std::uint64_t render_calls=0, render_samples=0, render_sample_ns=0;
    std::uint64_t suppressed_draws=0, rule_ticks=0, started_ms=0;
    std::uint64_t stamina_checks=0, stamina_samples=0, stamina_sample_ns=0, stamina_writes=0;
    std::uint64_t voltage_checks=0,voltage_owner_checks=0,voltage_writes=0;
    std::uint64_t hud_cache_hits=0,hud_cache_rebuilds=0,hud_cache_rejects=0;
    std::uint64_t hud_owner_ns=0,hud_capture_ns=0,hud_filter_calls=0;
};
inline HudProbeMetrics hud_probe_metrics{};
inline void ResetHudProbe(){
    hud_probe_metrics={};
    JStarsHudMemory::counters={};
}
using HudProbeClock=std::chrono::steady_clock;
inline std::uint64_t HudProbeNs(HudProbeClock::time_point t) {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(HudProbeClock::now()-t).count());
}
struct HudProbeHudCall {
    HudProbeClock::time_point started=HudProbeClock::now();
    ~HudProbeHudCall(){
        ++hud_probe_metrics.hud_calls;
        hud_probe_metrics.hud_ns+=HudProbeNs(started);
    }
};
struct HudProbeRenderCall {
    bool sample=false;
    HudProbeClock::time_point started{};
    HudProbeRenderCall(){
        ++hud_probe_metrics.render_calls;
        // The full RenderHook includes native draw work; sampling reduces
        // measurement overhead without changing original draw semantics.
        sample=(hud_probe_metrics.render_calls & 127)==0;
        if(sample)started=HudProbeClock::now();
    }
    ~HudProbeRenderCall(){
        if(sample){++hud_probe_metrics.render_samples;
            hud_probe_metrics.render_sample_ns+=HudProbeNs(started);}
    }
};
inline HudProbeMode HudProbeEnvironment(){
    char value[32]{};
    const auto n=GetEnvironmentVariableA("JSTARS_HUD_PROBE",value,DWORD(sizeof(value)));
    return n>0 && n<sizeof(value) ? ParseHudProbeMode(value) : HudProbeMode::Filtered;
}
inline void HudProbeReport(bool replay=false){
    // Training samples the rule tick. Replay samples at the HUD boundary.
    // Neither route reports per draw submission or while visiting widgets.
    if(!replay && (!session.Owns(token) || session.phase()!=Phase::Battle))return;
    if((++hud_probe_metrics.rule_ticks & 31)!=0)return;
    const auto now=static_cast<std::uint64_t>(GetTickCount64());
    if(!hud_probe_metrics.started_ms){hud_probe_metrics.started_ms=now;return;}
    const auto elapsed=now-hud_probe_metrics.started_ms;
    if(elapsed<5000)return;
    const auto& m=hud_probe_metrics;
    const auto hud_us=m.hud_calls ? (m.hud_ns/1000)/m.hud_calls : 0;
    const auto render_us=m.render_samples ? (m.render_sample_ns/1000)/m.render_samples : 0;
    const auto& settings=replay?ReplayHudSettings():hud_settings;
    const unsigned visible_mask=HudVisibilityMask(settings);
    JStarsDualView::PerformanceRecord("JSTARS_HUD_PROBE mode=%s scope=%s interval_ms=%llu rule_ticks=%llu "
        "hud_calls=%llu hud_avg_us=%llu render_calls=%llu render_samples=%llu "
        "render_sample_avg_us=%llu suppressed=%llu resource_mask=%u hud_preset=%u "
        "stamina_checks=%llu stamina_samples=%llu stamina_sample_avg_ns=%llu stamina_writes=%llu "
        "cache_hits=%llu cache_rebuilds=%llu cache_rejects=%llu filter_calls=%llu owner_avg_us=%.3f capture_avg_us=%.3f visible_mask=%u snapshot_reads=%llu snapshot_failures=%llu snapshot_bytes=%llu "
        "stamina_mode=%u voltage_checks=%llu voltage_owner_checks=%llu voltage_writes=%llu\n",
        HudProbeModeName(hud_probe_mode),replay?"replay":"training",
        static_cast<unsigned long long>(elapsed),
        static_cast<unsigned long long>(m.rule_ticks),
        static_cast<unsigned long long>(m.hud_calls),
        static_cast<unsigned long long>(hud_us),
        static_cast<unsigned long long>(m.render_calls),
        static_cast<unsigned long long>(m.render_samples),
        static_cast<unsigned long long>(render_us),
        static_cast<unsigned long long>(m.suppressed_draws),
        replay?0u:resource_settings.mask,static_cast<unsigned>(settings.preset),
        static_cast<unsigned long long>(m.stamina_checks),
        static_cast<unsigned long long>(m.stamina_samples),
        static_cast<unsigned long long>(m.stamina_samples?m.stamina_sample_ns/m.stamina_samples:0),
        static_cast<unsigned long long>(m.stamina_writes),
        static_cast<unsigned long long>(m.hud_cache_hits),static_cast<unsigned long long>(m.hud_cache_rebuilds),
        static_cast<unsigned long long>(m.hud_cache_rejects),static_cast<unsigned long long>(m.hud_filter_calls),
        m.hud_filter_calls?double(m.hud_owner_ns)/m.hud_filter_calls/1000.:0.,
        m.hud_filter_calls?double(m.hud_capture_ns)/m.hud_filter_calls/1000.:0.,visible_mask,
        static_cast<unsigned long long>(JStarsHudMemory::counters.reads),
        static_cast<unsigned long long>(JStarsHudMemory::counters.failures),
        static_cast<unsigned long long>(JStarsHudMemory::counters.bytes),
        static_cast<unsigned>(resource_settings.stamina),
        static_cast<unsigned long long>(m.voltage_checks),
        static_cast<unsigned long long>(m.voltage_owner_checks),
        static_cast<unsigned long long>(m.voltage_writes));
    ResetHudProbe();hud_probe_metrics.started_ms=now;
}
struct HudDrawScope { const HudSettings* settings{};uintptr_t widget=0;size_t index=HudWidgets.size(); };
inline thread_local HudDrawScope hud_draw;
inline thread_local bool hud_owns_gate=false;
// Cache identities, not memory mappings. Every call takes checked snapshots of
// the manager, nodes and widgets before comparing them with admitted identities.
struct HudWidgetCache {
    BattleToken token{};
    uintptr_t manager=0,first_node=0,last_node=0;
    std::array<uintptr_t,48> widgets{};
    std::array<uintptr_t,48> nodes{};
    bool valid=false;
};
inline HudWidgetCache hud_widget_cache{};
inline unsigned hud_snapshot_reports=0;
inline bool HideHudDraw(uintptr_t context);
inline uintptr_t pause_child=0,pause_text_table=0,pause_original_descriptor=0;
inline PauseDescriptor replay_pause_root;
inline uintptr_t replay_pause_child{},replay_pause_clock{},replay_pause_text_table{};
inline BattleToken pause_token;
using Unary=void(__attribute__((sysv_abi))*)(void*);
// Online input can hold the outer battle driver until a frame is ready.
// A handled callback runs the original driver or leaves the frame pending.
inline bool (*around_native_battle_driver)(void*,Unary) noexcept{};
// Optional local control camera processing shares the Training/Tag follow
// hook, so enabling Auto-LockOn never installs a second trampoline at 48200.
inline void (*follow_camera_observer)(void*,Unary){};
using Render=void(__attribute__((sysv_abi))*)(void*,void*,float);
template<class T> auto Function(size_t rva){return JStarsGuest::Cast<T>(base+rva);}
inline bool Readable(uintptr_t p,size_t n) {
    if(!p || n>UINTPTR_MAX-p)return false;
    const auto end=p+n;
    while(p<end){MEMORY_BASIC_INFORMATION m{};
        if(!VirtualQuery(reinterpret_cast<void*>(p),&m,sizeof(m)) || m.State!=MEM_COMMIT ||
           (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return false;
        auto next=reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize;
        if(next<=p)return false;p=std::min(next,end);
    }return true;
}
template<class T> inline T TagNativeField(uintptr_t p){
    T value;
    std::memcpy(&value,reinterpret_cast<const void*>(p),sizeof(T));
    return value;
}
template<class T> T Read(uintptr_t p){return Readable(p,sizeof(T))?TagNativeField<T>(p):T{};}
inline std::span<std::byte> Span(uintptr_t p,size_t n){return Readable(p,n)?std::span<std::byte>(reinterpret_cast<std::byte*>(p),n):std::span<std::byte>();}
inline void Log(const char* event,uintptr_t object=0,int value=0){if(!diagnostic_output)return;std::printf("JSTARS_TRAINING %s object=%llx value=%d thread=%lu\n",event,(unsigned long long)object,value,GetCurrentThreadId());std::fflush(stdout);}
inline uintptr_t Resource(uintptr_t widget,int row,int part){
    auto context=Read<uintptr_t>(Read<uintptr_t>(widget+0x40)+8);
    if(!context || row<0 || row>=7 || part<0 || part>=8)return 0;
    using Find=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,uint32_t);
    return Function<Find>(0x1fc070)(context,Read<uint32_t>(base+0x7eb9d0+row*32+part*4));
}
inline bool Writable(uintptr_t p,size_t n);
inline bool BattleContainsClock(uintptr_t owner);
inline int CampaignTagContext(){
    if(!JStarsTag::preview_enabled || session.phase()!=Phase::Inactive ||
       JStarsOnline::lobby_room_id.load(std::memory_order_acquire))return 0;
    const auto progress=Read<uintptr_t>(base+0x7e7078);
    if(!Readable(progress,0x1c) || unsigned(Read<int>(progress+0x10))>1)return 0;
    const auto context=Read<int>(progress+0x18);
    return context>=1 && context<=3?context:0;
}
inline bool TrainingTagBattle(){
    return tag_clock && tag_clock==token.owner && session.Owns(token);
}
inline void RestoreTagLocalSlot(){
    using Config=uintptr_t(__attribute__((sysv_abi))*)();
    for(size_t team=0;team<tag_teams.size();++team){
        const auto& state=tag_teams[team];
        if(!state.local_slot_field || state.original_local_slot<0)continue;
        const auto config=Function<Config>(0x17220)();
        if(!config)continue;
        const auto first=config+0x48150;
        const auto field=state.local_slot_field;
        if((field==first || field==first+sizeof(int)) && Writable(field,4))
            std::memcpy(reinterpret_cast<void*>(field),&state.original_local_slot,sizeof(int));
    }
}
inline void ResetFreeCamera();
inline std::atomic<bool> gallery_camera_scene{};
inline uintptr_t gallery_camera_clock{};
inline void AdmitMenu(){
    if(!menu || !submenu)return;
    auto span=Span(menu,0x190);
    if(Read<int>(menu+0xb0)!=2 && render_context)return;
    const auto has_row=[&](int row){return Resource(submenu,row,0) && Resource(submenu,row,2);};
    if(enabled && !has_row(2))return;
    const int first_tag=JStarsTag::FirstMenuRow(enabled);
    tag_menu_rows=0;
    if(JStarsTag::preview_enabled)
        while(tag_menu_rows<2 && has_row(first_tag+tag_menu_rows))++tag_menu_rows;
    const bool expanded=ExpandFreeBattleSelector(span,true,Function<SelectorInitialize>(0x128560),tag_menu_rows,enabled);
    if(Read<int>(menu+0xb0)==first_tag+tag_menu_rows)
        render_context=Read<uintptr_t>(Read<uintptr_t>(submenu+0x40)+8);
    if(expanded){
        Log("menu-ready",submenu);
        if(JStarsTag::preview_enabled){
            std::printf("JSTARS_TAG menu-rows=%d\n",tag_menu_rows);
            std::fflush(stdout);
        }
    }
}
inline void __attribute__((sysv_abi)) MenuInit(void* p){
    std::lock_guard lock(gate);
    RestoreTagLocalSlot();
    if(JStarsGalleryReplay::timeline.ModernPlayback()){
        JStarsGalleryReplay::timeline.ClosePlayback();
        JStarsGalleryReplay::timeline.Reset();
    }
    JStarsDualView::SetSession(false);
    gallery_camera_scene=false;
    gallery_camera_clock=0;
    ResetFreeCamera();
    const bool training_restart=restart_pending && session.phase()==Phase::Loading;
    if(!training_restart)session.Leave();
    token={};admitted_rule=0;
    pause_child=pause_text_table=pause_original_descriptor=0;pause_token={};original_clock_seconds=0;
    replay_pause_child=replay_pause_clock=replay_pause_text_table=0;
    postko_verdict_observations=0;verdict_reports=0;
    hud_widget_cache={};ResetHudProbe();
    tag_menu_rows=0;
    if(!training_restart)tag_players=0;
    campaign_tag_choice={};tag_player_only=false;
    tag_menu_return_pending=false;
    tag_clock=0;
    ResetTagObservation();

    menu=reinterpret_cast<uintptr_t>(p);submenu=render_context=0;stock_rearm_reports=0;
    JStarsGuest::Cast<Unary>(init_hook.Original())(p);
    auto manager=Read<uintptr_t>(menu+0x58);auto widget=Read<uintptr_t>(manager+0x90);
    if(Read<uintptr_t>(widget)==base+0x7c1ab0)submenu=widget;
    AdmitMenu();
    std::printf("JSTARS_TRAINING menu-init widget=%llx context=%llx text=%llx background=%llx count=%d\n",
        (unsigned long long)widget,(unsigned long long)Read<uintptr_t>(Read<uintptr_t>(widget+0x40)+8),
        (unsigned long long)Resource(widget,2,0),(unsigned long long)Resource(widget,2,2),Read<int>(menu+0xb0));std::fflush(stdout);
}
inline void __attribute__((sysv_abi)) MenuDispatchHook(void* p,int mode,int arg){
    std::lock_guard lock(gate);
    if(mode==FreeBattleMainIndex)JStarsNetworkInput::enabled=false;
    quick_select_pending.reset();
    Log("menu-confirm",reinterpret_cast<uintptr_t>(p),mode==3?Read<int>(reinterpret_cast<uintptr_t>(p)+0xb4):-1);
    const bool restarting=std::exchange(restart_pending,false);
    restart_clock_owner=0;
    const int players=mode==FreeBattleMainIndex
        ? JStarsTag::MenuPlayers(Read<int>(reinterpret_cast<uintptr_t>(p)+0xb4),enabled,tag_menu_rows) : 0;
    const bool dispatched=DispatchMenu(session,Span(reinterpret_cast<uintptr_t>(p),0x190),mode,arg,
                 JStarsGuest::Cast<MenuDispatch>(dispatch_hook.Original()),restarting,tag_menu_rows,enabled);
    if (dispatched && mode == FreeBattleMainIndex) {
        const int row = Read<int>(reinterpret_cast<uintptr_t>(p) + 0xb4);
        JStarsDualView::SetSession(players == 2 ||
            row == static_cast<int>(FreeBattleChoice::TwoPlayers));
    }
    const bool training_tag=JStarsTag::preview_enabled && session.phase()!=Phase::Inactive;
    tag_players=dispatched?(training_tag?1:players):0;
    campaign_tag_choice={};tag_player_only=false;
    tag_clock=0;
    ResetTagObservation();
    if(tag_players){
        std::printf("JSTARS_TAG selected players=%d training=%d\n",tag_players.load(),training_tag);
        std::fflush(stdout);
    }
    token={};render_context=0;hud_widget_cache={};ResetHudProbe();
    if(session.phase()==Phase::Selecting){
        ResetDummySettings();
        tool_settings={};tool_cadence={};tool_frame={};
        hud_settings={};hud_reports=0;resource_settings={};resource_reports=0;resource_admissions=0;
        RestoreTrainingPreferences();
    }
    if(session.phase()==Phase::Inactive){tool_settings={};ResetDummySettings();}
    PublishTools();
    Log(session.phase()==Phase::Selecting?"selection-start":"normal-selection");
}
inline void __attribute__((sysv_abi)) WidgetUpdate(void* p){
    std::lock_guard lock(gate);
    JStarsGuest::Cast<Unary>(widget_hook.Original())(p);
    auto widget=reinterpret_cast<uintptr_t>(p);
    if(widget==submenu)AdmitMenu();
    if(widget!=submenu || Read<int>(widget+0x60)!=3 || Read<int>(widget+0x68)!=0)return;
    if(tag_menu_return_pending && Writable(menu+0x180,12)){
        // The original confirmation locks input until the submenu animation
        // reports completion. A reused Free Battle screen is already idle.
        const std::array<int,3> returned{0,1,0};
        std::memcpy(reinterpret_cast<void*>(menu+0x180),returned.data(),sizeof(returned));
        tag_menu_return_pending=false;
        std::printf("JSTARS_TAG menu-return-ready rows=%d\n",Read<int>(menu+0xb0));
        std::fflush(stdout);
    }
    using Visible=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    // Original row resources already own the selection/confirm animations.
    // Keep those six resources, hiding only the two Gallery label textures.
    for(int row=2;row<JStarsTag::FirstMenuRow(enabled)+tag_menu_rows;++row)
        for(int part=0;part<8;++part)
            if(auto r=Resource(widget,row,part))Function<Visible>(0x200680)(r,part>=2);
}
#include "training_tag_selection.hpp"
inline void (*observe_ui_draw)(void*,float){};
inline bool DrawLabels(std::span<const NativeLabel> labels,float depth,uintptr_t image_base=base,float glyph_width=1.f){
    // A stage-menu caller can use the same admitted font pass when Training
    // itself is disabled. Its verified image base is independent of Training.
    const auto base=image_base;
    auto renderer=Read<uintptr_t>(base+0x81a8f8),allocator=Read<uintptr_t>(renderer+0x10);
    auto arena=DecodeNativeFrameArena(Span(allocator,0x60),base+0x7d97d0);
    // Do not consume somebody else's pending font queue. Native flush owns it.
    if(!arena || Read<uintptr_t>(base+0x81ac20) || !Read<int>(base+0x81abd0))return false;
    auto batch=Read<uintptr_t>(renderer+0xa0);
    if(!Readable(batch,0x54) || arena->available()<NativeLabelBytes(labels)+0x1000)return false;
    auto again=DecodeNativeFrameArena(Span(allocator,0x60),base+0x7d97d0);
    if(!again || !SameNativeFrame(*arena,*again))return false;
    Function<Unary>(0x33eea0)(reinterpret_cast<void*>(renderer));
    bool queued=QueueNativeLabels(NativeFontApi::AtVerifiedBase(base),NativeFontPass::FromArena(*arena,true,true),labels,glyph_width);
    if(queued){
        using Batch=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,uintptr_t,const char*,int,int);
        auto pass=Function<Batch>(0x33f520)(renderer,batch,"Training native text",0,Read<int>(batch+0x50));
        using Submit=void(__attribute__((sysv_abi))*)(uintptr_t,int,float);
        Function<Submit>(0x3480d0)(pass,7,depth);
    }
    Function<Unary>(0x33ef50)(reinterpret_cast<void*>(renderer));return queued;
}
inline void __attribute__((sysv_abi)) RenderHook(void* context,void* batch,float depth){
    // Both HUD paths run native widgets synchronously under HudRender's gate.
    // UI draws outside that scope still acquire it here.
    std::unique_lock lock(gate,std::defer_lock);
    if(!hud_owns_gate)lock.lock();
    if(tag_players && tag_ready &&
       (!TrainingTagBattle() || (*tag_roster)[0].fighters[1]>=0) && JStarsTag::IsTeamCommunicationDraw(
           reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base)){
        if(!std::exchange(tag_communication_hidden,true)){
            std::puts("JSTARS_TAG team-communication-hidden");
            std::fflush(stdout);
        }
        return;
    }
    // The general RenderHook is still needed for the Free Battle Training
    // label, even when the battle HUD hook is absent in Unhooked mode.
    const bool battle_probe=(session.Owns(token) && session.phase()==Phase::Battle) ||
        (gallery_camera_scene.load(std::memory_order_relaxed) && JStarsPerformance::DetailedEnabled());
    // std::optional avoids recording original menu draws outside battle.
    std::optional<HudProbeRenderCall> measure;
    if(battle_probe)measure.emplace();
    if(HideHudDraw(reinterpret_cast<uintptr_t>(context))){
        if(battle_probe)++hud_probe_metrics.suppressed_draws;
        return;
    }
    JStarsGuest::Cast<Render>(render_hook.Original())(context,batch,depth);
    if(tag_ready && tag_roster && TagCooldownDividerVisible){
        const auto id=reinterpret_cast<uintptr_t>(context);
        for(const auto& marker:tag_cooldown_hud)if(marker.context==id && marker.scale>0){
            using Dimension=int(__attribute__((sysv_abi))*)();
            const float sx=Function<Dimension>(0x34cf20)()/1280.f;
            const float sy=Function<Dimension>(0x34cf30)()/720.f;
            if(marker.color>>24){
                const NativeLabel label{"-",marker.x*sx,marker.y*sy,marker.scale*sy,marker.color};
                DrawLabels({&label,1},depth);
            }
        }
    }
    if(observe_ui_draw)observe_ui_draw(context,depth);
    if(reinterpret_cast<uintptr_t>(context)!=render_context || !submenu ||
       Read<int>(submenu+0x60)!=3 || Read<int>(submenu+0x68)!=0)return;
    using Vector=void(__attribute__((sysv_abi))*)(uintptr_t,float*);
    using Dimension=int(__attribute__((sysv_abi))*)();
    const float x_scale=Function<Dimension>(0x34cf20)()/1280.f;
    const float y_scale=Function<Dimension>(0x34cf30)()/720.f;
    std::array<NativeLabel,3> labels;
    size_t count=0;
    const int highlighted_row=Read<int>(menu+0xb4);
    const auto append=[&](int row,std::string_view name) {
        const bool selected=row==highlighted_row;
        auto resource=Resource(submenu,row,selected?1:0);
        if(!Readable(resource,0x120))return;
        float position[2]{},scale[2]{},color[4]{};
        Function<Vector>(0x200930)(resource,position);Function<Vector>(0x2009c0)(resource,scale);
        Function<Vector>(0x200a50)(resource,color);
        auto alpha=uint32_t(std::clamp(color[3],0.f,1.f)*255.f);
        const uint32_t color_rgb=selected?0x00201808:0x00ffffff;
        labels[count++]={name,position[0]*x_scale,position[1]*y_scale,
                         .8f*std::abs(scale[1])*y_scale,color_rgb|(alpha<<24)};
    };
    if(enabled)append(2,"Training");
    const int first_tag=JStarsTag::FirstMenuRow(enabled);
    if(tag_menu_rows>=1)append(first_tag,"Tag-Team Battle");
    if(tag_menu_rows>=2)append(first_tag+1,"Tag-Battle (2 Player)");
    if(!count)return;
    // These dynamic rows are anchored in full-target pixels before the
    // front-end presentation puts the entire drawing into the 16:9 area.
    // Match the rows' anchor transform on glyph width as well as height.
    const float glyph_width = JStarsGraphics::FrontendCanvas::Active() && y_scale>0
        ? x_scale/y_scale : 1.f;
    bool drawn=DrawLabels(std::span(labels).first(count),depth,base,glyph_width);
    if(text_reports<4){
        std::printf("JSTARS_TRAINING label draw=%d count=%zu\n",drawn,count);
        std::fflush(stdout);++text_reports;
    }
}
inline void ScopeTrainingBattle(int mode){
    if(!JStarsNetworkInput::connection_online)return;
    JStarsNetworkInput::SelectBattleMode(mode);
    if(JStarsNetworkInput::enabled){
        JStarsDualView::SetSession(false);
        session.Leave();token={};ResetDummySettings();
        tools_requested=false;dummy_tape_running=false;
        restart_pending=false;restart_clock_owner=0;
    }
}
inline void __attribute__((sysv_abi)) ClockCtor(void* p){
    namespace gallery=JStarsGalleryReplay;
    using Config=uintptr_t(__attribute__((sysv_abi))*)();
    const auto config=(JStarsNetworkInput::connection_online || gallery::enabled ||
                       campaign_tag_choice.context)?Function<Config>(0x17220)():0;
    const int mode=Readable(config,8)?Read<int>(config+4):-1;
    if(JStarsNetworkInput::connection_online)ScopeTrainingBattle(mode);
    else{
        JStarsBattleCamera::Reset();
        if(JStarsBurstTypes::image)JStarsBurstTypes::ResetChargePenalties();
    }
    const auto replay=mode==3 && gallery::enabled?gallery::timeline.PlaybackSettings():std::nullopt;
    if(replay){
        gallery::timeline.StartPlayback();
        if(!JStarsNetworkInput::connection_online)
            for(auto reset:JStarsNetworkInput::battle_reset_hooks)reset();
    }
    // Start each local campaign round from the selected native roster. The
    // context and selected character identities must still match at arming.
    {
        std::lock_guard lock(gate);
        const auto context=CampaignTagContext();
        if(context && !JStarsNetworkInput::enabled && !replay && mode>=0 && mode<=1){
            tag_player_only=context==campaign_tag_choice.context && campaign_tag_choice.Ready();
            tag_players=tag_player_only?1:0;
        }else{
            if(tag_player_only)tag_players=0;
            tag_player_only=false;
        }
    }
    JStarsNetworkInput::tag_enabled=JStarsTag::preview_enabled;
    if(JStarsNetworkInput::enabled){
        JStarsNetworkInput::tag_enabled=JStarsOnline::UseTagPartners(JStarsTag::preview_enabled,
            JStarsOnline::duel_room_confirmed.load(),JStarsOnline::native_room_confirmed.load());
        tag_players=JStarsNetworkInput::tag_enabled?2:0;
    }
    if(replay){
        tag_players=replay->tag_players;
        tag_player_only=replay->player_only_tag;
        if(!replay->online && replay->tag_players && Readable(config+0x48150,8)){
            const std::array<int,2> slots{replay->local_slots[0],replay->local_slots[1]};
            if(Writable(config+0x48150,sizeof(slots)))
                std::memcpy(reinterpret_cast<void*>(config+0x48150),slots.data(),sizeof(slots));
        }
    }
    if(gallery::enabled && !replay && mode!=3){
        if((mode==0 || mode==2) && session.phase()==Phase::Inactive && Readable(config,0x48158)){
            gallery::Settings settings;
            settings.native_mode=static_cast<uint8_t>(mode);
            settings.map=Read<uint16_t>(config+0xc);
            settings.online=mode==2;
            settings.online_format=uint8_t(JStarsOnline::native_room_confirmed.load()?2:
                JStarsOnline::duel_room_confirmed.load()?1:0);
            settings.tag_players=static_cast<uint8_t>(tag_players.load(std::memory_order_relaxed));
            settings.player_only_tag=tag_player_only;
            settings.destroyed=gallery::stage_map.load(std::memory_order_relaxed)==settings.map &&
                               gallery::stage_destroyed.load(std::memory_order_relaxed);
            using Slots=void(__attribute__((sysv_abi))*)(int*,int*);
            std::array<int,2> slots{-1,-1};
            Function<Slots>(0x3c370)(&slots[0],&slots[1]);
            for(size_t n=0;n<slots.size();++n)
                if(slots[n]>=0 && slots[n]<6)settings.local_slots[n]=static_cast<int8_t>(slots[n]);
            gallery::timeline.StartLive(settings,Read<uint32_t>(config+0x1c));
        }else gallery::timeline.Reset();
    }
    std::lock_guard lock(gate);
    if(gallery::enabled && JStarsNetworkInput::enabled && JStarsOnlineMatchTrace::Enabled() && Readable(config,0x20)){
        const auto* format=JStarsOnline::native_room_confirmed.load()?"default":
            JStarsOnline::duel_room_confirmed.load()?"duel":"teams";
        JStarsOnlineMatchTrace::match.Reset(Read<uint16_t>(config+0xc),Read<uint32_t>(config+0x1c),
            JStarsRate::mode,format,tag_players.load(std::memory_order_relaxed));
    }
    ResetFreeCamera();
    gallery_camera_scene=gallery::enabled && mode==3;
    gallery_camera_clock=gallery_camera_scene?reinterpret_cast<uintptr_t>(p):0;
    hud_widget_cache={};ResetHudProbe();
    if(quick_select_pending){
        Log("quick-select-handoff-missed");
        quick_select_pending.reset();
    }
    if(tag_players || JStarsTag::preview_enabled){
        ResetTagObservation();
    }
    if(session.phase()==Phase::Selecting)session.BeginLoad();
    if(session.phase()==Phase::Loading){
        token=session.AttachBattle(reinterpret_cast<uintptr_t>(p));original_clock_seconds=0;
        restart_pending=false;
        restart_clock_owner=0;
        consumed_reset_press=reset_chord_presses.load();
        Log("battle-clock-attached",token.owner);
    }
    else if(session.Owns(token)){session.Leave();token={};Log("unexpected-clock-cleared");}
    JStarsGuest::Cast<Unary>(clock_ctor_hook.Original())(p);
    tag_clock=tag_players?reinterpret_cast<uintptr_t>(p):0;
}
inline bool BattleContainsClock(uintptr_t owner);
inline bool AttachRestartClock(uintptr_t owner){
    if(!restart_pending || session.phase()!=Phase::Loading || !owner ||
       owner!=restart_clock_owner || !BattleContainsClock(owner))return false;
    token=session.AttachBattle(owner);
    if(!session.Owns(token))return false;
    if(JStarsBurstTypes::image)JStarsBurstTypes::ResetChargePenalties();
    restart_pending=false;
    restart_clock_owner=0;
    consumed_reset_press=reset_chord_presses.load();
    Log("restart-clock-reattached",owner);
    return true;
}
inline void __attribute__((sysv_abi)) ClockUpdate(void* p){
    std::lock_guard lock(gate);auto address=reinterpret_cast<uintptr_t>(p);
    // Reselect constructs a clock. In-place Restart can reuse the existing
    // component and call this update directly after resetting its fields.
    if(restart_pending && address==restart_clock_owner &&
       (reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0xb0ccc ||
        Read<uint32_t>(address+0x34)>0))
        AttachRestartClock(address);
    if(session.Owns(token) && token.owner==address && !Read<int>(address+0x2c)){
        const int seconds=Read<int>(address+0x20);
        if(!original_clock_seconds && seconds>0 && seconds<=86400)original_clock_seconds=seconds;
        if(EnableUnlimitedClock(session,token,Span(address,0x68),base+0x7b99f0,Function<NativeClockInitialize>(0xb0ce0)))Log("clock-unlimited",address);
    }
    JStarsGuest::Cast<Unary>(clock_hook.Original())(p);
}
template<class T> inline bool ReadBattleField(uintptr_t object,size_t offset,T& value){
    if(!object || offset>UINTPTR_MAX-object || sizeof(T)>UINTPTR_MAX-object-offset)return false;
    SIZE_T read{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(object+offset),&value,sizeof(T),&read) &&
        read==sizeof(T);
}
inline bool BattleContainsClock(uintptr_t owner){
    if(!owner)return false;
    uintptr_t manager{};
    std::array<uintptr_t,2> links;
    if(!ReadBattleField(base,0x7e6f40,manager) || !ReadBattleField(manager,0,links))return false;
    auto scene=links[1];
    if(!scene && !ReadBattleField(links[0],0x88,scene))return false;
    // The native scene getters share this component table. Validate unique
    // registration and copy the clock header without separate mapping probes.
    std::array<uintptr_t,19> table;
    if(!ReadBattleField(scene,0,table) || std::count(table.begin()+1,table.end(),owner)!=1)return false;
    std::array<std::byte,0xc> clock;
    if(!ReadBattleField(owner,0,clock))return false;
    uintptr_t type{};
    int id{};
    std::memcpy(&type,clock.data(),sizeof(type));
    std::memcpy(&id,clock.data()+8,sizeof(id));
    return type==base+0x7b99f0 && id==15;
}
inline bool CurrentBattleContainsClock(){
    return session.Owns(token) && BattleContainsClock(token.owner);
}

inline bool TagBattleInputOpen(){
    using Flag=int(__attribute__((sysv_abi))*)(int);
    using Ready=int(__attribute__((sysv_abi))*)();
    return tag_players && tag_roster && BattleContainsClock(tag_clock) &&
           !Function<Flag>(0x3c5a0)(0) && !Function<Flag>(0x3c5a0)(1) &&
           Function<Ready>(0x3c5e0)();
}

inline uintptr_t TagFighterComponent(int actor,int type,uintptr_t vtable);
inline int GalleryActorKey(int actor) noexcept {
    if(actor<0 || actor>=24)return -1;
    const auto roster=gallery_roster_keys.load(std::memory_order_relaxed);
    for(unsigned seat=0;seat<6;++seat)
        if(((roster>>(seat*5))&31u)==static_cast<unsigned>(actor+1))return static_cast<int>(seat);
    // Native actor IDs outside the fighter roster occupy a distinct range.
    return actor+6;
}
inline void RefreshGalleryActorKeys(){
    using ActorForSlot=int(__attribute__((sysv_abi))*)(int,int);
    uint32_t keys=0;
    for(unsigned seat=0;seat<6;++seat){
        const int actor=Function<ActorForSlot>(0x3b740)(static_cast<int>(seat),0);
        if(actor>=0 && actor<24)keys|=static_cast<uint32_t>(actor+1)<<(seat*5);
    }
    gallery_roster_keys.store(keys,std::memory_order_relaxed);
}
struct TrainingActorInput {int device=-1,route=0,source=-1;};
inline TrainingActorInput TrainingInputRole(int actor){
    if(actor<0)return {};
    const auto component=TagFighterComponent(actor,1,0x7b1e20);
    if(!component)return {};
    if(JStarsGalleryReplay::timeline.Playing())
        if(const auto replay=JStarsGalleryReplay::timeline.RoleFor(GalleryActorKey(actor)))
            return {replay->device,replay->route,replay->source};
    const auto input=Read<std::array<int,7>>(component+0x200);
    return input[3]==actor?TrainingActorInput{input[2],input[5],input[4]}:TrainingActorInput{};
}
inline int TrainingHumanController(int actor){
    const auto input=TrainingInputRole(actor);
    return input.route==1 && unsigned(input.device)<2?input.device:-1;
}
inline BattleToken training_roles_token;
inline int training_player_team=0,training_primary_device=0;
inline std::array<int,2> training_native_humans{-1,-1};
inline int training_opponent_primary=-1;
inline std::array<int,2> tag_team_controllers{-1,-1};
inline int TrainingPlayerTeam(){return training_roles_token==token?training_player_team:0;}
inline int TrainingPrimaryDevice(){return training_roles_token==token?training_primary_device:0;}
inline bool RuntimeTagTeam(size_t team){
    return team<2 && tag_roster && (*tag_roster)[team].fighters[1]>=0;
}
inline std::optional<std::array<JStarsTag::BattleTeam,2>> ResolveRuntimeTagRoster(
    const std::array<std::array<int,4>,2>& native,bool training){
    auto roster=JStarsTag::ResolveRoster(native,!training && tag_players.load()==1);
    if(tag_player_only && !roster && !JStarsGalleryReplay::timeline.Playing()){
        JStarsGalleryReplay::timeline.CancelPlayerOnlyTagRecording();
        tag_players=0;tag_player_only=false;
        return {};
    }
    if(roster && tag_player_only){
        auto& player=(*roster)[0];
        if(!JStarsGalleryReplay::timeline.Playing()){
            using Character=int(__attribute__((sysv_abi))*)(int);
            const auto character=Function<Character>(0x3cd40);
            const auto leader=TrainingInputRole(player.fighters[0]);
            const auto reserve=TrainingInputRole(player.fighters[1]);
            // Missing/replaced/scripted teammates and non-player rounds must
            // keep the authored encounter intact; never bench a support actor.
            const auto human=[](TrainingActorInput input){return input.route==1 && input.device==0;};
            if(player.fighters[1]<0 || !campaign_tag_choice.Ready() ||
               !((human(leader) && reserve.route==3) || (human(reserve) && leader.route==3)) ||
               character(player.fighters[0])!=campaign_tag_choice.leader ||
               character(player.fighters[1])!=campaign_tag_choice.partner){
                JStarsGalleryReplay::timeline.CancelPlayerOnlyTagRecording();
                tag_players=0;tag_player_only=false;return {};
            }
        }
        (*roster)[1].fighters[1]=-1;
    }
    if(roster && JStarsGalleryReplayInput::SimulatedOnline()){
        for(auto& team:*roster){
            const bool first=TrainingInputRole(team.fighters[0]).route==2;
            const bool second=team.fighters[1]>=0 && TrainingInputRole(team.fighters[1]).route==2;
            if(first && second)team.fighters[1]=-1; // Never bench another online participant.
            else if(second)std::swap(team.fighters[0],team.fighters[1]);
        }
        if((*roster)[0].fighters[1]<0 && (*roster)[1].fighters[1]<0)tag_players=0;
    }
    if(roster && training)for(size_t team=0;team<2;++team)
        if(!training_tag_partners[team])(*roster)[team].fighters[1]=-1;
    return roster;
}
inline bool AnyRuntimeTagTeam(){return RuntimeTagTeam(0)||RuntimeTagTeam(1);}
inline int RuntimeTagTeamForActor(int actor){
    if(actor<0)return -1;
    for(size_t team=0;team<2;++team)if(RuntimeTagTeam(team)){
        const auto& fighters=(*tag_roster)[team].fighters;
        if(actor==fighters[0] || actor==fighters[1])return int(team);
    }
    return -1;
}
inline int TrainingDummyTagTeam(){return RuntimeTagTeamForActor(TrainingTapeActor());}
inline int RuntimeTagTeamForController(int player){
    if(player<0 || player>=2 || !tag_ready || !tag_roster)return -1;
    if(!TrainingTagBattle() && !JStarsNetworkInput::enabled)return player<tag_players.load()?player:-1;
    for(size_t team=0;team<2;++team)
        if(RuntimeTagTeam(team) && tag_team_controllers[team]==player)return int(team);
    // Training's explicit CPU-control route uses controller two, but must not
    // consume the D-pad of a native second human on a simultaneous team.
    if(player==1 && (training_roles_token!=token || training_native_humans[1]<0))
        for(size_t slot=0;slot<3;++slot)if(controlled_cpus.load()&(1u<<slot))
            return RuntimeTagTeamForActor(controllable_cpu_ids[slot]);
    return -1;
}
inline int RuntimeTagTeamForView(int view){
    if(view<0 || view>=2)return -1;
    if(JStarsNetworkInput::enabled)return RuntimeTagTeamForController(view);
    if(!TrainingTagBattle())return RuntimeTagTeam(view)?view:-1;
    for(size_t team=0;team<2;++team)
        if(RuntimeTagTeam(team) && tag_team_controllers[team]==view)return int(team);
    return -1;
}

inline int TagPadOwner(int player,bool record_source){
    return record_source?TrainingDummyTagTeam():RuntimeTagTeamForController(player);
}
inline bool TagPadRecords(int player){
    return TrainingTagBattle() && dummy_tape.Mode()==TapeMode::Recording &&
        player==(TrainingTapeControlled()?1:TrainingPrimaryDevice());
}
inline bool TagPadOpen(int team){
    return team>=0 && tag_ready && RuntimeTagTeam(size_t(team)) && TagBattleInputOpen();
}
inline bool OwnsBattleTagPad(int player){
    if(unsigned(player)>=2 || !tag_players.load(std::memory_order_relaxed))return false;
    std::lock_guard lock(gate);
    return TagPadOpen(TagPadOwner(player,TagPadRecords(player)));
}
inline uint32_t RouteTagPad(int player,uint32_t buttons){
    if(JStarsNetworkInput::enabled)return buttons; // Encode before native synchronization, not here.
    if(player<0 || player>=2 || !tag_players.load(std::memory_order_relaxed))return buttons;
    const auto profile=JStarsBattleControls::Get(player);
    const auto tag_buttons=JStarsBattleButtons::TagDirections(buttons,profile,false);
    const bool down=tag_buttons!=0;
    if(!down && !tag_pad_down[player].load(std::memory_order_relaxed))return buttons;
    std::lock_guard lock(gate);
    const bool training=TrainingTagBattle();
    const int count=training?2:tag_players.load(std::memory_order_relaxed);
    if(player>=count)return buttons;
    tag_pad_down[player].store(down,std::memory_order_relaxed);
    const auto direction=tag_pad_edges[player].Read(tag_buttons);
    if(!down)return buttons;
    const bool record_cpu=TrainingTapeControlled();
    const bool record_source=TagPadRecords(player);
    const int team=TagPadOwner(player,record_source);
    const bool open=TagPadOpen(team);
    const bool stepping=direction==JStarsTag::Direction::Right &&
        profile.buttons[11]==0x20 &&
        JStarsLatency::training_step_owns_dpad_right.load(std::memory_order_relaxed);
    if(direction && open && !stepping && !(team==TrainingDummyTagTeam() && dummy_tape.Mode()==TapeMode::Playing)){
        if(record_source)dummy_tape.TakeTag(int(*direction));
        if(!record_source || record_cpu)tag_pending_directions[team]=direction;
    }
    // Menus still see raw PlayStation symbols. The battle producer suppresses
    // native D-pad communications with this same ownership predicate.
    return buttons;
}

inline std::array<int,4> TeamFighters(int team){
    using Team=const void*(__attribute__((sysv_abi))*)(int);
    using Slots=void(__attribute__((sysv_abi))*)(const void*,int*);
    using Resolve=int(__attribute__((sysv_abi))*)(int,int);
    std::array<int,4> fighters{-1,-1,-1,-1};
    const auto* entry=Function<Team>(0x3cc50)(team);
    if(!entry)return fighters;
    std::array<int,4> slots{};
    Function<Slots>(0x8b810)(entry,slots.data());
    for(size_t i=0;i<slots.size();++i)
        if(slots[i]>=0 && slots[i]<6)fighters[i]=Function<Resolve>(0x3b740)(slots[i],0);
    return fighters;
}

inline std::array<int,4> TrainingFighters(int team){
    const int native_team=TrainingTagBattle()?(team==0?TrainingPlayerTeam():1-TrainingPlayerTeam()):team;
    if(tag_ready && TrainingTagBattle() && RuntimeTagTeam(native_team)){
        const auto& roster=(*tag_roster)[native_team];
        return {roster.fighters[tag_teams[native_team].tag.Leader()],-1,roster.assist,-1};
    }
    auto fighters=TeamFighters(native_team);
    const int primary=team==0?player_fighter:training_opponent_primary;
    if(training_roles_token==token && fighters[1]>=0 && fighters[1]==primary)std::swap(fighters[0],fighters[1]);
    return fighters;
}
inline uintptr_t TagFighterComponent(int actor,int type,uintptr_t vtable);
inline bool TrainingOwnsCpuInput(int id){
    if(!enabled || session.phase()!=Phase::Battle || cpu_roster_token!=token || !session.Owns(token))return false;
    const int slot=TrainingCpuSlot(id);
    return slot>=0 && ((controlled_cpus.load()&(1u<<slot)) || DummyBehaviorUsesDrill(cpu_behaviors[slot]) ||
        (id==TrainingTapeActor() && dummy_tape.Mode()!=TapeMode::Idle));
}
inline bool TrainingAutomaticDefense(int id,DummyBehavior behavior){
    const int slot=TrainingCpuSlot(id);
    return enabled && session.phase()==Phase::Battle && session.Owns(token) && cpu_roster_token==token &&
        slot>=0 && cpu_behaviors[slot]==behavior && !(controlled_cpus.load()&(1u<<slot)) &&
        (id!=TrainingTapeActor() || dummy_tape.Mode()==TapeMode::Idle) && cpu_activity[slot].drill.phase==DummyDrill::Phase::Ready;
}
inline bool TrainingAutomaticEffort(int id){return TrainingAutomaticDefense(id,DummyBehavior::EffortCounter);}
inline bool TrainingAutomaticBurst(int id){return TrainingAutomaticDefense(id,DummyBehavior::StaminaBurst);}
inline void TrainingDefenseUsed(int id){
    const int slot=TrainingCpuSlot(id);if(slot<0)return;
    auto& drill=cpu_activity[slot].drill;
    drill.phase=DummyDrill::Phase::Playing;drill.ticks=0;
    JStarsLatency::Record("training_defense_started",id,int(cpu_behaviors[slot]),0);
}
inline bool NativeCpuTagPair(size_t team,int outgoing,int incoming){
    if(JStarsGalleryReplay::timeline.Playing())
        if(const auto replay=JStarsGalleryReplay::timeline.PlaybackSettings())
            return RuntimeTagTeam(team) && outgoing!=incoming && (replay->local_tag_cpu_mask&(1u<<team));
    return RuntimeTagTeam(team) && outgoing!=incoming &&
        TrainingInputRole(outgoing).route==3 && TrainingInputRole(incoming).route==3;
}

inline uint32_t TagSidestepDirection(int actor){
    if(actor<0)return 0;
    for(const auto& pair:tag_step_pairs){
        const uint32_t steps=pair.load(std::memory_order_relaxed);
        if(actor+1==int(steps&0xffff))return 2u;
        if(actor+1==int(steps>>16))return 1u;
    }
    return 0;
}

template<class T>
inline bool ReadTagEntry(const std::atomic<T>* entries,T key,std::array<float,4>& facing,float* travel=nullptr){
    for(size_t team=0;team<tag_teams.size();++team){
        if(entries[team].load(std::memory_order_relaxed)!=key)continue;
        std::lock_guard lock(gate);
        if(entries[team].load(std::memory_order_relaxed)!=key)return false;
        const auto& state=tag_teams[team];
        facing=travel?state.entry_direction:state.entry_facing;
        if(travel){
            *travel=0.f;
            if(state.entry_travel>0.f){
                const auto transform=tag_entry_transform[team].load(std::memory_order_relaxed);
                if(transform && Readable(transform+0x90,sizeof(state.entry_origin))){
                    std::array<float,4> pose;
                    std::memcpy(pose.data(),reinterpret_cast<const void*>(transform+0x90),sizeof(pose));
                    const float progress=(pose[0]-state.entry_origin[0])*facing[0]+
                                         (pose[2]-state.entry_origin[2])*facing[2];
                    if(std::isfinite(progress))*travel=state.entry_travel-std::clamp(progress,0.f,state.entry_travel);
                }
            }
        }
        return true;
    }
    return false;
}

inline bool ReadTagEntryFacing(uintptr_t transform,std::array<float,4>& facing){
    return transform && ReadTagEntry(tag_entry_transform.data(),transform,facing);
}
inline bool ReadTagEntryDirection(int actor,std::array<float,4>& facing,float& travel){
    if(actor<0)return false;
    for(const auto& held:tag_stationary_exit)if(held.load(std::memory_order_relaxed)==actor){
        facing={};
        travel=0.f;
        return true;
    }
    return ReadTagEntry(tag_entry_actor,actor,facing,&travel);
}

inline void ClearTagEntryMotion(size_t team){
    tag_entry_actor[team].store(-1,std::memory_order_relaxed);
    tag_entry_transform[team].store(0,std::memory_order_relaxed);
}

inline FighterSample SampleFighter(int id){
    if(id<0)return {};
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(int);
    const auto component=Function<Lookup>(0x3bce0)(id);
    std::array<uintptr_t,6> controller;
    if(!ReadBattleField(component,0,controller) || controller[0]!=base+0x7b13c0)return {};
    std::array<int,0x15c/sizeof(int)> actor;
    if(!ReadBattleField(controller[5],0,actor) || actor[8/sizeof(int)]!=id)return {};
    return {actor[0xb4/sizeof(int)],actor[0x158/sizeof(int)]};
}

inline bool SeiyaTagLocked(int id,FighterSample sample){
    if(id<0)return false;
    const auto model=TagFighterComponent(id,3,0x7b1340);
    return (sample.action==90 || (model && Read<int>(model+0x594)==90)) &&
        Function<int(__attribute__((sysv_abi))*)(int)>(0x3cd40)(id)==24;
}

inline bool FriezaFinishingBeam(int id,FighterSample sample){
    return sample.action==89 && (sample.animation==315 || sample.animation==316 ||
        (sample.animation>=330 && sample.animation<=332)) &&
        Function<int(__attribute__((sysv_abi))*)(int)>(0x3cd40)(id)==8;
}
inline void AdvanceTrainingCpuActivities(){
    for(size_t slot=0;slot<3;++slot){
        auto& state=cpu_activity[slot];state.pulse=false;
        const int actor=controllable_cpu_ids[slot];const auto behavior=cpu_behaviors[slot];
        if(actor<0 || (controlled_cpus.load()&(1u<<slot)) ||
           (actor==TrainingTapeActor() && dummy_tape.Mode()!=TapeMode::Idle)){
            state.mash={};continue;
        }
        if(DummyBehaviorRecovers(behavior)){
            // Alternate press and release once per admitted simulation tick.
            // Multiple native reads of this actor in one tick share the pulse.
            const auto sample=SampleFighter(actor);
            state.mash.Advance(actor,TrainingRecoveryHitstun(sample.action));
            continue;
        }
        state.mash={};
        if(!DummyBehaviorUsesDrill(behavior))continue;
        const auto s=SampleFighter(actor);
        const bool ready=ClassifyFighterState(s.action,s.animation)==FighterState::Ready;
        const bool attack=behavior==DummyBehavior::Weak || behavior==DummyBehavior::Strong || behavior==DummyBehavior::Area;
        state.pulse=state.drill.Advance(ready,dummy_hz,attack&&ready,attack?3:2);
    }
}

template<size_t Size>
inline uintptr_t ReadTagComponent(uintptr_t image,int actor,int type,uintptr_t vtable,
                                   std::array<std::byte,Size>& snapshot){
    static_assert(Size>=0x18);
    using GetComponent=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    uintptr_t entities{};
    uint32_t capacity{};
    if(actor<0 || !ReadBattleField(image,0x7e5bb8,entities) ||
       !ReadBattleField(entities,0x98,capacity) || static_cast<uint32_t>(actor)>=(capacity>>1))return 0;
    const auto component=JStarsGuest::Cast<GetComponent>(image+0x8b0e0)(entities,actor,type);
    if(!ReadBattleField(component,0,snapshot))return 0;
    uintptr_t table{},owner{};
    std::memcpy(&table,snapshot.data(),sizeof(table));
    if(table!=image+vtable)return 0;
    std::memcpy(&owner,snapshot.data()+0x10,sizeof(owner));
    std::array<uint32_t,3> owner_header;
    return ReadBattleField(owner,0,owner_header) && owner_header[2]==static_cast<uint32_t>(actor)
        ? component : 0;
}
inline uintptr_t TagFighterComponent(uintptr_t image,int actor,int type,uintptr_t vtable){
    std::array<std::byte,0x18> header;
    return ReadTagComponent(image,actor,type,vtable,header);
}
inline uintptr_t TagFighterComponent(int actor,int type,uintptr_t vtable){
    return TagFighterComponent(base,actor,type,vtable);
}

inline void PublishTagActors(int red,int red_reserve,int blue,int blue_reserve){
    using Resolve=int(__attribute__((sysv_abi))*)(int,int);
    uint64_t hidden_slots=0;
    for(int slot=0;slot<4;++slot){
        const int actor=Function<Resolve>(0x3b740)(slot,0);
        if(actor>=0 && (actor==red_reserve || actor==blue_reserve))hidden_slots|=uint64_t{1}<<slot;
    }
    // Mixed Training and campaign matches can retain an extra on-field fighter.
    // Publish its identity in the unused top twelve bits of the same atomic
    // snapshot, so target handoffs need no extra registry queries or locks.
    int native_partner=-1;
    if((TrainingTagBattle() || tag_player_only) && (red_reserve>=0)!=(blue_reserve>=0))
        native_partner=TeamFighters(red_reserve>=0?1:0)[1];
    const auto pack=[](int actor){return actor>=0 && actor<4095?uint64_t(actor+1):0;};
    tag_active_pair.store(pack(red)|(pack(red_reserve)<<12)|(pack(blue)<<24)|
                          (pack(blue_reserve)<<36)|(hidden_slots<<48)|(pack(native_partner)<<52),std::memory_order_relaxed);
}

// Native 4e1f0 moves both actors directly after the world collision queries.
inline bool TagHiddenTrap(int actor){
    return actor>=0 && (tag_hidden_trap[0].load(std::memory_order_relaxed)==actor ||
        tag_hidden_trap[1].load(std::memory_order_relaxed)==actor);
}

inline bool TagReserveSeat(int actor){
    if(actor<0 || actor>=24)return false;
    const auto pair=tag_active_pair.load(std::memory_order_relaxed);
    return actor+1==int((pair>>12)&0xfff) || actor+1==int((pair>>36)&0xfff);
}

inline bool SkipTagBodyPush(uintptr_t first,uintptr_t second){
    const int red=tag_no_push[0].load(std::memory_order_relaxed);
    const int blue=tag_no_push[1].load(std::memory_order_relaxed);
    if(red<0 && blue<0 && tag_hidden_trap[0].load(std::memory_order_relaxed)<0 &&
       tag_hidden_trap[1].load(std::memory_order_relaxed)<0)return false;
    for(const auto record:{first,second}){
        const auto transform=TagNativeField<uintptr_t>(record+8);
        if(!transform)continue;
        const auto node=TagNativeField<uintptr_t>(transform+0x10);
        if(!node)continue;
        const int actor=TagNativeField<int>(node+8);
        if(actor>=0 && (actor==red || actor==blue || TagHiddenTrap(actor)))return true;
    }
    return false;
}

inline void __attribute__((sysv_abi)) TagBodyPush(uintptr_t world,uintptr_t first,uintptr_t second,
                                                  const void* first_shape,const void* second_shape){
    if(SkipTagBodyPush(first,second))return;
    using Push=void(__attribute__((sysv_abi))*)(uintptr_t,uintptr_t,uintptr_t,const void*,const void*);
    JStarsGuest::Cast<Push>(tag_body_push_hook.Original())(world,first,second,first_shape,second_shape);
}

inline uintptr_t TagTargetRecord(uintptr_t component){
    const auto head=TagNativeField<uintptr_t>(component+0x1f8);
    return head?TagNativeField<uintptr_t>(head+0x10):0;
}

inline bool TagRegisteredActor(int actor){
    const auto registry=TagNativeField<uintptr_t>(base+0x7e5bb8);
    return registry && static_cast<uint32_t>(actor)<(TagNativeField<uint32_t>(registry+0x98)>>1);
}

inline int ResolveTagTarget(uintptr_t component,int candidate){
    const auto actors=tag_active_pair.load(std::memory_order_relaxed);
    if(!actors || candidate<0)return candidate;
    const auto node=TagNativeField<uintptr_t>(component+0x10);
    int owner=node?TagNativeField<int>(node+8):-1;
    const auto id=[&](int shift){return int((actors>>shift)&0xfff)-1;};
    if(owner>=0 && owner==id(52))owner=id(id(12)>=0?24:0);
    const int target=JStarsTag::ResolveBattleTarget(owner,candidate,id(0),id(12),id(24),id(36));
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(int);
    return TagRegisteredActor(target) && Function<Lookup>(0x3b710)(target)?target:-1;
}

template<bool ActiveOnly>
inline int __attribute__((sysv_abi)) TagTarget(uintptr_t component){
    const auto record=TagTargetRecord(component);
    if(!record || (ActiveOnly && !TagNativeField<int>(record+0x10)))return -1;
    return ResolveTagTarget(component,TagNativeField<int>(record));
}

inline int __attribute__((sysv_abi)) TagLockFlag(uintptr_t component){
    const int locked=TagNativeField<int>(component+0x28);
    if(!locked || !tag_players.load(std::memory_order_relaxed))return locked;
    const auto site=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
    if(site!=0x48c79 && site!=0x479e8 && site!=0x4a9fc && site!=0x4ac40)return locked;
    // The native lock flag is independent of the target record. A record can
    // disappear when targeting prunes a benched fighter. The native setter
    // and pruning routine still see the raw flag to complete their cleanup.
    const int target=TagTarget<false>(component);
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(int);
    return TagRegisteredActor(target) && Function<Lookup>(0x3b710)(target)?locked:0;
}

inline void __attribute__((sysv_abi)) TagOverheadMarker(void* manager,int index,const void* snapshot,int view){
    using Submit=void(__attribute__((sysv_abi))*)(void*,int,const void*,int);
    const auto original=JStarsGuest::Cast<Submit>(tag_marker_hook.Original());
    const auto address=reinterpret_cast<uintptr_t>(snapshot);
    const auto hidden_slots=tag_active_pair.load(std::memory_order_relaxed)>>48;
    if(address && hidden_slots){
        const int slot=TagNativeField<int>(address+0x48);
        if(slot>=0 && slot<4 && (hidden_slots&(1u<<slot))){
            alignas(16) std::array<std::byte,0x60> hidden;
            std::memcpy(hidden.data(),snapshot,hidden.size());
            constexpr int invisible=0;
            std::memcpy(hidden.data()+0x38,&invisible,sizeof(invisible));
            original(manager,index,hidden.data(),view);
            return;
        }
    }
    original(manager,index,snapshot,view);
}

inline void __attribute__((sysv_abi)) TagPlayerPanel(void* manager,const void* snapshot,int view){
    using Submit=void(__attribute__((sysv_abi))*)(void*,const void*,int);
    const int expected=view>=0 && view<2 && tag_expected_panel[view].load(std::memory_order_relaxed)>=0
        ? tag_expected_panel[view].exchange(-1,std::memory_order_relaxed) : -1;
    if(expected>=0){
        const auto address=reinterpret_cast<uintptr_t>(snapshot);
        const int slot=Readable(address,0x90)?Read<int>(address+0x74):-1;
        std::printf("JSTARS_TAG player-panel player=%d slot=%d expected=%d stamina=%.0f\n",
                    view+1,slot,expected,double(Read<float>(address+0x2c)));
        std::fflush(stdout);
    }
    if(view>=0 && view<2 && snapshot && tag_active_pair.load(std::memory_order_relaxed)){
        const auto when=JStarsLatency::Stamp();
        static thread_local std::array<unsigned,2> meter_samples{};
        if(when && (++meter_samples[view]%6)==0){
            const auto slot=Read<int>(reinterpret_cast<uintptr_t>(snapshot)+0x74);
            using Resolve=int(__attribute__((sysv_abi))*)(int,int);
            if(slot>=0 && slot<4){
                const int actor=Function<Resolve>(0x3b740)(slot,0);
                const auto fighter=TagFighterComponent(actor,6,0x7b1620);
                if(fighter){
                    JStarsLatency::Record("tag_native_stamina",actor,Read<int>(fighter+0xb8),
                                          Read<int>(fighter+0xbc),when);
                    JStarsLatency::Record("tag_native_health",actor,Read<int>(fighter+0xac),
                                          Read<int>(fighter+0xb4),when);
                    JStarsLatency::Record("tag_native_break",actor,
                                          bool(Read<uint8_t>(fighter+0x80)&0x40),view,when);
                }
            }
        }
    }
    JStarsGuest::Cast<Submit>(tag_player_panel_hook.Original())(manager,snapshot,view);
}

inline constexpr uint32_t NativeUiName(std::string_view name){
    uint32_t hash=1;for(unsigned char c:name)hash=(hash+c)*137;return hash;
}
inline constexpr float CooldownPortraitBrightness(float fraction){return fraction<.5f?.5f:fraction<1.f?.9f:1.f;}
inline void RestoreTagCooldownDecorations(void* object){
    const auto widget=reinterpret_cast<uintptr_t>(object);
    const int view=Read<int>(widget+0x78);
    if(view<0 || view>=2)return;
    auto& saved=tag_cooldown_hud[view];
    if(saved.context!=Read<uintptr_t>(widget+0x30))return;
    if(saved.portrait && Writable(saved.portrait+0x20,0x30)){
        auto flags=Read<uint8_t>(saved.portrait+0x20);
        flags=(flags&~0x10)|(saved.portrait_flags&0x10);
        std::memcpy(reinterpret_cast<void*>(saved.portrait+0x20),&flags,1);
        std::memcpy(reinterpret_cast<void*>(saved.portrait+0x40),saved.portrait_color.data(),16);
    }
    if(saved.cross_borrowed && Writable(saved.cross+0x20,0x100)){
        auto flags=Read<uint8_t>(saved.cross+0x20);
        flags=(flags&~2)|(saved.cross_flags&2);
        std::memcpy(reinterpret_cast<void*>(saved.cross+0x20),&flags,1);
        std::memcpy(reinterpret_cast<void*>(saved.cross+0x30),saved.cross_offset.data(),8);
        // Borrowed only when the game's own support seal was hidden.
        using Visible=void(__attribute__((sysv_abi))*)(uintptr_t,int);
        Function<Visible>(0x200680)(saved.cross,0);
    }
}
inline void UpdateTagCooldownHud(void* object){
    const auto widget=reinterpret_cast<uintptr_t>(object);
    if(Read<uintptr_t>(widget)!=base+0x7ba8a0)return;
    const int view=Read<int>(widget+0x78);
    if(view<0 || view>=2)return;
    tag_cooldown_hud[view]={};
    const int team=RuntimeTagTeamForView(view);
    if(!tag_ready || !tag_roster || team<0 || Read<int>(widget+0x140)==0)return;
    const auto context=Read<uintptr_t>(widget+0x30);
    if(!context)return;
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using SetPosition=void(__attribute__((sysv_abi))*)(uintptr_t,float,float);
    using Visible=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    using Vector=void(__attribute__((sysv_abi))*)(uintptr_t,float*);
    using Config=uintptr_t(__attribute__((sysv_abi))*)();
    // These are the same partner masks used by be1d0. Their fill travels
    // vertically by 24 solo canvas units, or 19 in the other native layouts.
    // The Dual Window import has half-size artwork in the split canvas.
    const auto config=Function<Config>(0x17220)();
    const bool split=Read<int>(config+0x18)!=0;
    float travel=split || Read<int>(widget+0x140)!=1?19.f:24.f;
    if(split && JStarsDualView::native_hud_active.load(std::memory_order_relaxed))travel*=.5f;
    const float fraction=tag_teams[team].tag.CooldownFraction();
    const float offset=(1.f-fraction)*travel;
    uintptr_t fill=0;
    for(const size_t names:{size_t{0x7e66c0},size_t{0x7e66cc}}){
        const auto resource=Function<Lookup>(0x1fc070)(context,Read<int>(base+names+4));
        if(resource){
            Function<SetPosition>(0x2006a0)(resource,0,offset);
            if(!fill)fill=resource;
        }
    }
    // No delayed white HP-loss trail belongs to this cooldown display. Keep
    // every snapshot/health value intact, including native KO predicates.
    const auto loss=Function<Lookup>(0x1fc070)(context,Read<int>(base+0x7e67b8+4));
    if(loss)Function<Visible>(0x200680)(loss,0);
    const auto warning=Function<Lookup>(0x1fc070)(context,NativeUiName("p_hp_alert_001"));
    if(warning)Function<Visible>(0x200680)(warning,0);
    if(fill){
        float position[2]{},scale[2]{},color[4]{};
        Function<Vector>(0x200930)(fill,position);
        Function<Vector>(0x2009c0)(fill,scale);
        Function<Vector>(0x200a50)(fill,color);
        const float height=std::abs(scale[1]);
        if(std::isfinite(position[0]) && std::isfinite(position[1]) && std::isfinite(color[3]) && height>0 && height<=4)
            tag_cooldown_hud[view]={context,position[0]-3*std::abs(scale[0]),
                position[1]-offset+travel*.5f-3*height,.55f*height,
                0x00ffffff|(uint32_t(std::clamp(color[3],0.f,1.f)*255.f)<<24)};
    }
    auto& saved=tag_cooldown_hud[view];saved.context=context;
    const auto portrait=Function<Lookup>(0x1fc070)(context,NativeUiName("p_battle_chara_ico_001"));
    if(portrait && Writable(portrait+0x20,0x30)){
        saved.portrait=portrait;saved.portrait_flags=Read<uint8_t>(portrait+0x20);
        saved.portrait_color=Read<std::array<float,4>>(portrait+0x40);
        const auto tint=(saved.portrait_flags&0x10)?saved.portrait_color:std::array<float,4>{1,1,1,1};
        const float brightness=CooldownPortraitBrightness(fraction);
        using Color=void(__attribute__((sysv_abi))*)(uintptr_t,float,float,float,float);
        if(brightness<1.f)Function<Color>(0x2007c0)(portrait,tint[0]*brightness,tint[1]*brightness,tint[2]*brightness,tint[3]);
        const auto cross=Function<Lookup>(0x1fc070)(context,NativeUiName("p_chitoge_batu"));
        // Reuse the title's blue X artwork. An active native support seal owns
        // that element first; never move or hide an actual sealed-support cue.
        if(fraction<.5f && cross && Writable(cross+0x20,0x100) && !(Read<unsigned>(cross+0x11c)&1u)){
            saved.cross=cross;saved.cross_flags=Read<uint8_t>(cross+0x20);
            saved.cross_offset=Read<std::array<float,2>>(cross+0x30);saved.cross_borrowed=true;
            float p[2]{},c[2]{};
            Function<Vector>(0x200930)(portrait,p);Function<Vector>(0x200930)(cross,c);
            Function<SetPosition>(0x2006a0)(cross,p[0]-c[0]+((saved.cross_flags&2)?saved.cross_offset[0]:0.f),
                p[1]-c[1]+((saved.cross_flags&2)?saved.cross_offset[1]:0.f));
            Function<Visible>(0x200680)(cross,1);
        }
    }
}
inline void __attribute__((sysv_abi)) TagCooldownHudUpdate(void* object){
    std::lock_guard lock(gate);
    RestoreTagCooldownDecorations(object);
    JStarsGuest::Cast<Unary>(tag_cooldown_hud_hook.Original())(object);
    UpdateTagCooldownHud(object);
}

struct TagOwnershipSnapshot {
    JStarsTag::LocalOwnership state;
    std::array<uintptr_t,2> controllers{};
    std::array<uintptr_t,2> camera_components{};
    uintptr_t reserve_camera=0;
    uintptr_t local_slot=0;
    int local_player=-1;
};

inline std::optional<TagOwnershipSnapshot> ReadTagOwnership(size_t team,int outgoing,int incoming,
                                                            const char** stage=nullptr){
    using GetManager=uintptr_t(__attribute__((sysv_abi))*)();
    using GetCamera=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using GetLocalSlots=void(__attribute__((sysv_abi))*)(int*,int*);
    using ResolveActor=int(__attribute__((sysv_abi))*)(int,int);
    TagOwnershipSnapshot snapshot{};
    const bool gallery_playback=JStarsGalleryReplay::timeline.Playing();
    const bool network=JStarsGalleryReplayInput::SimulatedOnline();
    const std::array actors{outgoing,incoming};
    for(size_t i=0;i<actors.size();++i){
        if(stage)*stage=i==0?"leader-controller":"reserve-controller";
        const auto controller=TagFighterComponent(actors[i],1,0x7b1e20);
        const auto input=controller+0x200;
        if(!Readable(controller,0x21c) || Read<int>(input+0xc)!=actors[i])return {};
        JStarsTag::InputBinding binding{
            Read<int>(input+8),Read<int>(input+0x10),Read<int>(input+0x14)};
        if(gallery_playback){
            if(binding.route!=4)return {};
            const auto captured=JStarsGalleryReplay::timeline.TagRoleFor(GalleryActorKey(actors[i]));
            if(!captured)return {};
            binding={captured->device,captured->source,captured->route};
        }else if(binding.device!=Read<int>(controller+0x28) || binding.route!=Read<int>(controller+0x2c)){
            return {};
        }
        if(binding.source<0 || binding.source>=4 || (!network &&
           Function<ResolveActor>(0x3b740)(binding.source,0)!=actors[i]))return {};
        snapshot.controllers[i]=controller;
        snapshot.state.actors[i]={actors[i],binding,Read<int>(input+0x18)};
        if(network){
            const auto fighter=TagFighterComponent(actors[i],6,0x7b1620);
            if(!fighter)return {};
            snapshot.state.actors[i].roster_slot=Read<int>(fighter+0x2c);
        }
    }

    if(stage)*stage="local-match-config";
    const auto config=Function<GetManager>(0x17220)();
    const bool training=TrainingTagBattle();
    if(!Readable(config,0x1c))return {};
    if(!network && Read<int>(config+4)==2)return {};
    if(network && snapshot.state.actors[0].input.route!=2)return {};
    const int players=training?Read<int>(config+0x18)+1:tag_players.load(std::memory_order_relaxed);
    const int local_player=training?snapshot.state.actors[0].input.device:int(team);
    if(!network && (players<1 || players>2 || local_player<0 || local_player>=players ||
       Read<int>(config+0x18)!=players-1 || snapshot.state.actors[0].input.route!=1))return {};
    std::array<int,2> local_slots{-1,-1};
    if(stage)*stage="local-roster";
    Function<GetLocalSlots>(0x3c370)(&local_slots[0],&local_slots[1]);
    if(network){
        const int roster_slot=snapshot.state.actors[0].roster_slot;
        snapshot.state.player_roster_slot=roster_slot;
        for(int device=0;!gallery_playback && device<2;++device)if(local_slots[device]==roster_slot){
            snapshot.local_player=device;snapshot.local_slot=config+0x48158;break;
        }
    }
    if(!network){snapshot.local_player=local_player;snapshot.local_slot=config+0x48150+local_player*sizeof(int);}
    const bool local_view=JStarsTag::MoveViewport(network,snapshot.local_player);
    if(local_view){
        const int slot=local_slots[snapshot.local_player],other=local_slots[1-snapshot.local_player];
        if(slot<0 || (!network && ((players==1 && other!=-1) || (players==2 && (other<0 || other==slot)) ||
           other==snapshot.state.actors[1].input.source)) || Read<int>(snapshot.local_slot)!=slot)return {};
        snapshot.state.player_roster_slot=slot;
    }

    const auto without_view=[&]()->std::optional<TagOwnershipSnapshot>{
        if(!gallery_playback)return {};
        snapshot.camera_components={};
        snapshot.reserve_camera=0;
        return snapshot;
    };
    if(stage)*stage="follow-camera";
    for(size_t i=0;i<actors.size();++i){
        snapshot.camera_components[i]=TagFighterComponent(actors[i],5,0x7b26d0);
        if(!Readable(snapshot.camera_components[i],0x38))return without_view();
    }
    const auto scene=Function<GetManager>(0xd7a00)();
    const auto manager=Read<uintptr_t>(scene+0x20);
    const auto views=Read<uintptr_t>(scene+0x28);
    if(!Readable(Read<uintptr_t>(manager+8),0x24) ||
       (local_view && !Readable(Read<uintptr_t>(views+8),0x24)))return without_view();
    const auto [local_component,reserve_component]=snapshot.camera_components;
    const int local_view_id=Read<int>(local_component+0x28);
    const int reserve_view_id=Read<int>(reserve_component+0x28);
    if(local_view && (local_view_id<0 || reserve_view_id<0 || local_view_id==reserve_view_id ||
       !Function<GetCamera>(0x2871b0)(views,local_view_id) || !Function<GetCamera>(0x2871b0)(views,reserve_view_id)))
        return without_view();
    const int follow_id=Read<int>(local_component+0x34);
    const int reserve_follow_id=Read<int>(reserve_component+0x34);
    if(follow_id<=0 || follow_id==reserve_follow_id)return without_view();
    const auto camera=Function<GetCamera>(0x2682b0)(manager,follow_id);
    if(!Readable(camera,0xf8) || Read<uintptr_t>(camera)!=base+0x7b11b0)return without_view();
    // CPU fighters may have a viewport but no follow camera.
    if(reserve_follow_id>0){
        snapshot.reserve_camera=Function<GetCamera>(0x2682b0)(manager,reserve_follow_id);
        if(!Readable(snapshot.reserve_camera,0xf8) || Read<uintptr_t>(snapshot.reserve_camera)!=base+0x7b11b0 ||
           Read<int>(snapshot.reserve_camera+0xf4)!=incoming)return without_view();
    }
    const int camera_actor=Read<int>(camera+0xf4);
    if(gallery_playback && camera_actor!=outgoing)return without_view();
    snapshot.state.camera=camera;
    snapshot.state.camera_actor=camera_actor;
    snapshot.state.camera_active=Read<int>(camera+0xc4)==1 || gallery_playback;
    if(stage)*stage="ownership-plan";
    return snapshot;
}

// A CPU-only side has no controller handoff. It can still own the view,
// for example when the native Player 1 seat is assigned to the CPU.
struct CpuTagCamera {
    std::array<uintptr_t,2> components{};
    uintptr_t follow{},reserve{};
    int manual{};
};
inline std::optional<CpuTagCamera> ReadCpuTagCamera(int outgoing,int incoming){
    using Scene=uintptr_t(__attribute__((sysv_abi))*)();
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using Slots=void(__attribute__((sysv_abi))*)(int*,int*);
    using Actor=int(__attribute__((sysv_abi))*)(int,int);
    CpuTagCamera camera;
    camera.components={TagFighterComponent(outgoing,5,0x7b26d0),TagFighterComponent(incoming,5,0x7b26d0)};
    const auto [old_component,new_component]=camera.components;
    if(!Writable(old_component+0x28,0x10) || !Writable(new_component+0x28,0x10))return {};
    const int view_id=Read<int>(old_component+0x28),follow_id=Read<int>(old_component+0x34);
    const int new_view=Read<int>(new_component+0x28),new_follow=Read<int>(new_component+0x34);
    if(view_id<0 || follow_id<=0 || view_id==new_view || follow_id==new_follow)return {};
    const auto scene=Function<Scene>(0xd7a00)();
    const auto cameras=Read<uintptr_t>(scene+0x20),views=Read<uintptr_t>(scene+0x28);
    if(!Readable(Read<uintptr_t>(cameras+8),0x24) || !Readable(Read<uintptr_t>(views+8),0x24))return {};
    const auto view=Function<Lookup>(0x2871b0)(views,view_id);
    camera.follow=Function<Lookup>(0x2682b0)(cameras,follow_id);
    if(!Readable(view,0x94) || !Writable(camera.follow,0x3a0) ||
       Read<uintptr_t>(camera.follow)!=base+0x7b11b0 || Read<int>(camera.follow+0xf4)!=outgoing)return {};
    std::array<int,2> slots{-1,-1};
    Function<Slots>(0x3c370)(&slots[0],&slots[1]);
    const bool local_seat=std::ranges::any_of(slots,[&](int slot){
        if(slot<0 || slot>=6)return false;
        const int actor=Function<Actor>(0x3b740)(slot,0);
        return actor==outgoing || actor==incoming;
    });
    if(!JStarsTag::OwnsCpuFollowView(local_seat,Read<int>(camera.follow+0xc4)==1,Read<int>(view+0x90),follow_id))return {};
    if(new_follow>0){
        camera.reserve=Function<Lookup>(0x2682b0)(cameras,new_follow);
        if(!Writable(camera.reserve,0x3a0) || Read<uintptr_t>(camera.reserve)!=base+0x7b11b0 ||
           Read<int>(camera.reserve+0xf4)!=incoming)return {};
    }
    camera.manual=Read<int>(camera.follow+0x34c);
    return camera;
}

inline void TransferTagFollowCamera(const std::array<uintptr_t,2>& components,uintptr_t follow,uintptr_t reserve,
                                    int outgoing,int incoming,bool move_view,bool network,std::optional<int> cpu_mode={}){
    using SetRoute=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    using BindCamera=void(__attribute__((sysv_abi))*)(uintptr_t,const int*);
    const auto [first,second]=components;
    // Other camera handles remain with the original fighter for teardown.
    const auto swap_route=[&](uintptr_t offset){
        const int a=Read<int>(first+offset),b=Read<int>(second+offset);
        std::memcpy(reinterpret_cast<void*>(first+offset),&b,sizeof(b));
        std::memcpy(reinterpret_cast<void*>(second+offset),&a,sizeof(a));
    };
    if(move_view)swap_route(0x28);
    swap_route(0x34);
    if(reserve){
        Function<BindCamera>(0x46260)(reserve,&outgoing);
        if(!network && move_view)Function<SetRoute>(0x266a30)(reserve,0);
    }
    Function<BindCamera>(0x46260)(follow,&incoming);
    if(network){
        // Both peers need the world follow vector. Only the local peer moves
        // the viewport that presents it.
        JStarsTag::ApplyNetworkFollowHandoff(follow,reserve,
            [&](uintptr_t value,int active){Function<SetRoute>(0x266a30)(value,active);},
            [&](uintptr_t value,int manual){std::memcpy(reinterpret_cast<void*>(value+0x34c),&manual,sizeof(manual));});
    }
    if(move_view)Function<SetRoute>(0x7a140)(second,2);
    if(cpu_mode)std::memcpy(reinterpret_cast<void*>(follow+0x34c),&*cpu_mode,sizeof(int));
}

// The active view stays on screen while its native owner and follow target change.
inline bool CommitTagOwnership(size_t team,const JStarsTag::OwnershipHandoff& plan){
    using BindInput=void(__attribute__((sysv_abi))*)(uintptr_t,int,int,int,int);
    using SetRoute=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    if(!TagBattleInputOpen())return false;
    const auto live=ReadTagOwnership(team,plan.before.actors[0].actor,plan.before.actors[1].actor);
    const bool gallery_playback=JStarsGalleryReplay::timeline.Playing();
    const bool network=JStarsGalleryReplayInput::SimulatedOnline();
    if(!live || (live->local_slot && !Writable(live->local_slot,sizeof(int))))return false;
    for(const auto controller:live->controllers)
        if(!Writable(controller+0x28,8) || !Writable(controller+0x200,0x380))return false;
    for(const auto component:live->camera_components)
        if(component && !Writable(component+0x28,0x10))return false;
    if((live->state.camera && !Writable(live->state.camera,0x3a0)) || (live->reserve_camera && !Writable(live->reserve_camera,0x3a0)))
        return false;
    return JStarsTag::ApplyLocalOwnershipHandoff(plan,live->state,
        [&](int roster_slot){if(live->local_slot)std::memcpy(reinterpret_cast<void*>(live->local_slot),&roster_slot,sizeof(int));},
        [&](size_t i,const JStarsTag::LocalActorControl& control){
            const auto controller=live->controllers[i];
            if(gallery_playback){
                // Keep the native Gallery controller transport and recorded
                // actor slot. Apply the original ownership change to gameplay.
                const auto input=controller+0x200;
                const int device=Read<int>(input+8),source=Read<int>(input+0x10),route=Read<int>(input+0x14);
                Function<BindInput>(0x84900)(input,device,control.actor,source,control.replay_slot);
                Function<SetRoute>(0x852f0)(input,route);
                JStarsGalleryReplay::timeline.BindTagRole(GalleryActorKey(control.actor),control.input.device,
                    control.input.source,control.input.route);
                return;
            }
            const std::array config{control.input.device,control.input.route};
            std::memcpy(reinterpret_cast<void*>(controller+0x28),config.data(),sizeof(config));
            Function<BindInput>(0x84900)(controller+0x200,control.input.device,control.actor,
                                       control.input.source,control.replay_slot);
            Function<SetRoute>(0x852f0)(controller+0x200,control.input.route);
        },
        [&](uintptr_t camera,int actor){
            const auto incoming=live->camera_components[1];
            TransferTagFollowCamera(live->camera_components,camera,live->reserve_camera,
                plan.before.actors[0].actor,actor,JStarsTag::MoveViewport(network,live->local_player),network);
            std::printf("JSTARS_TAG camera-owner player=%zu actor=%d view=%d follow=%d manual=%d\n",team+1,actor,
                        Read<int>(incoming+0x28),Read<int>(incoming+0x34),Read<int>(camera+0x34c));
            if(JStarsNetworkInput::enabled)std::printf("JSTARS_TAG network-handoff team=%zu local=%d human-source=%d cpu-source=%d cpu-roster=%d camera-active=%d reserve-active=%d\n",
                team+1,live->local_player,plan.after.actors[1].input.source,plan.after.actors[0].input.source,
                plan.after.actors[0].roster_slot,Read<int>(camera+0xc4),live->reserve_camera?Read<int>(live->reserve_camera+0xc4):-1);
        },network,gallery_playback);
}

inline std::optional<JStarsTag::SidestepGroups> ReadTagSidestepGroups(int actor){
    using GetAction=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using ParseAction=void(__attribute__((sysv_abi))*)(void*,uintptr_t);
    const auto model=TagFighterComponent(actor,3,0x7b1340);
    if(!model)return {};
    const auto get_action=JStarsGuest::Cast<GetAction>(Read<uintptr_t>(base+0x7b1340+0x50));
    if(get_action!=Function<GetAction>(0x52060))return {};
    const auto action=get_action(model,JStarsTag::SidestepAction);
    if(Read<uint32_t>(action)!=0x4f41464c)return {};
    alignas(16) std::array<std::byte,0xc0> graph{};
    Function<ParseAction>(0x89090)(graph.data(),action);
    const auto address=reinterpret_cast<uintptr_t>(graph.data());
    const auto group_words=Read<uint32_t>(address+0x18);
    const auto pose_words=Read<uint32_t>(address+0x68);
    if(group_words<2 || group_words>510 || group_words%2 || pose_words<2 ||
       pose_words>2048 || pose_words%2)return {};
    // The native action-row lookup resolves the header through group zero.
    // This table's first row need not be the header of the selected action.
    return JStarsTag::ResolveSidestepGroups(
        Span(Read<uintptr_t>(address+0x10),group_words/2*JStarsTag::ActionGroupSize),
        Span(Read<uintptr_t>(address+0x60),pose_words/2*JStarsTag::ActionPoseSize));
}

inline bool TagGrounded(int actor){
    using ReadFlag=int(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto physics=TagFighterComponent(actor,9,0x7b1780);
    // The fighter's own ground-contact check in condition 9 reads flag 2.
    return physics && Function<ReadFlag>(0x608d0)(physics,2)==1;
}

inline std::optional<JStarsTag::NeutralSidesteps> ReadTagNeutralSidesteps(int outgoing,int incoming){
    using Row=uintptr_t(__attribute__((sysv_abi))*)(int,int);
    if(outgoing==incoming)return {};
    const auto leader=TagFighterComponent(outgoing,6,0x7b1620);
    const auto reserve=TagFighterComponent(incoming,6,0x7b1620);
    if(!leader || !reserve || Read<int>(leader+JStarsTag::HealthOffset)<=0 ||
       Read<int>(reserve+JStarsTag::HealthOffset)<=0)return {};
    const auto current=SampleFighter(outgoing);
    if(current.action<0 || JStarsTag::IsHitReaction(current.action) || !TagGrounded(outgoing))return {};
    const auto back=ReadTagSidestepGroups(outgoing);
    const auto forward=ReadTagSidestepGroups(incoming);
    if(!back || !forward)return {};
    const auto get_row=Function<Row>(0x3e780);
    const auto from=get_row(outgoing,JStarsTag::SidestepAction);
    const auto to=get_row(incoming,JStarsTag::SidestepAction);
    if(Read<int>(from)!=JStarsTag::SidestepAction || Read<int>(to)!=JStarsTag::SidestepAction)return {};
    return JStarsTag::PlanNeutralSidesteps(true,current.action,
        {outgoing,back->backward,JStarsTag::BackwardSidestepClip,from},
        {incoming,forward->forward,JStarsTag::ForwardSidestepClip,to});
}

// The reserve must be placed and ready to receive native action events before
// calling this from the simulation thread. Both descriptors are prepared before
// dispatch, and the zero-delay event consumes their payload synchronously.
inline std::optional<JStarsTag::FighterMeters> TagMeters(int actor,uintptr_t* address=nullptr);
inline void WriteTagStamina(uintptr_t fighter,JStarsTag::Stamina stamina);
inline bool DispatchTagSidesteps(const JStarsTag::NeutralSidesteps& plan,bool finish_beam=false){
    using Describe=void(__attribute__((sysv_abi))*)(void*,int,int,uintptr_t,const void*,float,float);
    using Event=void(__attribute__((sysv_abi))*)(int,int,int,const void*,uintptr_t,uint64_t);
    if(!TagBattleInputOpen())return false;
    const auto live=ReadTagNeutralSidesteps(plan.steps[0].actor,plan.steps[1].actor);
    if(!live || *live!=plan)return false;
    alignas(16) std::array<std::array<std::byte,0xa0>,2> descriptors{};
    const size_t first=finish_beam?1:0;
    for(size_t i=first;i<plan.steps.size();++i){
        const auto& step=plan.steps[i];
        // Edge zero enters the direction selector. The Re:+ action graph hook
        // selects the verified forward or backward edge for the tag actor.
        Function<Describe>(0x34be0)(descriptors[i].data(),step.actor,0,step.row,nullptr,1.f,0.f);
    }
    for(size_t i=first;i<plan.steps.size();++i){
        const int actor=plan.steps[i].actor;
        const auto meter=TagMeters(actor);
        Function<Event>(0x3c730)(0x17,actor,actor,descriptors[i].data(),0,0);
        if(meter)WriteTagStamina(TagFighterComponent(actor,6,0x7b1620),meter->stamina);
    }
    return true;
}

inline std::optional<JStarsTag::AssistSkill> ReadTagAssistSkill(int actor,JStarsTag::Direction direction){
    using GetCharacter=int(__attribute__((sysv_abi))*)(int);
    using GetRegistry=uintptr_t(__attribute__((sysv_abi))*)();
    using FindCharacter=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using AssetExists=int(__attribute__((sysv_abi))*)(const char*);
    if(!TagFighterComponent(actor,6,0x7b1620))return {};
    const auto character=Function<GetCharacter>(0x3cd40)(actor);
    if(character<0)return {};
    const auto registry=Function<GetRegistry>(0x2af990)();
    if(!registry)return {};
    const auto metadata=Function<FindCharacter>(0x2afd70)(registry,character);
    const auto count=Read<int>(metadata+0x18);
    if(count<1 || count>JStarsTag::LastAssistAsset || !Readable(metadata+0x1c,count*sizeof(int)))return {};
    // Match the ordering and native pack IDs used by Character Select.
    const auto* skills=reinterpret_cast<const int*>(metadata+0x1c);
    const auto skill=JStarsTag::ResolveAssistSkill(direction,{skills,size_t(count)});
    if(!skill)return {};
    // Some roster records name a skill without shipping its pack. The native
    // loader checks the virtual filesystem before trying to construct it.
    char path[128];
    const int length=std::snprintf(path,sizeof(path),
        "character/battle_character_assist_skill/%03d/battle_character_assist_skill_%03d_%02d_m.pak",
        character,character,skill->asset);
    if(length<0 || size_t(length)>=sizeof(path) || !Function<AssetExists>(0x343660)(path))return {};
    return skill;
}

inline constexpr int TagInactiveTransformReason=2;
inline constexpr int TagUntargetableFlag=13;
inline constexpr int TagExcludeFromTargetListFlag=14;

inline uintptr_t TagTransform(int actor){
    const auto transform=TagFighterComponent(actor,0,0x7b1840);
    return Readable(transform,0xd4)?transform:0;
}

inline uintptr_t TagCameraOwner(uintptr_t camera){
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(int);
    const int actor=TagNativeField<int>(camera+0xf4);
    if(!TagRegisteredActor(actor) || !Function<Lookup>(0x3b710)(actor))return 0;
    const auto component=Function<Lookup>(0x3bc50)(actor);
    return component && TagNativeField<uintptr_t>(component)==base+0x7b1bf0?component:0;
}

inline bool TagCameraHasTarget(uintptr_t camera){
    const auto component=TagCameraOwner(camera);
    if(!component)return false;
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(int);
    const int opponent=TagTarget<false>(component);
    return TagRegisteredActor(opponent) && Function<Lookup>(0x3b710)(opponent);
}

inline void ReportTagCamera(const char* stage,uintptr_t camera){
    if(!diagnostic_output)return;
    static std::atomic<unsigned> reports{};
    if(reports.load(std::memory_order_relaxed)<16 && reports.fetch_add(1,std::memory_order_relaxed)<16){
        std::printf("JSTARS_TAG camera-target-unavailable stage=%s actor=%d\n",
                    stage,TagNativeField<int>(camera+0xf4));
        std::fflush(stdout);
    }
}

template<EntryHook& Hook>
inline void __attribute__((sysv_abi)) TagCameraTargetUpdate(void* camera){
    const auto address=reinterpret_cast<uintptr_t>(camera);
    if(TagCameraHasTarget(address)){
        JStarsGuest::Cast<Unary>(Hook.Original())(camera);
        return;
    }
    // These helpers assume the lock target exists. A bench transition can
    // clear it between lock-on routing and the camera's geometry update.
    auto* bytes=static_cast<std::byte*>(camera);
    if constexpr(&Hook==&tag_camera_lock_hook){
        constexpr int unlocked=0;
        std::memcpy(bytes+0x130,&unlocked,sizeof(unlocked));
    }else{
        std::memset(bytes+0x2a0,0,0x20);
    }
    ReportTagCamera(&Hook==&tag_camera_lock_hook?"lock":"effect",address);
}

inline void __attribute__((sysv_abi)) TagCameraTransition(void* camera,int mode){
    using Update=void(__attribute__((sysv_abi))*)(void*,int);
    const auto address=reinterpret_cast<uintptr_t>(camera);
    if(TagCameraHasTarget(address)){
        JStarsGuest::Cast<Update>(tag_camera_transition_hook.Original())(camera,mode);
        return;
    }
    std::memset(static_cast<std::byte*>(camera)+0x348,0,sizeof(int));
    ReportTagCamera("transition",address);
}

// The native follow update publishes the world-space eye and aim vectors.
inline bool free_camera_feature{};
inline std::atomic<float> free_camera_speed{1.f};
inline std::atomic<bool> free_camera_available{}, free_camera_enabled{}, free_camera_reset{};
inline EntryHook training_view_select_hook;
inline std::atomic<unsigned> free_camera_keys{};
inline std::atomic<unsigned> free_camera_popup_keys{};
inline std::atomic<JStarsFreeCamera::Tracking> free_camera_tracking{JStarsFreeCamera::Tracking::Manual};
inline std::atomic<int> free_camera_focus{-1},free_camera_jump{-1};
inline std::atomic<uint64_t> free_camera_scene_revision{};
inline std::atomic<uint32_t> free_camera_targets{};
inline uint64_t free_camera_tick{};
inline uint64_t free_camera_target_tick{};
inline uint64_t free_camera_tag_pair{};
inline std::array<float, 4> free_camera_eye{}, free_camera_aim{};
inline float free_camera_yaw{}, free_camera_pitch{}, free_camera_distance{};
inline std::array<float,4> free_camera_native_eye{}, free_camera_native_aim{};
inline float free_camera_lens{}, free_camera_roll{};
inline float free_camera_follow_height{};
inline JStarsFreeCamera::Tracking last_free_camera_tracking{JStarsFreeCamera::Tracking::Manual};
inline bool free_camera_native_pose{};

struct TrainingCameraView {
    uintptr_t views, camera;
    int view_id, follow_id;
    uintptr_t component{},owner{},entities{},scene{};
    BattleToken session_token{};
    int actor{-1};uint64_t actors{};
};
inline std::optional<TrainingCameraView> pinned_free_camera_view;

inline uintptr_t CheckedCameraComponent(uintptr_t registry,uint32_t capacity,int actor,int type,
                                        uintptr_t vtable,size_t bytes){
    if(unsigned(actor)>=capacity)return 0;
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    const auto component=Function<Lookup>(0x8b0e0)(registry,actor,type);
    if(!Readable(component,bytes) || TagNativeField<uintptr_t>(component)!=base+vtable)return 0;
    const auto owner=TagNativeField<uintptr_t>(component+0x10);
    return Readable(owner,0xc) && TagNativeField<int>(owner+8)==actor?component:0;
}

inline std::optional<TrainingCameraView> ResolveTrainingCameraView(){
    if(player_fighter<0 || !session.Owns(token) || session.phase()!=Phase::Battle)return {};
    using Scene=uintptr_t(__attribute__((sysv_abi))*)();
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto entities=Read<uintptr_t>(base+0x7e5bb8);
    const auto capacity=entities?Read<uint32_t>(entities+0x98)>>1:0;
    const auto component=CheckedCameraComponent(entities,capacity,player_fighter,5,0x7b26d0,0x38);
    if(!component)return {};
    const auto scene=Function<Scene>(0xd7a00)();
    const auto [cameras,views]=Read<std::array<uintptr_t,2>>(scene+0x20);
    if(!Readable(Read<uintptr_t>(cameras+8),0x24) || !Readable(Read<uintptr_t>(views+8),0x24))return {};
    const int view=TagNativeField<int>(component+0x28),follow=TagNativeField<int>(component+0x34);
    const auto camera=follow>0?Function<Lookup>(0x2682b0)(cameras,follow):0;
    if(view<0 || Read<uintptr_t>(camera)!=base+0x7b11b0)return {};
    return TrainingCameraView{views,camera,view,follow,component,TagNativeField<uintptr_t>(component+0x10),
        entities,scene,token,player_fighter,tag_active_pair.load(std::memory_order_relaxed)};
}

// Native view callbacks within one scheduler invocation can share routing IDs.
// Every use still validates the live actor component, scene and ownership.
// Camera poses and permission checks are never retained across frames.
inline thread_local const TrainingCameraView* current_training_route{};
struct ScopedTrainingCameraRoute {
    const TrainingCameraView* previous=current_training_route;
    explicit ScopedTrainingCameraRoute(const std::optional<TrainingCameraView>& route){
        current_training_route=route?&*route:nullptr;
    }
    ~ScopedTrainingCameraRoute(){current_training_route=previous;}
};
inline const TrainingCameraView* CachedTrainingCameraView(uintptr_t views){
    const auto* route=current_training_route;
    if(!route || route->views!=views || route->session_token!=token || !session.Owns(token) ||
       session.phase()!=Phase::Battle || route->actor!=player_fighter ||
       route->actors!=tag_active_pair.load(std::memory_order_relaxed))return nullptr;
    const auto entities=Read<uintptr_t>(base+0x7e5bb8);
    if(!entities || entities!=route->entities || unsigned(player_fighter)>=(Read<uint32_t>(entities+0x98)>>1))return nullptr;
    using Component=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    if(Function<Component>(0x8b0e0)(entities,player_fighter,5)!=route->component)return nullptr;
    const auto bytes=Read<std::array<std::byte,0x38>>(route->component);
    const auto field=[&]<class T>(size_t offset){T value;std::memcpy(&value,bytes.data()+offset,sizeof(value));return value;};
    if(field.template operator()<uintptr_t>(0)!=base+0x7b26d0 ||
       field.template operator()<uintptr_t>(0x10)!=route->owner ||
       field.template operator()<int>(0x28)!=route->view_id ||
       field.template operator()<int>(0x34)!=route->follow_id)return nullptr;
    using Scene=uintptr_t(__attribute__((sysv_abi))*)();
    const auto scene=Function<Scene>(0xd7a00)();
    return scene==route->scene && Read<uintptr_t>(scene+0x28)==views?route:nullptr;
}

inline void __attribute__((sysv_abi)) SelectTrainingView(uintptr_t views,int view){
    using Select=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    if(free_camera_enabled){
        std::lock_guard lock(gate);
        if(const auto* primary=CachedTrainingCameraView(views))view=primary->view_id;
        else {
            pinned_free_camera_view=ResolveTrainingCameraView();
            if(pinned_free_camera_view && pinned_free_camera_view->views==views)
                view=pinned_free_camera_view->view_id;
        }
    }
    JStarsGuest::Cast<Select>(training_view_select_hook.Original())(views,view);
}

inline void BindTrainingViewNative(uintptr_t views,int view,int camera){
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    if(const auto object=Function<Lookup>(0x2871b0)(views,view))
        std::memcpy(reinterpret_cast<void*>(object+0x90),&camera,sizeof(camera));
}

inline void __attribute__((sysv_abi)) BindTrainingView(uintptr_t views,int view,int camera){
    if(free_camera_enabled){
        std::lock_guard lock(gate);
        if(const auto* primary=CachedTrainingCameraView(views)){
            if(primary->view_id==view)camera=primary->follow_id;
        }else{
            pinned_free_camera_view=ResolveTrainingCameraView();
            if(pinned_free_camera_view && pinned_free_camera_view->views==views && pinned_free_camera_view->view_id==view)
                camera=pinned_free_camera_view->follow_id;
        }
    }
    BindTrainingViewNative(views,view,camera);
}

inline std::optional<TrainingCameraView> PinTrainingView(bool select_on_reset){
    const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::FreeCamera);
    std::lock_guard lock(gate);
    if(!free_camera_enabled)return {};
    auto primary=ResolveTrainingCameraView();
    pinned_free_camera_view=primary;
    if(!primary)return {};
    // The same native paths select ultimate and combo cameras. Keep the
    // primary viewport bound to its follow camera while gameplay proceeds.
    using SetActive=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    const bool already_active=Read<int>(primary->camera+0xc4)==1;
    if(!already_active){
        Function<SetActive>(0x266a30)(primary->camera,1);
        primary=ResolveTrainingCameraView();
        pinned_free_camera_view=primary;
        if(!primary)return {};
    }
    // This callback just resolved the primary viewport under the same gate.
    // Binding the selected native ID needs no second roster/scene traversal.
    // The public hook still resolves independently for other native callers.
    // Native 266a30 only stores the same flag when already active. A real
    // activation invokes a virtual callback, so retain the original fresh
    // resolution after that callback rather than carrying IDs across it.
    BindTrainingViewNative(primary->views,primary->view_id,primary->follow_id);
    if(select_on_reset && free_camera_reset.load()){
        using Select=void(__attribute__((sysv_abi))*)(uintptr_t,int);
        JStarsGuest::Cast<Select>(training_view_select_hook.Original())(primary->views,primary->view_id);
    }
    return primary;
}


inline void ResetFreeCamera(){
    free_camera_scene_revision.fetch_add(1,std::memory_order_release);
    pinned_free_camera_view.reset();
    free_camera_available=false;
    free_camera_enabled=false;
    free_camera_keys=0;
    free_camera_popup_keys=0;
    free_camera_tracking=JStarsFreeCamera::Tracking::Manual;
    free_camera_focus=-1;
    free_camera_jump=-1;
    free_camera_targets=0;
    free_camera_reset=false;
    free_camera_tick=0;
    free_camera_target_tick=0;
    free_camera_tag_pair=0;
    free_camera_native_pose=false;
    free_camera_follow_height=0.f;
    last_free_camera_tracking=JStarsFreeCamera::Tracking::Manual;
}

// Read each native slot and target at most once per pose calculation. The
// picker, tag redirection and tracking all share these copies, which expire
// before another frame can observe a different actor or component.
struct FreeCameraTargets {
    std::array<int,5> actors{};
    std::array<std::optional<std::array<float,4>>,5> positions{};
    unsigned read_actors{},read_positions{};
    uintptr_t registry{};
    uint32_t capacity{};
    bool read_registry{};

    int Actor(int slot){
        if(unsigned(slot)>=actors.size())return -1;
        const unsigned bit=1u<<slot;
        if(!(read_actors&bit)){
            using Resolve=int(__attribute__((sysv_abi))*)(int,int);
            actors[slot]=Function<Resolve>(0x3b740)(slot,0);
            read_actors|=bit;
        }
        return actors[slot];
    }

    uintptr_t Component(int actor,int type,uintptr_t vtable,size_t bytes){
        if(actor<0)return 0;
        if(!read_registry){
            registry=Read<uintptr_t>(base+0x7e5bb8);
            if(registry)capacity=Read<uint32_t>(registry+0x98)>>1;
            read_registry=true;
        }
        return CheckedCameraComponent(registry,capacity,actor,type,vtable,bytes);
    }

    std::optional<std::array<float,4>> Position(int slot){
        if(unsigned(slot)>=positions.size())return std::nullopt;
        const unsigned bit=1u<<slot;
        if(read_positions&bit)return positions[slot];
        read_positions|=bit;
        const int actor=Actor(slot);
        if(actor<0 || TagReserveSeat(actor))return std::nullopt;
        const auto transform=Component(actor,0,0x7b1840,0xd4);
        if(!transform || (TagNativeField<uint32_t>(transform+0x80)&(1u<<TagInactiveTransformReason)) ||
           !Component(actor,6,0x7b1620,0x18))return std::nullopt;
        auto position=TagNativeField<std::array<float,4>>(transform+0x90);
        if(!std::ranges::all_of(position,[](float value){return std::isfinite(value);}))return std::nullopt;
        position[1]+=1.4f;
        positions[slot]=position;
        return position;
    }
};

inline int FollowTagCameraSlot(FreeCameraTargets& targets,int slot,uint64_t teams){
    if(!teams || slot<0 || slot>=4)return slot;
    const auto actor=targets.Actor(slot);
    const auto id=[&](unsigned shift){return int((teams>>shift)&0xfff)-1;};
    for(unsigned shift:{0u,24u}){
        const int leader=id(shift), reserve=id(shift+12);
        if(leader<0 || reserve<0 || (actor>=0 && actor!=reserve))continue;
        for(int candidate=0;candidate<4;++candidate){
            if(actor<0 && candidate!=(slot^1))continue;
            if(targets.Actor(candidate)==leader)return candidate;
        }
    }
    return slot;
}

struct FreeCameraViewPose {
    std::array<float,4> eye{},aim{};
    float lens{},roll{};
    bool operator==(const FreeCameraViewPose&)const=default;
    bool Valid()const{
        return std::ranges::all_of(eye,[](float v){return std::isfinite(v);}) &&
            std::ranges::all_of(aim,[](float v){return std::isfinite(v);}) &&
            std::isfinite(lens) && lens>0.f && std::isfinite(roll) &&
            std::hypot(aim[0]-eye[0],aim[1]-eye[1],aim[2]-eye[2])>=.01f;
    }
};

inline FreeCameraViewPose ReadFreeCameraPose(uintptr_t camera){
    return {Read<std::array<float,4>>(camera+0x90),Read<std::array<float,4>>(camera+0xa0),
            Read<float>(camera+0xc8),Read<float>(camera+0xc0)};
}

inline std::optional<FreeCameraViewPose> FreeCameraOriginalView(FreeCameraTargets& targets,int slot,uintptr_t current){
    using Scene=uintptr_t(__attribute__((sysv_abi))*)();
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const int actor=targets.Actor(slot);
    if(actor<0)return std::nullopt;
    const auto component=targets.Component(actor,5,0x7b26d0,0x38);
    const int follow=component?TagNativeField<int>(component+0x34):0;
    if(follow>0){
        const auto scene=Function<Scene>(0xd7a00)();
        const auto registry=Read<uintptr_t>(scene+0x20);
        if(Readable(Read<uintptr_t>(registry+8),0x24)){
            const auto camera=Function<Lookup>(0x2682b0)(registry,follow);
            if(Read<uintptr_t>(camera)==base+0x7b11b0 && Read<int>(camera+0xf4)==actor){
                const auto pose=ReadFreeCameraPose(camera);
                if(pose.Valid())return pose;
            }
        }
    }
    // Some match formats expose the current view without a separate follow
    // handle. It is a valid reset source only for that same fighter.
    if(Read<uintptr_t>(current)==base+0x7b11b0 && Read<int>(current+0xf4)==actor){
        const auto pose=ReadFreeCameraPose(current);
        if(pose.Valid())return pose;
    }
    return std::nullopt;
}

inline void FreeCameraAngles(const std::array<float,4>& target){
    const float dx=target[0]-free_camera_eye[0],dy=target[1]-free_camera_eye[1],
                dz=target[2]-free_camera_eye[2];
    free_camera_distance=std::hypot(dx,dy,dz);
    free_camera_yaw=std::atan2(dx,dz);
    free_camera_pitch=std::atan2(dy,std::hypot(dx,dz));
}

inline bool UpdateFreeCameraPose(uintptr_t camera,const FreeCameraViewPose& native){
    using JStarsFreeCamera::Tracking;
    const bool enabled=free_camera_enabled.load(std::memory_order_relaxed);
    const bool first=!free_camera_tick;
    const bool reset=enabled && free_camera_reset.exchange(false);
    if((!enabled || first || reset) && native.Valid()){
        free_camera_native_eye=native.eye;
        free_camera_native_aim=native.aim;
        free_camera_native_pose=true;
        free_camera_available=true;
    }
    if(!enabled){free_camera_tick=0;return false;}
    const auto now=GetTickCount64();
    const float dt=!first && !reset?
        std::min(float(now-free_camera_tick)*.001f,.05f)*free_camera_speed.load():0.f;
    const auto teams=tag_active_pair.load(std::memory_order_relaxed);
    FreeCameraTargets targets;
    if(!free_camera_target_tick || now-free_camera_target_tick>=150 || free_camera_tag_pair!=teams){
        uint32_t mask=0;
        for(int slot=0;slot<5;++slot)if(targets.Position(slot))mask|=1u<<slot;
        free_camera_targets=mask;
        free_camera_target_tick=now;
        free_camera_tag_pair=teams;
    }
    auto selected=free_camera_focus.load(std::memory_order_relaxed);
    const int focus=FollowTagCameraSlot(targets,selected,teams);
    if(focus!=selected)free_camera_focus.compare_exchange_strong(selected,focus,std::memory_order_relaxed);
    if(first || reset){
        if(!free_camera_native_pose)return false;
        const auto original_slot=focus>=0?focus:FollowTagCameraSlot(targets,0,teams);
        const auto original=FreeCameraOriginalView(targets,original_slot,camera);
        if(original){
            free_camera_eye=original->eye;
            free_camera_aim=original->aim;
            free_camera_lens=original->lens;
            free_camera_roll=original->roll;
        }else if(first || focus<0){
            free_camera_eye=free_camera_native_eye;
            free_camera_aim=free_camera_native_aim;
            free_camera_lens=native.lens;
            free_camera_roll=native.roll;
        }
        FreeCameraAngles(free_camera_aim);
        free_camera_tick=now;
        last_free_camera_tracking=Tracking::Manual;
        return true;
    }
    free_camera_tick=now;
    bool jumped=false;
    if(const auto jump=targets.Position(free_camera_jump.exchange(-1))){
        free_camera_eye={(*jump)[0]-std::sin(free_camera_yaw)*6.f,
                         (*jump)[1]+1.8f,
                         (*jump)[2]-std::cos(free_camera_yaw)*6.f,native.eye[3]};
        FreeCameraAngles(*jump);
        jumped=true;
    }
    const auto tracking=free_camera_tracking.load(std::memory_order_relaxed);
    const auto target=tracking!=Tracking::Manual?targets.Position(focus):std::nullopt;
    if(tracking==Tracking::Orbital && target &&
       std::hypot((*target)[0]-free_camera_eye[0],(*target)[1]-free_camera_eye[1],
                   (*target)[2]-free_camera_eye[2])>=.01f){
        free_camera_aim=*target;
        free_camera_aim[3]=native.aim[3];
        FreeCameraAngles(free_camera_aim);
        last_free_camera_tracking=Tracking::Orbital;
        return true;
    }
    const unsigned keys=free_camera_keys.load()|free_camera_popup_keys.load();
    const auto axis=[&](unsigned positive,unsigned negative){
        return float(int(bool(keys & (1u<<positive)))-int(bool(keys & (1u<<negative))));
    };
    const bool follows=tracking==Tracking::Follow && target.has_value();
    if(follows && (last_free_camera_tracking!=Tracking::Follow || jumped)){
        FreeCameraAngles(*target);
        free_camera_follow_height=0.f;
    }
    if(!jumped && !keys && tracking==Tracking::Manual && last_free_camera_tracking==Tracking::Manual)
        return true;
    const float strafe=axis(3,2), advance=axis(0,1), climb=axis(4,5);
    free_camera_yaw=std::remainder(free_camera_yaw-(axis(7,6)+(follows?strafe:0.f))*1.5f*dt,6.2831853f);
    free_camera_pitch=std::clamp(free_camera_pitch+axis(8,9)*1.5f*dt,-1.55f,1.55f);
    const float sy=std::sin(free_camera_yaw), cy=std::cos(free_camera_yaw);
    const float sp=std::sin(free_camera_pitch), cp=std::cos(free_camera_pitch);
    const std::array forward{sy*cp,sp,cy*cp};
    const std::array right{-cy,0.f,sy};
    if(follows){
        free_camera_distance=std::clamp(free_camera_distance-advance*12.f*dt,.25f,500.f);
        free_camera_follow_height=std::clamp(free_camera_follow_height+climb*12.f*dt,-500.f,500.f);
        free_camera_aim=*target;
        // Height translates the tracking camera and its center without
        // changing the look direction. Rotation controls still orbit the target.
        free_camera_aim[1]+=free_camera_follow_height;
        free_camera_aim[3]=native.aim[3];
        for(size_t i=0;i<3;++i)
            free_camera_eye[i]=free_camera_aim[i]-free_camera_distance*forward[i];
        last_free_camera_tracking=Tracking::Follow;
        return true;
    }
    auto aim=native.aim;
    const float step=12.f*dt/std::max(1.f,std::hypot(strafe,advance,climb));
    for(size_t i=0;i<3;++i){
        if(tracking!=Tracking::Orbital)free_camera_eye[i]+=step*(strafe*right[i]+advance*forward[i]+(i==1?climb:0.f));
        aim[i]=free_camera_eye[i]+free_camera_distance*forward[i];
    }
    free_camera_aim=aim;
    last_free_camera_tracking=Tracking::Manual;
    return true;
}

struct FreeCameraPresentation {
    alignas(16) std::array<std::byte,0xd0> object{};
    FreeCameraViewPose pose;
    std::array<float,4> up{};
    uintptr_t camera{};
    uint64_t revision{},teams{};
    bool gallery{};

    uintptr_t Address(){return reinterpret_cast<uintptr_t>(object.data());}
};

inline uintptr_t FreeCameraMatrices(uintptr_t camera){
    const bool gallery=gallery_camera_scene.load(std::memory_order_relaxed);
    if((!gallery && !free_camera_feature) ||
       (!free_camera_enabled && free_camera_available && !free_camera_reset))return camera;
    const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::FreeCamera);
    const auto revision=free_camera_scene_revision.load(std::memory_order_acquire);
    const auto teams=tag_active_pair.load(std::memory_order_relaxed);
    static thread_local FreeCameraPresentation presentation;
    const bool matching=presentation.camera==camera && presentation.revision==revision &&
        presentation.teams==teams && presentation.gallery==gallery;
    // A renderer never waits for Training/gameplay to finish owning the gate.
    // Its last presentation object remains usable for the same camera and battle.
    std::unique_lock lock(gate,std::try_to_lock);
    if(!lock)return matching && free_camera_enabled &&
        free_camera_scene_revision.load(std::memory_order_acquire)==revision?presentation.Address():camera;
    if(gallery){
        if(!gallery_camera_scene || !BattleContainsClock(gallery_camera_clock))return camera;
    }else if(!session.Owns(token) || session.phase()!=Phase::Battle){
        if(free_camera_available)ResetFreeCamera();
        return camera;
    }else{
        // The scheduler and native selection hooks already resolved this route.
        // Fall back to resolving it for pre-scheduler draws and tag handoffs.
        if(!pinned_free_camera_view || pinned_free_camera_view->session_token!=token ||
           pinned_free_camera_view->actor!=player_fighter || pinned_free_camera_view->actors!=teams)
            pinned_free_camera_view=ResolveTrainingCameraView();
        if(!pinned_free_camera_view || pinned_free_camera_view->camera!=camera)return camera;
    }
    if(revision!=free_camera_scene_revision.load(std::memory_order_relaxed) || !Readable(camera,0xd0))return camera;
    constexpr size_t MatrixProducer=0x33d430;
    const auto read=[&]<class T>(size_t offset){
        T value;
        std::memcpy(&value,reinterpret_cast<const void*>(camera+offset),sizeof(value));
        return value;
    };
    const auto methods=Read<std::array<uintptr_t,4>>(read.template operator()<uintptr_t>(0));
    if(methods[0]!=base+MatrixProducer || methods[3]!=base+0x33e160)return camera;
    const FreeCameraViewPose native{read.template operator()<std::array<float,4>>(0x90),
        read.template operator()<std::array<float,4>>(0xa0),read.template operator()<float>(0xc8),
        read.template operator()<float>(0xc0)};
    if(!UpdateFreeCameraPose(camera,native))return camera;
    const FreeCameraViewPose pose{free_camera_eye,free_camera_aim,free_camera_lens,free_camera_roll};
    const auto up=read.template operator()<std::array<float,4>>(0xb0);
    if(matching && presentation.pose==pose && presentation.up==up)return presentation.Address();
    std::memcpy(presentation.object.data(),reinterpret_cast<const void*>(camera),presentation.object.size());
    lock.unlock();
    std::memcpy(presentation.object.data()+0x90,pose.eye.data(),sizeof(pose.eye));
    std::memcpy(presentation.object.data()+0xa0,pose.aim.data(),sizeof(pose.aim));
    std::memcpy(presentation.object.data()+0xc0,&pose.roll,sizeof(pose.roll));
    std::memcpy(presentation.object.data()+0xc8,&pose.lens,sizeof(pose.lens));
    Function<Unary>(MatrixProducer)(presentation.object.data());
    // Native matrix readers use this dirty flag to update the camera lazily.
    // The presentation's matrices already belong to the published pose.
    constexpr uint32_t clean=0;
    std::memcpy(presentation.object.data()+8,&clean,sizeof(clean));
    presentation.pose=pose;
    presentation.up=up;
    presentation.camera=camera;
    presentation.revision=revision;
    presentation.teams=teams;
    presentation.gallery=gallery;
    return free_camera_scene_revision.load(std::memory_order_acquire)==revision?presentation.Address():camera;
}

struct FreeCameraRenderPass {uintptr_t original{}, presentation{};};
inline thread_local FreeCameraRenderPass free_camera_render_pass{};
struct FreeCameraRenderFrame {
    FreeCameraRenderPass primary;
    JStarsStageFrameProfile::Clock::time_point started{};
    uint64_t revision{},map_generation{};
    int map=-1;
    bool open{},active{};
};
inline thread_local FreeCameraRenderFrame free_camera_render_frame{};

inline void __attribute__((sysv_abi)) BeginFreeCameraRenderFrame(){
    auto& frame=free_camera_render_frame;
    frame={};
    free_camera_render_pass={};
    frame.open=true;
    frame.active=free_camera_enabled.load(std::memory_order_relaxed);
    if(!frame.active)return;
    frame.revision=free_camera_scene_revision.load(std::memory_order_acquire);
    if(!JStarsStageFrameProfile::enabled)return;
    frame.map=JStarsStagePerfContext::map_id.load(std::memory_order_relaxed);
    if(frame.map<0)return;
    frame.map_generation=JStarsStageFrameProfile::map_generation.load(std::memory_order_relaxed);
    frame.started=JStarsStageFrameProfile::Clock::now();
}

inline void __attribute__((sysv_abi)) EndFreeCameraRenderFrame(){
    auto& frame=free_camera_render_frame;
    if(frame.map>=0 && frame.primary.original!=frame.primary.presentation){
        using namespace JStarsStageFrameProfile;
        const auto now=Clock::now();
        const double elapsed=std::chrono::duration<double,std::milli>(now-frame.started).count();
        Record(FreeCameraScene,frame.map,frame.map_generation,elapsed,elapsed,now);
    }
    frame.open=false;
    free_camera_render_pass={};
}

inline bool FreeCameraPrimaryViewport(uintptr_t viewport){
    // d9db0 indexes a 0x18-byte record array at scene+0x30. Resolve the
    // scene slot directly instead of querying the battle registry per pass.
    return !viewport || viewport==TagNativeField<uintptr_t>(base+0x7e6fe8)+0x30;
}

inline uintptr_t FreeCameraFrameView(uintptr_t camera){
    const auto& frame=free_camera_render_frame;
    return frame.open && frame.active && frame.primary.original==camera &&
        frame.revision==free_camera_scene_revision.load(std::memory_order_acquire)
        ?frame.primary.presentation:camera;
}

inline float __attribute__((sysv_abi)) FreeCameraRenderLens(uintptr_t camera,uintptr_t viewport=0){
    auto& frame=free_camera_render_frame;
    auto view=camera;
    if(camera && FreeCameraPrimaryViewport(viewport)){
        if(!frame.open || (!frame.active && !free_camera_enabled.load(std::memory_order_relaxed))){
            view=FreeCameraMatrices(camera); // also admits the toggle before activation
        }else if(frame.active){
            if(!frame.primary.original)
                frame.primary={camera,FreeCameraMatrices(camera)};
            view=FreeCameraFrameView(camera);
        }
    }
    free_camera_render_pass={camera,view};
    float lens;
    const auto source=view?view+0xc8:base+0x56840c;
    std::memcpy(&lens,reinterpret_cast<const void*>(source),sizeof(lens));
    return lens;
}

inline uintptr_t __attribute__((sysv_abi)) FreeCameraRenderMatrices(uintptr_t camera){
    const auto pass=std::exchange(free_camera_render_pass,FreeCameraRenderPass{});
    return camera==pass.original && pass.presentation?pass.presentation:camera;
}

inline void __attribute__((sysv_abi)) UpdateFreeCameraShadows(void* shadows,uintptr_t camera,unsigned viewport){
    // The shadow pass also reads the current projection state. Pass the
    // matching view so the native shadow fit does not follow the fighter.
    const auto view=viewport==0?FreeCameraFrameView(camera):camera;
    using Update=void(__attribute__((sysv_abi))*)(void*,uintptr_t);
    if(view!=camera){
        const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::FreeCameraShadow);
        Function<Update>(0x25d930)(shadows,view);
    }else Function<Update>(0x25d930)(shadows,camera);
}

inline void PrepareFreeCameraRenderer(uintptr_t address,size_t size){
    using namespace JStarsGalleryReplayNative::Detail;
    using JStarsGalleryReplayNative::Bytes;
    Verify(address,size,0x33d430,JStarsMods::Hex("554889e5"));
    Verify(address,size,0x33e160,JStarsMods::Hex("c5f8288790000000c5f82906c3"));
    Verify(address,size,0xd7a00,JStarsMods::Hex("488d05e1f57000488b00c3"));
    Verify(address,size,0x25d930,JStarsMods::Hex("554889e54157415641554154534883ec384889f34989fe"));
    Verify(address,size,0x33eea0,JStarsMods::Hex("554889e5"));
    const auto call=[](Bytes& adapter,uintptr_t target){
        Append(adapter,JStarsMods::Hex("ff1502000000eb08"));
        const auto* pointer=reinterpret_cast<const unsigned char*>(&target);
        adapter.insert(adapter.end(),pointer,pointer+sizeof(target));
    };
    const auto add=[&](size_t at,const char* bytes,uintptr_t callback,const char* arguments,const char* result,
                       size_t resume,bool preserve_original,uintptr_t following=0){
        auto before=JStarsMods::Hex(bytes);
        Verify(address,size,at,before);
        Bytes adapter;
        if(*arguments)Append(adapter,JStarsMods::Hex(arguments));
        call(adapter,callback);
        if(*result)Append(adapter,JStarsMods::Hex(result));
        if(preserve_original)Append(adapter,before);
        if(following)call(adapter,following);
        Append(adapter,Jump(address+resume));
        const auto target=Executable(adapter);
        Bytes replacement(before.size(),0x90);
        const auto jump=Jump(target);
        std::copy(jump.begin(),jump.end(),replacement.begin());
        JStarsMods::plan.patches.push_back({"free-camera:renderer",at,std::move(before),std::move(replacement)});
    };
    // Every drawing pass in this render iteration uses the same primary pose.
    add(0xdb16b,"498b064885c0740ac5fa1090c8000000eb08",JStarsGuest::Address(&FreeCameraRenderLens),
        "498b3e4c89f6","c5f828d0",0xdb185,false);
    add(0xdb3da,"c5f8284310c4c1782906c5f8284320",JStarsGuest::Address(&FreeCameraRenderMatrices),
        "4889df","4889c3",0xdb3e9,true);
    add(0x1e023d,"488b034889dfff9020010000488bbba0000000",JStarsGuest::Address(&BeginFreeCameraRenderFrame),
        "","",0x1e0250,true);
    // Original shadow dispatch and following renderer-state push, in order.
    add(0x1e03c4,"488b304c89efe861d50700498b3ee8c9ea1500",JStarsGuest::Address(&UpdateFreeCameraShadows),
        "488b304c89ef89da","498b3e",0x1e03d7,false,address+0x33eea0);
    add(0x1e1547,"488b442440c7806801000000000000488b7c2458",JStarsGuest::Address(&EndFreeCameraRenderFrame),
        "","",0x1e155b,true);
}

inline void __attribute__((sysv_abi)) TagCameraFollow(void* camera){
    const auto address=reinterpret_cast<uintptr_t>(camera);
    if(!tag_players.load(std::memory_order_relaxed) || TagCameraOwner(address)){
        const auto original=JStarsGuest::Cast<Unary>(tag_camera_follow_hook.Original());
        if(follow_camera_observer)follow_camera_observer(camera,original);
        else original(camera);
    }else{
        ReportTagCamera("follow-owner",address);
    }
}

inline std::optional<TagPose> ReadTagPose(int actor){
    using ReadVector=void(__attribute__((sysv_abi))*)(uintptr_t,float*);
    const auto transform=TagTransform(actor);
    if(!transform)return {};
    TagPose pose{};
    Function<ReadVector>(0x52a6a0)(transform,pose.position.data());
    Function<ReadVector>(0x62360)(transform,pose.facing.data());
    if(!std::ranges::all_of(pose.position,[](float n){return std::isfinite(n);}) ||
       !std::ranges::all_of(pose.facing,[](float n){return std::isfinite(n);}) ||
       std::hypot(pose.facing[0],pose.facing[2])<0.1f)return {};
    return pose;
}

using WriteTagVector=void(__attribute__((sysv_abi))*)(uintptr_t,const float*);

inline uintptr_t PlaceTagPosition(int actor,const std::array<float,4>& position){
    const auto transform=TagTransform(actor);
    const auto physics=TagFighterComponent(actor,9,0x7b1780);
    if(!transform || !physics || !Writable(transform+0x90,0x40) ||
       !Writable(physics+0x180,sizeof(position)+sizeof(float)) ||
       !Readable(physics+0x1a0,sizeof(float)))return 0;
    alignas(16) const auto native_position=position;
    Function<WriteTagVector>(0x52a6f0)(transform,native_position.data());
    // Keep interpolation and the displacement feed on the new position.
    std::memcpy(reinterpret_cast<void*>(transform+0xa0),position.data(),sizeof(position));
    std::memset(reinterpret_cast<void*>(transform+0xb0),0,sizeof(position));
    // The stage sweep at 5f550 starts from the physics component's previous
    // point. Seed it as native actor placement does, one unit above the feet,
    // so the first live update sweeps only actual movement at the destination.
    auto sweep_start=position;
    sweep_start[1]+=1.f;
    std::memcpy(reinterpret_cast<void*>(physics+0x180),sweep_start.data(),sizeof(sweep_start));
    // Native placement restores the authored sweep radius as well as origin.
    const auto radius=TagNativeField<float>(physics+0x1a0);
    std::memcpy(reinterpret_cast<void*>(physics+0x190),&radius,sizeof(radius));
    return transform;
}

inline bool PlaceTagFighter(int actor,const TagPose& pose){
    const auto transform=PlaceTagPosition(actor,pose.position);
    if(!transform)return false;
    Function<WriteTagVector>(0x625e0)(transform,pose.facing.data());
    return true;
}

using TagPoint=std::array<float,4>;
inline constexpr float TagEntryTravel=4.f;

inline uintptr_t TagStageGeometry(){
    using GetWorld=uintptr_t(__attribute__((sysv_abi))*)();
    const auto world=Function<GetWorld>(0x3c6a0)();
    if(!world)return 0;
    const auto managers=Read<uintptr_t>(world+0x10);
    const auto stage=Read<uintptr_t>(managers);
    const auto table=Read<uintptr_t>(stage);
    return table==base+0x7d10c0 && Read<uintptr_t>(table+0x160)==base+0x26bb00 &&
           Read<uintptr_t>(table+0x100)==base+0x26a110?stage:0;
}

struct TagStageContact {
    bool hit{};
    std::optional<float> floor;
};

inline TagStageContact TraceTagStageSegment(uintptr_t stage,const TagPoint& from,const TagPoint& to){
    // Same stage-mesh segment query and local result buffer as the native
    // floor probe at 0x30fdf. No actor writes or movement queue processing.
    using Trace=int(__attribute__((sysv_abi))*)(uintptr_t,void*,int,const TagPoint*);
    alignas(16) const std::array<TagPoint,2> segment{from,to};
    alignas(16) std::array<std::byte,0x710> result{};
    if(!Function<Trace>(0x26bb00)(stage,result.data(),0,segment.data()))return {};
    const auto scratch=reinterpret_cast<uintptr_t>(result.data());
    const auto contact=TagNativeField<uintptr_t>(scratch+0x708);
    if(contact<scratch || contact>=scratch+0x700 || (contact-scratch)%0x70!=0 ||
       (TagNativeField<uint32_t>(contact+0x14)&3u)!=3u)return {true,{}};
    const float y=TagNativeField<float>(contact+0x24), normal_y=TagNativeField<float>(contact+0x34);
    if(!std::isfinite(y) || !std::isfinite(normal_y) || std::abs(normal_y)<.55f)return {true,{}};
    return {true,y};
}

inline std::optional<float> FindTagFloor(uintptr_t stage,TagPoint point){
    auto above=point;
    above[1]+=.45f;
    point[1]-=.75f;
    return TraceTagStageSegment(stage,above,point).floor;
}

inline int __attribute__((sysv_abi)) TagCapsuleContact(bool* hit,const void*,uintptr_t,int,int){
    *hit=true;
    return 1;
}

inline bool ClearTagBody(uintptr_t stage,const TagPoint& floor){
    // Same capsule-versus-stage traversal as fighter physics at 5fa65.
    struct alignas(16) Capsule {TagPoint bottom,top;float radius;};
    Capsule shape{floor,floor,.5f};
    shape.bottom[1]+=.62f;
    shape.top[1]+=1.25f;
    bool hit=false;
    using Query=void(__attribute__((sysv_abi))*)(uintptr_t,const Capsule*,decltype(&TagCapsuleContact),bool*);
    Function<Query>(0x26a110)(stage,&shape,&TagCapsuleContact,&hit);
    return !hit;
}

inline bool ClearTagCorridor(uintptr_t stage,const TagPoint& start,const TagPoint& end){
    const float dx=end[0]-start[0],dz=end[2]-start[2];
    const float length=std::hypot(dx,dz);
    if(!std::isfinite(length) || length<.01f)return false;
    // Sample the center and shoulders at two heights. Reserve a little space
    // past the endpoint and check both sides of authored collision faces.
    constexpr float margin=.45f;
    const float x=dz*margin/length,z=-dx*margin/length;
    const auto blocked=[stage](const TagPoint& from,const TagPoint& to){
        return TraceTagStageSegment(stage,from,to).hit || TraceTagStageSegment(stage,to,from).hit;
    };
    for(float height:{.32f,1.f}){
        auto left=end,right=end;
        left[0]-=x; left[1]+=height; left[2]-=z;
        right[0]+=x; right[1]+=height; right[2]+=z;
        if(blocked(left,right))return false;
        for(float side:{0.f,-1.f,1.f}){
            auto from=start,to=end;
            from[0]+=x*side; from[1]+=height; from[2]+=z*side;
            to[0]+=x*side+dx*margin/length; to[1]+=height; to[2]+=z*side+dz*margin/length;
            if(blocked(from,to))return false;
        }
    }
    return true;
}

struct NeutralTagPlacement {
    TagPose pose;
    float travel{};
    bool moved_inward{};
    TagPoint motion{};
};

inline constexpr float TagBoundaryClearance=2.25f;

inline bool TagWallBetween(uintptr_t stage,const TagPoint& from,const TagPoint& to){
    const auto wall=[stage](const TagPoint& a,const TagPoint& b){
        const auto contact=TraceTagStageSegment(stage,a,b);
        return contact.hit && !contact.floor;
    };
    return wall(from,to) || wall(to,from);
}

inline bool ClearTagLanding(uintptr_t stage,const TagPoint& feet){
    if(!ClearTagBody(stage,feet))return false;
    // Check extra room at walking height. A larger vertical capsule would
    // also reject open ground under a low ceiling.
    constexpr float diagonal=TagBoundaryClearance*.70710678f;
    constexpr std::array<std::array<float,2>,4> axes{{
        {TagBoundaryClearance,0.f},{0.f,TagBoundaryClearance},{diagonal,diagonal},{diagonal,-diagonal}
    }};
    for(float height:{.35f,1.f})for(const auto& [x,z]:axes){
        auto from=feet,to=feet;
        from[0]-=x;from[1]+=height;from[2]-=z;
        to[0]+=x;to[1]+=height;to[2]+=z;
        if(TagWallBetween(stage,from,to))return false;
    }
    // Require floor under the fighter's footprint even at a ledge with no
    // vertical collision face.
    for(size_t axis:{0u,2u})for(float offset:{-.65f,.65f}){
        auto sample=feet;
        sample[axis]+=offset;
        const auto floor=FindTagFloor(stage,sample);
        if(!floor || std::abs(*floor-feet[1])>.5f)return false;
    }
    return true;
}

inline bool ClearTagEscape(uintptr_t stage,const TagPoint& start,const TagPoint& end){
    // The outgoing fighter can already be touching the wall. Test the
    // centerline out of contact, then check full body clearance at the end.
    for(float height:{.35f,1.f}){
        auto from=start,to=end;
        from[0]=std::lerp(start[0],end[0],.04f);
        from[2]=std::lerp(start[2],end[2],.04f);
        from[1]+=height;
        to[1]+=height;
        if(TagWallBetween(stage,from,to))return false;
    }
    return true;
}

inline float TagSafeTravel(uintptr_t stage,const TagPoint& start,const TagPoint& step,float distance){
    auto middle=start,end=start;
    for(size_t axis:{0u,2u}){
        middle[axis]+=step[axis]*distance*.5f;
        end[axis]+=step[axis]*distance;
    }
    const auto mid_floor=FindTagFloor(stage,middle),end_floor=FindTagFloor(stage,end);
    if(!mid_floor || !end_floor || !JStarsTag::ValidEntryHeight(*mid_floor,start[1]) ||
       !JStarsTag::ValidEntryHeight(*end_floor,start[1]))return 0.f;
    end[1]=*end_floor;
    return ClearTagLanding(stage,end) && ClearTagCorridor(stage,start,end)?distance:0.f;
}

inline NeutralTagPlacement PlanInwardTagStep(uintptr_t stage,const TagPose& anchor,const TagPose& entry){
    const float x=entry.position[0]-anchor.position[0],z=entry.position[2]-anchor.position[2];
    const float distance=std::hypot(x,z);
    const TagPoint inward{x/distance,0.f,z/distance,0.f};
    // The actor keeps their normal entry animation and facing. Its root can
    // move a short distance toward the open side if that route stays clear.
    const float travel=TagSafeTravel(stage,entry.position,inward,1.25f);
    return {entry,travel,true,inward};
}

inline std::optional<NeutralTagPlacement> FindInwardTagPlacement(
    uintptr_t stage,const TagPose& anchor,JStarsTag::Direction direction){
    if(!stage)return {};
    const float length=std::hypot(anchor.facing[0],anchor.facing[2]);
    const float fx=anchor.facing[0]/length,fz=anchor.facing[2]/length;
    const float side=direction==JStarsTag::Direction::Left?1.f:-1.f;
    const float sx=side*fz,sz=-side*fx;
    constexpr float diagonal=.70710678f;
    // Prefer the side away from the pressed direction, then try other angles
    // at the same distance before moving farther away.
    const std::array<std::array<float,2>,8> directions{{
        {sx,sz},{(sx+fx)*diagonal,(sz+fz)*diagonal},{(sx-fx)*diagonal,(sz-fz)*diagonal},
        {fx,fz},{-fx,-fz},{(-sx+fx)*diagonal,(-sz+fz)*diagonal},
        {(-sx-fx)*diagonal,(-sz-fz)*diagonal},{-sx,-sz}
    }};
    for(float distance:{1.5f,2.75f,4.f})for(const auto& [x,z]:directions){
        auto entry=anchor;
        entry.position[0]+=x*distance;
        entry.position[2]+=z*distance;
        const auto floor=FindTagFloor(stage,entry.position);
        if(!floor || !JStarsTag::ValidEntryHeight(*floor,anchor.position[1]))continue;
        entry.position[1]=*floor;
        if(ClearTagLanding(stage,entry.position) && ClearTagEscape(stage,anchor.position,entry.position))
            return PlanInwardTagStep(stage,anchor,entry);
    }
    return {};
}

inline std::optional<NeutralTagPlacement> PlanNeutralTagPlacement(
    uintptr_t stage,const TagPose& anchor,JStarsTag::Direction direction,float behind){
    if(!stage)return {};
    const auto try_side=[&](JStarsTag::Direction side)->std::optional<TagPose>{
        const auto position=JStarsTag::NeutralEntryPosition(anchor.position,anchor.facing,side,behind);
        if(!position)return {};
        const auto floor=FindTagFloor(stage,*position);
        if(!floor || !JStarsTag::ValidEntryHeight(*floor,anchor.position[1]))return {};
        TagPose entry{*position,anchor.facing};
        entry.position[1]=*floor;
        if(!ClearTagLanding(stage,entry.position) || !ClearTagCorridor(stage,anchor.position,entry.position))return {};
        return entry;
    };
    if(direction!=JStarsTag::Direction::Left && direction!=JStarsTag::Direction::Right)return {};
    const auto entry=try_side(direction);
    if(!entry){
        const auto opposite=direction==JStarsTag::Direction::Left?JStarsTag::Direction::Right:JStarsTag::Direction::Left;
        if(const auto mirrored=try_side(opposite))return PlanInwardTagStep(stage,anchor,*mirrored);
        return FindInwardTagPlacement(stage,anchor,direction);
    }
    const float length=std::hypot(anchor.facing[0],anchor.facing[2]);
    const TagPoint forward{anchor.facing[0]/length,0.f,anchor.facing[2]/length,0.f};
    return NeutralTagPlacement{*entry,TagSafeTravel(stage,entry->position,forward,TagEntryTravel),false,forward};
}

inline bool TagPoseSupported(uintptr_t stage,const TagPose& pose){
    if(!stage)return false;
    auto feet=pose.position;
    const auto floor=FindTagFloor(stage,feet);
    if(!floor || std::abs(feet[1]-*floor)>.3f)return false;
    feet[1]=*floor;
    return ClearTagLanding(stage,feet);
}

inline bool TagRetreatClear(uintptr_t stage,const TagPose& pose){
    if(!TagPoseSupported(stage,pose))return false;
    auto end=pose.position;
    const float length=std::hypot(pose.facing[0],pose.facing[2]);
    end[0]-=TagEntryTravel*pose.facing[0]/length;
    end[2]-=TagEntryTravel*pose.facing[2]/length;
    const auto floor=FindTagFloor(stage,end);
    if(!floor || !JStarsTag::ValidEntryHeight(*floor,pose.position[1]))return false;
    end[1]=*floor;
    return ClearTagBody(stage,end) && ClearTagCorridor(stage,pose.position,end);
}

inline bool TagLandingReachable(uintptr_t stage,const TagPose& anchor,const TagPose& landing){
    if(!TagPoseSupported(stage,landing))return false;
    const float dx=landing.position[0]-anchor.position[0],dz=landing.position[2]-anchor.position[2];
    return std::hypot(dx,dz)<.01f || ClearTagCorridor(stage,anchor.position,landing.position);
}

inline void SetNeutralTagMotion(TagTeamState& state,const NeutralTagPlacement& placement){
    const auto& facing=placement.pose.facing;
    const float length=std::hypot(facing[0],facing[2]);
    state.entry_facing={facing[0]/length,0.f,facing[2]/length,0.f};
    state.entry_direction=placement.motion;
    state.entry_origin=placement.pose.position;
    state.entry_travel=placement.travel;
}

inline void SetTagTargetExclusion(uintptr_t fighter,bool excluded){
    using SetFlag=void(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    // The native combat target check uses 13. The candidate list shared with
    // CPU targeting prunes flag 14 in its own update at 0x69850.
    Function<SetFlag>(0x52a570)(fighter,TagUntargetableFlag,int(excluded));
    Function<SetFlag>(0x52a570)(fighter,TagExcludeFromTargetListFlag,int(excluded));
}

inline constexpr int TagTrapHideReason=30;
inline void RefreshTagVisibility(uintptr_t transform){
    using TransformEvent=int(__attribute__((sysv_abi))*)(uintptr_t,const void*);
    alignas(16) std::array<int,14> message{};
    message[4]=9;
    Function<TransformEvent>(0x61c50)(transform,message.data());
}

inline void SetTagTrapBackground(size_t team,int actor,uintptr_t transform,bool active){
    using SetFlag=void(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    // The second transform mask hides the body without suspending its native
    // action and effect updates. The actor remains on the logical reserve seat.
    Function<SetFlag>(0x622d0)(transform,TagTrapHideReason,int(active));
    Function<SetFlag>(0x622a0)(transform,TagInactiveTransformReason,int(!active));
    tag_hidden_trap[team].store(active?actor:-1,std::memory_order_release);
    tag_teams[team].trap_wait=0;
    tag_teams[team].trap_started=false;
    RefreshTagVisibility(transform);
}

inline void WakeReservedJoseph(size_t team,int actor){
    if(tag_teams[team].suspended_actor!=actor || TagHiddenTrap(actor) ||
       Function<int(__attribute__((sysv_abi))*)(int)>(0x3cd40)(actor)!=40)return;
    const auto transform=TagTransform(actor);
    if(transform && Writable(transform+0x80,8) &&
       Read<uint32_t>(transform+0x80)==(1u<<TagInactiveTransformReason))
        SetTagTrapBackground(team,actor,transform,true);
}

struct TagReserveChange {
    uintptr_t transform;
    uintptr_t fighter;
    int actor;
    size_t team;
    bool reserve;
};

inline std::optional<TagReserveChange> PlanTagReserveChange(int actor,bool reserve,size_t team){
    const auto transform=TagTransform(actor);
    const auto fighter=TagFighterComponent(actor,6,0x7b1620);
    if(!transform || !fighter)return {};
    const auto node=Read<uintptr_t>(transform+0x10);
    const auto visibility=Read<uintptr_t>(transform+0x50);
    if(!node || !visibility || !Writable(transform+0x80,4) || !Writable(fighter+0x81,1) ||
       !Writable(node+0xc,4) || !Writable(visibility+8,8))return {};
    constexpr uint32_t reason=1u<<TagInactiveTransformReason;
    const auto reasons=Read<uint32_t>(transform+0x80);
    const int suspended_actor=tag_teams[team].suspended_actor;
    if(reserve ? suspended_actor!=-1 || (reasons&reason)!=0
               : suspended_actor!=actor || (reasons&~reason)!=0)return {};
    return TagReserveChange{transform,fighter,actor,team,reserve};
}

inline void NeutralizeTagInput(uintptr_t input);
inline void WriteTagStamina(uintptr_t fighter,JStarsTag::Stamina stamina){
    // This range is shorter than one page, so its endpoints cover exactly
    // the page or adjacent pages used by the status and stamina writes.
    if(!Writable(fighter+0x80,0x40))return;
    const std::array values{stamina.current,stamina.capacity};
    std::memcpy(reinterpret_cast<void*>(fighter+0xb8),values.data(),sizeof(values));
    auto status=TagNativeField<uint8_t>(fighter+0x80);
    status=(status&~0x40)|(stamina.broken?0x40:0);
    std::memcpy(reinterpret_cast<void*>(fighter+0x80),&status,1);
}
inline bool TagMovementActor(int actor){
    if(!tag_ready || actor<0)return false;
    for(const auto& pair:tag_step_pairs){
        const auto value=pair.load(std::memory_order_relaxed);
        if(actor+1==int(value&0xffff) || actor+1==int(value>>16)){
            const auto sample=SampleFighter(actor);
            return sample.action==JStarsTag::SidestepAction && sample.animation>=49 && sample.animation<=52;
        }
    }
    return false;
}
inline void ApplyTagReserveChange(const TagReserveChange& change,bool keep_off_target=false){
    using SetFlag=void(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    SetTagTargetExclusion(change.fighter,change.reserve || keep_off_target);
    if(tag_hidden_trap[change.team].load(std::memory_order_relaxed)==change.actor){
        Function<SetFlag>(0x622d0)(change.transform,TagTrapHideReason,0);
        tag_hidden_trap[change.team].store(-1,std::memory_order_relaxed);
        tag_teams[change.team].trap_wait=0;
        tag_teams[change.team].trap_started=false;
    }
    Function<SetFlag>(0x622a0)(change.transform,TagInactiveTransformReason,int(change.reserve));
    // Run the transform's normal visibility/suspension update immediately.
    // A suspended actor may miss the scheduler's broadcast until reactivated.
    RefreshTagVisibility(change.transform);
    tag_teams[change.team].suspended_actor=change.reserve?change.actor:-1;
    if(change.reserve){
        const auto controller=TagFighterComponent(change.actor,1,0x7b1e20);
        if(controller)NeutralizeTagInput(controller+0x200);
    }
}

inline bool SetTagReserve(size_t team,int actor,bool reserve,bool keep_off_target=false){
    const auto change=PlanTagReserveChange(actor,reserve,team);
    if(!change)return false;
    ApplyTagReserveChange(*change,keep_off_target);
    return true;
}

inline void NeutralizeTagInput(uintptr_t input){
    if(!Writable(input+0x1c,0x10) || !Writable(input+0x2e8,sizeof(DummyInput{}.axes)))return;
    const DummyInput neutral{};
    // +1c/+20 are current/previous held masks, +24/+28 the native edges.
    // The R3 collector reads +24 through controller vtable slot +50.
    std::memset(reinterpret_cast<void*>(input+0x1c),0,0x10);
    std::memcpy(reinterpret_cast<void*>(input+0x2e8),neutral.axes.data(),sizeof(neutral.axes));
}

inline void __attribute__((sysv_abi)) TagBurstCollect(void* object){
    const auto original=JStarsGuest::Cast<Unary>(tag_burst_collect_hook.Original());
    std::lock_guard lock(gate);
    const auto owner=reinterpret_cast<uintptr_t>(object);
    if(!tag_ready || !tag_roster || Read<uintptr_t>(base+0x7e5c18)!=owner ||
       Read<uintptr_t>(owner)!=base+0x7b3570 || !Writable(owner,0x154)){
        original(object);return;
    }
    const int team=Read<int>(owner+0x10);
    if(team<0 || team>=2 || (*tag_roster)[team].fighters[1]<0){original(object);return;}
    const auto& state=tag_teams[team];
    const auto& fighters=(*tag_roster)[team].fighters;
    const int leader=fighters[state.tag.Leader()];
    const auto active=TagFighterComponent(leader,1,0x7b1e20);
    const auto reserve=TagFighterComponent(fighters[state.tag.Reserve()],1,0x7b1e20);
    if(!active){original(object);return;}
    // Match the collector's own roster-slot lookup. Input sources, devices,
    // and fighter configuration fields can be inherited on a handoff.
    // The native confirmation bit is always indexed by the enumerated seat.
    using Team=const void*(__attribute__((sysv_abi))*)(int);
    using Slots=void(__attribute__((sysv_abi))*)(const void*,int*);
    using Controller=uintptr_t(__attribute__((sysv_abi))*)(int);
    const auto* native_team=Function<Team>(0x3cc50)(team);
    if(!native_team){original(object);return;}
    std::array<int,4> slots{-1,-1,-1,-1};
    Function<Slots>(0x8b810)(native_team,slots.data());
    int slot=-1;
    for(const int candidate:slots){
        if(candidate>=0 && candidate<6 && Function<Controller>(0x3b770)(candidate)==active){
            slot=candidate;
            break;
        }
    }
    if(slot<0){original(object);return;}
    if(reserve)NeutralizeTagInput(reserve+0x200);
    // 8ec80 compares popcount(+18) with the native team confirmation count.
    // Keep only the controlled fighter's roster bit and require one consent.
    const uint32_t mask=uint32_t{1}<<slot;
    auto ready=Read<uint32_t>(owner+0x18)&mask;
    constexpr int required=1;
    std::memcpy(reinterpret_cast<void*>(owner+0x18),&ready,sizeof(ready));
    std::memcpy(reinterpret_cast<void*>(owner+0x148+team*4),&required,sizeof(required));
    original(object);
    ready=Read<uint32_t>(owner+0x18)&mask;
    std::memcpy(reinterpret_cast<void*>(owner+0x18),&ready,sizeof(ready));
}

inline void __attribute__((sysv_abi)) TagLifecycleEvent(
    void* manager,int event,int source,int destination,const void* payload,uintptr_t auxiliary,uint64_t delay){
    using Dispatch=void(__attribute__((sysv_abi))*)(void*,int,int,int,const void*,uintptr_t,uint64_t);
    const auto descriptor=reinterpret_cast<uintptr_t>(payload);
    if(tag_ready && event==0x17 && destination>=0 && Readable(descriptor,8) &&
       Read<int>(descriptor+4)==93){
        std::lock_guard lock(gate);
        for(size_t team=0;tag_roster && team<tag_teams.size();++team)
            WakeReservedJoseph(team,destination);
    }
    // These native lifecycle broadcasts restore actor visibility for scripted
    // scenes. Wake a benched actor before its original event is delivered.
    if(tag_ready && (event==0x20 || event==0x3c || event==0x40)){
        std::lock_guard lock(gate);
        if(tag_roster){
            for(size_t team=0;team<tag_teams.size();++team){
                const int reserve=(*tag_roster)[team].fighters[tag_teams[team].tag.Reserve()];
                // 8b2e0 treats destination -1 as an all-components broadcast.
                if((destination==-1 || destination==reserve) && reserve>=0 &&
                   tag_teams[team].suspended_actor==reserve &&
                   SetTagReserve(team,reserve,false,true))tag_presentation_reserve[team]=true;
            }
        }
    }
    JStarsGuest::Cast<Dispatch>(tag_lifecycle_event_hook.Original())(
        manager,event,source,destination,payload,auxiliary,delay);
}

inline void UpdateTagPresentation(){
    if(!tag_ready || !tag_roster)return;
    bool finished=false;
    if(!TrainingTagBattle()){
        const auto result=Read<uintptr_t>(base+0x7e5d88);
        finished=Readable(result,0x10) && TagNativeField<int>(result+4)==1 && TagNativeField<int>(result+0xc)==1;
    }
    // Normal gameplay needs no presentation handoff. Only a match verdict or
    // a previously revealed reserve needs the scene/input/animation queries.
    if(!finished && !std::ranges::any_of(tag_presentation_reserve,[](bool value){return value;}))return;
    if(!BattleContainsClock(tag_clock))return;
    using Query=int(__attribute__((sysv_abi))*)();
    const bool gameplay=!finished && TagBattleInputOpen() &&
        !Function<Query>(0x427f0)() && !Function<Query>(0x42810)();
    for(size_t team=0;team<tag_teams.size();++team){
        const int reserve=(*tag_roster)[team].fighters[tag_teams[team].tag.Reserve()];
        if(reserve<0)continue;
        if(finished && tag_teams[team].suspended_actor==reserve &&
           SetTagReserve(team,reserve,false,true))tag_presentation_reserve[team]=true;
        if(gameplay && tag_presentation_reserve[team] && SetTagReserve(team,reserve,true))
            tag_presentation_reserve[team]=false;
    }
}

inline void RefreshTagOpponents(int active,int reserve,int opponent){
    if(opponent<0 || reserve<0)return;
    const auto component=TagFighterComponent(opponent,4,0x7b13c0);
    const auto combat=Read<uintptr_t>(component+0x28);
    if(Read<int>(combat+8)==opponent && Read<int>(combat+0xc)==reserve && Writable(combat+0xc,4))
        std::memcpy(reinterpret_cast<void*>(combat+0xc),&active,sizeof(active));
}

inline std::optional<JStarsTag::FighterMeters> TagMeters(int actor,uintptr_t* address){
    std::array<std::byte,JStarsTag::MeterComponentBytes> snapshot;
    const auto fighter=ReadTagComponent(base,actor,6,0x7b1620,snapshot);
    if(address)*address=fighter;
    if(!fighter)return {};
    return JStarsTag::ReadFighterMeters(snapshot);
}

#include "tag_cpu_runtime.hpp"

inline void PublishTagRoster(){
    const auto& red=(*tag_roster)[0].fighters;
    const auto& blue=(*tag_roster)[1].fighters;
    const auto& red_tag=tag_teams[0].tag;
    const auto& blue_tag=tag_teams[1].tag;
    const int red_active=red[red_tag.Leader()],red_reserve=red[red_tag.Reserve()];
    const int blue_active=blue[blue_tag.Leader()],blue_reserve=blue[blue_tag.Reserve()];
    PublishTagActors(red_active,red_reserve,blue_active,blue_reserve);
    RefreshTagOpponents(red_active,red_reserve,blue_active);
    RefreshTagOpponents(blue_active,blue_reserve,red_active);
    RefreshCpuTagRoster();
}

inline uintptr_t TagActorVoice(int actor){
    const auto fighter=TagFighterComponent(actor,6,0x7b1620);
    // 52a530 returns fighter+28. 3cde0 first translates a roster seat to an
    // actor; tag callers already have an actor and must not translate it again.
    if(!fighter)return 0;
    const auto bank=Read<uintptr_t>(fighter+0x50);
    return Readable(bank,0x18)?Read<uintptr_t>(bank+0x10):0;
}
inline int TagAudioActor(uintptr_t sound){
    if(!Readable(sound,0x30))return -1;
    const auto owner=Read<uintptr_t>(sound+0x10);
    if(!Readable(owner,0xc))return -1;
    const int actor=Read<int>(owner+8);
    const auto fighter=TagFighterComponent(actor,6,0x7b1620);
    return fighter && Read<uintptr_t>(fighter+0x10)==owner?actor:-1;
}
inline void ForgetTagNameVoice(uintptr_t voice){
    for(auto& name:tag_name_playback)if(name.voice==voice)name={};
}
inline int ProtectedTagNameActor(uintptr_t voice){
    if(!tag_ready || !Readable(voice,0x128))return -1;
    const auto stream=Read<uintptr_t>(voice+0x120);
    for(const auto& name:tag_name_playback)
        if(name.voice==voice && stream && name.stream==stream && TagSidestepDirection(name.actor) &&
           Readable(stream,0x50) && Read<uintptr_t>(stream+0x48)==voice)return name.actor;
    return -1;
}
inline bool (*suppress_voice_stop)() noexcept{};
inline void __attribute__((sysv_abi)) TagStopVoice(void* object){
    if(suppress_voice_stop&&suppress_voice_stop())return;
    std::lock_guard lock(gate);
    const int actor=ProtectedTagNameActor(reinterpret_cast<uintptr_t>(object));
    if(actor>=0){
        JStarsLatency::Record("tag_name_stop_held",actor,0,0);
        if(diagnostic_output && tag_voice_reports++<64)std::printf("JSTARS_TAG voice-stop-held actor=%d\n",actor);
        return;
    }
    JStarsGuest::Cast<Unary>(tag_voice_stop_hook.Original())(object);
}
inline void __attribute__((sysv_abi)) TagActionVoice(void* object,const void* descriptor){
    std::lock_guard lock(gate);
    using Start=void(__attribute__((sysv_abi))*)(void*,const void*);
    if(!tag_ready){JStarsGuest::Cast<Start>(tag_action_voice_hook.Original())(object,descriptor);return;}
    const int actor=TagAudioActor(reinterpret_cast<uintptr_t>(object));
    const auto row=reinterpret_cast<uintptr_t>(descriptor);
    const int action=Readable(row,0x14)?Read<int>(row+4):-1;
    if(tag_ready && actor>=0 && TagSidestepDirection(actor) && action==JStarsTag::SidestepAction){
        // 75880 selects BOTH sample (<500, via 75a70) and stream (>=500,
        // via 94100) action voices. Filtering 94100 alone misses grunts.
        // Phase sound effects/footsteps use a separate handler and stay native.
        JStarsLatency::Record("tag_action_voice_muted",actor,action,0);
        if(diagnostic_output && tag_voice_reports++<64)std::printf("JSTARS_TAG action-voice-muted actor=%d action=%d\n",actor,action);
        return;
    }
    if(actor>=0 && action>=23){
        const auto voice=TagActorVoice(actor);
        const bool protected_name=ProtectedTagNameActor(voice)>=0;
        ForgetTagNameVoice(voice);
        if(protected_name)Function<Unary>(0x94160)(reinterpret_cast<void*>(voice));
    }
    JStarsGuest::Cast<Start>(tag_action_voice_hook.Original())(object,descriptor);
}
inline bool TagBackstepVoice(const void* voice,int cue){
    // Teammate-name registry cues must survive even if a tag was requested
    // from an already active sidestep.
    if(!tag_ready || !voice || cue>=238)return false;
    for(const auto& pair:tag_step_pairs){
        const auto actors=pair.load(std::memory_order_relaxed);
        for(int actor:{int(actors&0xffff)-1,int(actors>>16)-1})
            if(actor>=0 && TagActorVoice(actor)==reinterpret_cast<uintptr_t>(voice) &&
               (cue==64 || cue==65 || TagMovementActor(actor)))return true;
    }
    return false;
}
inline void __attribute__((sysv_abi)) TagStreamVoice(void* voice,int cue,int flags,int priority){
    std::lock_guard lock(gate);
    // This entry handles voice streams only, not footsteps or other SE. The
    // tag pair and actual backstep clip must both match; regular steps pass.
    if(TagBackstepVoice(voice,cue))return;
    ForgetTagNameVoice(reinterpret_cast<uintptr_t>(voice));
    using Play=void(__attribute__((sysv_abi))*)(void*,int,int,int);
    JStarsGuest::Cast<Play>(tag_stream_voice_hook.Original())(voice,cue,flags,priority);
}
inline constexpr int TeammateNameCue(int character){return character<0?-1:character+(character<=199?238:80);}
inline void TagOutgoingNameCall(int outgoing,int incoming,bool replace_stream=false){
    using Character=int(__attribute__((sysv_abi))*)(int);
    const int character=Function<Character>(0x3cd40)(incoming);
    const auto voice=TagActorVoice(outgoing);
    if(character<0 || character>255 || !Readable(voice,0x128) || !Read<uintptr_t>(voice+0xf8))return;
    ForgetTagNameVoice(voice);
    // A normal sidestep enters through 74880/75860, which stop the native
    // action voice. Run this after BOTH entries, then retire the outgoing
    // actor's previous playlist: 93a30 would otherwise advance that playlist
    // and recycle the newly submitted name stream on the next audio update.
    // Attack-tag calls keep their already working playback path.
    if(replace_stream)Function<Unary>(0x94160)(reinterpret_cast<void*>(voice));
    // 93b80 -> 93d27/93dd0 is Tag-Attack Chance's name-call registry:
    // 238 + teammate character (80 + character for support IDs >199).
    // 94260 validates that cue in the outgoing character's current voice bank
    // and preserves the engine's stream priority, position, subtitles and mute.
    std::array<int16_t,25> row;row.fill(-1);row[0]=0;row[10]=0;
    row[15]=int16_t(TeammateNameCue(character));row[20]=0;
    using Play=void(__attribute__((sysv_abi))*)(uintptr_t,const void*,int,int,int,int);
    Function<Play>(0x94260)(voice,row.data(),0,row[15],0,0);
    const auto stream=Read<uintptr_t>(voice+0x120);
    if(stream)for(auto& name:tag_name_playback)if(name.actor<0){name={outgoing,voice,stream};break;}
    JStarsLatency::Record("tag_out_name_call",outgoing,incoming,row[15]);
    if(diagnostic_output)std::printf("JSTARS_TAG name-call outgoing=%d incoming=%d cue=%d kind=%s stream=%llx\n",
        outgoing,incoming,row[15],replace_stream?"normal":"assist",static_cast<unsigned long long>(stream));
}

inline bool ArmLocalTagRound(const char*& stage){
    const int players=tag_players.load(std::memory_order_relaxed);
    const bool training=TrainingTagBattle();
    tag_team_controllers={-1,-1};
    std::array<std::optional<TagReserveChange>,2> benches;
    for(size_t team=0;team<tag_teams.size();++team){
        const auto& fighters=(*tag_roster)[team].fighters;
        if(fighters[1]<0)continue;
        auto& state=tag_teams[team];
        state.cpu_controlled=NativeCpuTagPair(team,fighters[0],fighters[1]);
        if(JStarsGalleryReplay::timeline.Current()==JStarsGalleryReplay::Status::Recording)
            JStarsGalleryReplay::timeline.RecordCpuTeam(team,state.cpu_controlled);
        const bool controlled=JStarsGalleryReplayInput::SimulatedOnline()?
            (TrainingInputRole(fighters[0]).route==2 || TrainingInputRole(fighters[1]).route==2):team<size_t(players);
        if(state.cpu_controlled){
            stage="cpu-meters-and-pose";
            const auto leader=TagMeters(fighters[0]),reserve=TagMeters(fighters[1]);
            if(!leader || !reserve || reserve->health.current<=0 ||
               !JStarsTag::PlanMeterHandoff(leader->health,leader->stamina,reserve->stamina) ||
               !ReadTagPose(fighters[0]) || !ReadTagPose(fighters[1]))return false;
            state.stamina={leader->stamina,reserve->stamina};
            state.cpu_tag_wait=3*dummy_hz;
        }else if(training || controlled){
            auto ownership=ReadTagOwnership(team,fighters[0],fighters[1],&stage);
            int active=0;
            if(!ownership || !JStarsTag::PlanLocalOwnershipHandoff(ownership->state,JStarsGalleryReplayInput::SimulatedOnline(),
                JStarsGalleryReplay::timeline.Playing())){
                ownership=ReadTagOwnership(team,fighters[1],fighters[0],&stage);
                active=1;
            }
            if(!ownership || !JStarsTag::PlanLocalOwnershipHandoff(ownership->state,JStarsGalleryReplayInput::SimulatedOnline(),
                JStarsGalleryReplay::timeline.Playing()) ||
               !state.tag.AdoptLeader(active))return false;
            stage="meters";
            const auto leader=TagMeters(fighters[0]),reserve=TagMeters(fighters[1]);
            if(!leader || !reserve || reserve->health.current<=0 ||
               !JStarsTag::PlanMeterHandoff(leader->health,leader->stamina,reserve->stamina))return false;
            stage="fighter-pose";
            if(!ReadTagPose(fighters[0]) || !ReadTagPose(fighters[1]))return false;
            state.stamina={leader->stamina,reserve->stamina};
            state.local_slot_field=ownership->local_slot;
            state.original_local_slot=ownership->state.player_roster_slot;
            tag_team_controllers[team]=ownership->local_player;
        }
        stage=team==0?"red-reserve-suspension":"blue-reserve-suspension";
        benches[team]=PlanTagReserveChange(fighters[tag_teams[team].tag.Reserve()],true,team);
        if(!benches[team])return false;
    }
    // Publish both sides before waking native camera or targeting callbacks.
    PublishTagRoster();
    for(const auto& bench:benches)
        if(bench)ApplyTagReserveChange(*bench);
    // Setup can sample native CPU slots before this round is armed. Remove
    // only the fighters actually benched; simultaneous teammates stay usable
    // by CPU Controlled and the recording route.
    if(training)for(const auto& bench:benches)if(bench){
        for(auto& actor:cpu_fighters)if(actor==bench->actor)actor=-1;
        for(auto& actor:controllable_cpu_ids)if(actor==bench->actor)actor=-1;
    }
    std::printf("JSTARS_TAG neutral-ready players=%d\n",players);
    std::fflush(stdout);
    return true;
}

inline std::array<int,2> TagOpponentLocks(size_t team,int outgoing);
inline void RefreshTagLockTransferPending();

inline bool StartLocalNeutralTag(size_t team,int leader,int reserve,JStarsTag::Direction direction,
                                 const char*& stage){
    auto& state=tag_teams[team];
    stage="sidestep-actions";
    const auto steps=ReadTagNeutralSidesteps(leader,reserve);
    if(!steps)return false;
    stage="fighter-pose";
    const auto anchor=ReadTagPose(leader);
    const auto original=ReadTagPose(reserve);
    if(!anchor || !original)return false;
    stage="stage-placement";
    const auto geometry=TagStageGeometry();
    const auto placement=PlanNeutralTagPlacement(geometry,*anchor,direction,.75f);
    if(!placement)return false;
    stage="reserve-wakeup";
    const auto wake=PlanTagReserveChange(reserve,false,team);
    if(!wake)return false;
    const auto opponent_locks=TagOpponentLocks(team,leader);
    if(!PlaceTagFighter(reserve,placement->pose))return false;
    const bool hold_exit=!TagRetreatClear(geometry,*anchor);
    const bool boundary=placement->moved_inward || placement->travel==0.f || hold_exit;
    stage="sidestep-dispatch";
    const bool finish_beam=FriezaFinishingBeam(leader,SampleFighter(leader));
    state.transition=TagNeutralRun{{},*original,placement->pose,direction,boundary,finish_beam,opponent_locks};
    SetNeutralTagMotion(state,*placement);
    state.entry_frames=0;
    tag_entry_actor[team].store(reserve,std::memory_order_relaxed);
    tag_entry_transform[team].store(wake->transform,std::memory_order_relaxed);
    tag_no_push[team].store(reserve,std::memory_order_relaxed);
    tag_stationary_exit[team].store(hold_exit?leader:-1,std::memory_order_relaxed);
    tag_step_pairs[team].store((finish_beam?0u:uint32_t(leader+1))|(uint32_t(reserve+1)<<16),std::memory_order_relaxed);
    ApplyTagReserveChange(*wake,true);
    if(!DispatchTagSidesteps(*steps,finish_beam)){
        state.transition.reset();
        tag_step_pairs[team].store(0,std::memory_order_relaxed);
        ClearTagEntryMotion(team);
        PlaceTagFighter(reserve,*original);
        SetTagReserve(team,reserve,true);
        tag_no_push[team].store(-1,std::memory_order_relaxed);
        tag_stationary_exit[team].store(-1,std::memory_order_relaxed);
        return false;
    }
    RefreshTagLockTransferPending();
    TagOutgoingNameCall(leader,reserve,true);
    std::printf("JSTARS_TAG neutral-start player=%zu leader=%d reserve=%d inward=%d hold-exit=%d entry=%.3f,%.3f,%.3f travel=%.2f locks=%d,%d\n",
                team+1,leader,reserve,int(placement->moved_inward),int(hold_exit),
                double(placement->pose.position[0]),double(placement->pose.position[1]),
                double(placement->pose.position[2]),double(placement->travel),opponent_locks[0],opponent_locks[1]);
    std::fflush(stdout);
    return true;
}

inline void (*tag_target_inherited)(int actor,int target){};
struct TagTargetOutcome {
    int actor,target=-1;
    ~TagTargetOutcome(){if(tag_target_inherited)tag_target_inherited(actor,target);}
};

inline uintptr_t TagLockComponent(int actor){
    const auto component=TagFighterComponent(actor,12,0x7b1bf0);
    return Readable(component,0x340) && Writable(component,0x340)?component:0;
}

inline int RawTagLockCandidate(uintptr_t component){
    const auto head=Read<uintptr_t>(component+0x1f8);
    if(!Readable(head,0x18))return -1;
    const auto record=Read<uintptr_t>(head+0x10);
    return Readable(record,sizeof(int))?Read<int>(record):-1;
}

inline int TagLockCandidate(uintptr_t component){
    return ResolveTagTarget(component,RawTagLockCandidate(component));
}

inline bool SelectNativeTagLockCandidate(uintptr_t component,int desired,bool require_native_record){
    using Update=void(__attribute__((sysv_abi))*)(uintptr_t);
    const unsigned count=Read<unsigned>(component+0x208);
    if(count==0 || count>8)return false; // the native component owns eight nodes
    auto node=Read<uintptr_t>(component+0x1f8);
    unsigned rotations=0;
    for(;node && rotations<count;++rotations){
        if(!Readable(node,0x18))return false;
        const auto record=Read<uintptr_t>(node+0x10);
        if(!Readable(record,sizeof(int)))return false;
        const int candidate=Read<int>(record);
        if((require_native_record?candidate:ResolveTagTarget(component,candidate))==desired)break;
        node=Read<uintptr_t>(node+8);
    }
    if(!node || rotations==count)return false;
    // Rotate using the authored list operation: no foreign list nodes or raw
    // lock-bit writes, and the native timer/camera notification stays intact.
    for(unsigned n=0;n<rotations;++n)Function<Update>(0x69c10)(component);
    return (require_native_record?RawTagLockCandidate(component):TagLockCandidate(component))==desired;
}

inline bool RestoreNativeTagLock(uintptr_t component,int desired){
    using SetLock=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    using Update=void(__attribute__((sysv_abi))*)(uintptr_t);
    Function<Update>(0x69380)(component); // native candidate-list allocation/update
    Function<Update>(0x69850)(component); // native KO, team, range and hiding checks
    if(!SelectNativeTagLockCandidate(component,desired,false))return false;
    Function<SetLock>(0x692a0)(component,1);
    return Read<int>(component+0x28)!=0;
}

inline bool InheritTagTarget(int leader,int reserve){
    const auto outgoing=TagLockComponent(leader),incoming=TagLockComponent(reserve);
    if(!outgoing || !incoming || outgoing==incoming)return false;
    TagTargetOutcome outcome{reserve};
    const bool locked=Read<int>(outgoing+0x28)!=0;
    const int desired=locked?TagLockCandidate(outgoing):-1;
    using SetLock=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    // Clear a reserve's stale per-actor lock before native range/concealment
    // pruning; otherwise native locked-target retention can keep an old enemy.
    Function<SetLock>(0x692a0)(incoming,0);
    if(!locked || desired<0 || desired==leader || desired==reserve)return !locked;
    const bool inherited=RestoreNativeTagLock(incoming,desired);
    if(inherited)outcome.target=desired;
    return inherited;
}

inline bool HasTagOpponentLock(int actor,int target){
    const auto lock=TagLockComponent(actor);
    return lock && Read<int>(lock+0x28)!=0 &&
        (RawTagLockCandidate(lock)==target || TagLockCandidate(lock)==target);
}

inline std::array<int,2> TagOpponentLocks(size_t team,int outgoing){
    const size_t opponent=1-team;
    const auto& fighters=(*tag_roster)[opponent].fighters;
    std::array<int,2> players{fighters[tag_teams[opponent].tag.Leader()],-1};
    if(!RuntimeTagTeam(opponent)){
        const int partner=TeamFighters(int(opponent))[1];
        if(partner!=players[0])players[1]=partner;
    }
    for(auto& actor:players)
        if(!HasTagOpponentLock(actor,outgoing))actor=-1;
    return players;
}

struct TagTargetStatus {
    bool present{};
    unsigned exclusions{};
    bool Targetable()const{return present && !exclusions;}
};

inline TagTargetStatus ReadTagTargetStatus(int actor){
    const auto transform=TagTransform(actor);
    const auto fighter=TagFighterComponent(actor,6,0x7b1620);
    if(!transform || !fighter || Read<uint32_t>(transform+0x84) || (Read<uint8_t>(fighter+0x80)&(1u<<5)))return {};
    return {true,Read<uint16_t>(fighter+0x80)&((1u<<TagUntargetableFlag)|(1u<<TagExcludeFromTargetListFlag))};
}

inline bool TagOpponentTargetable(int actor){return ReadTagTargetStatus(actor).Targetable();}

inline bool RetargetTagOpponentLock(int actor,int incoming,bool freshly_refreshed=false){
    const auto lock=TagLockComponent(actor);
    if(!lock || actor==incoming || !TagOpponentTargetable(incoming))return false;
    using SetLock=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    using Update=void(__attribute__((sysv_abi))*)(uintptr_t);
    if(!freshly_refreshed)Function<Update>(0x69380)(lock);
    if(!SelectNativeTagLockCandidate(lock,incoming,true))return false;
    // Native pruning unlocks when it removes the head and uses a stricter
    // acquisition range when unlocked. Move the verified incoming row to
    // the head first and preserve the established lock through pruning.
    Function<SetLock>(0x692a0)(lock,1);
    if(!freshly_refreshed)Function<Update>(0x69850)(lock);
    if(!Read<int>(lock+0x28) || RawTagLockCandidate(lock)!=incoming)return false;
    if(tag_target_inherited)tag_target_inherited(actor,incoming);
    return true;
}

inline bool BridgeTagOpponentLock(uintptr_t lock,int outgoing,int incoming){
    if(RawTagLockCandidate(lock)!=outgoing || ResolveTagTarget(lock,outgoing)!=incoming)return false;
    // A mirror of the last perception list can still name the outgoing
    // actor during the swap. It will be removed by 69850 as untargetable,
    // which clears the lock before the incoming actor even has a row.
    if(!SelectNativeTagLockCandidate(lock,incoming,true)){
        constexpr size_t Nodes=0x228,NodeStride=0x18,RecordBase=0x30,RecordStride=0x38;
        const auto head=Read<uintptr_t>(lock+0x1f8);
        if(head<lock+Nodes || head>=lock+Nodes+8*NodeStride ||
           (head-lock-Nodes)%NodeStride!=0)return false;
        const auto record=Read<uintptr_t>(head+0x10);
        if(record!=lock+RecordBase+(head-lock-Nodes)/NodeStride*RecordStride ||
           !Writable(record,0x18))return false;
        // 68970 assigns each original node its own payload. Preserve the
        // links and all stock row fields while retargeting that owned node.
        // The next perception update replaces its cached geometry normally.
        std::memcpy(reinterpret_cast<void*>(record),&incoming,sizeof(incoming));
        // This flag belongs to the retired perception row. Keeping it on
        // a temporary replacement makes stock prune discard the new actor
        // before the next perception pass can add its real row.
        constexpr uint32_t reset=0;
        std::memcpy(reinterpret_cast<void*>(record+0x14),&reset,sizeof(reset));
    }
    // Restart the native retention window for the replacement target. This
    // gives normal range filtering a chance to receive its first sample.
    if(!Read<int>(lock+0x28)){
        using SetLock=void(__attribute__((sysv_abi))*)(uintptr_t,int);
        Function<SetLock>(0x692a0)(lock,1);
    }
    Function<Unary>(0x6a130)(reinterpret_cast<void*>(lock));
    return RawTagLockCandidate(lock)==incoming && Read<int>(lock+0x28)!=0;
}

inline bool TagPerceptionListsOpponent(int actor,int target){
    const auto perception=Read<uintptr_t>(base+0x7e5600);
    if(!Readable(perception,0x3b20))return false;
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto entries=Function<Lookup>(0x4f660)(perception,actor);
    const int count=Read<int>(entries);
    if(count<=0 || count>8 || !Readable(entries,4+size_t(count)*0x18))return false;
    using Find=int(__attribute__((sysv_abi))*)(uintptr_t,int);
    return Function<Find>(0x35b60)(entries,target)>=0;
}

inline bool TagLockReleaseRequested(int actor,uintptr_t component){
    const auto input=TagFighterComponent(actor,1,0x7b1e20);
    if(!input)return false;
    using Hold=int(__attribute__((sysv_abi))*)(uintptr_t,int);
    using Axis=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t);
    if(Read<int>(component+0x2c))return false; // L1 is still latched from acquiring the lock.
    const auto hold=Read<Hold>(base+0x7b1e20+0x38);
    const auto released=Read<Hold>(base+0x7b1e20+0x58);
    const auto axis=Read<Axis>(base+0x7b1e20+0x88);
    // The native L1 release check at 0x691a3 uses a longer hold in 60 FPS.
    if(hold && static_cast<unsigned>(hold(input,0xc))>Read<uint8_t>(base+0x691a5))return true;
    // A tap can rotate to an actual second opponent. The exiting and entering
    // records may both be present but resolve to the same logical target.
    const unsigned count=Read<unsigned>(component+0x208);
    if(released && Read<int>(component+0x28) && count>1 && count<=8 && released(input,0xc)){
        const int selected=TagLockCandidate(component);
        auto node=Read<uintptr_t>(component+0x1f8);
        for(unsigned i=0;i<count && Readable(node,0x18);++i){
            const auto record=Read<uintptr_t>(node+0x10);
            const int other=Readable(record,sizeof(int))?ResolveTagTarget(component,Read<int>(record)):-1;
            if(other>=0 && other!=selected && TagOpponentTargetable(other))return true;
            node=Read<uintptr_t>(node+8);
        }
    }
    if(!axis)return false;
    const auto look=Read<std::array<float,2>>(axis(input));
    return std::hypot(look[0],look[1])>=Read<float>(base+0x561b74);
}

inline void CheckNeutralTagOpponentLocks(std::array<int,2>& actors,int outgoing){
    for(auto& actor:actors){
        if(actor<0)continue;
        const auto lock=TagLockComponent(actor);
        // Native sorting/pruning can itself change or clear the head while
        // the reserve enters. The player input, not the transient head, ends
        // the original lock intent. Concealment and KO still end it.
        if(!lock || TagReserveSeat(actor) || TagLockReleaseRequested(actor,lock) ||
           !ReadTagTargetStatus(outgoing).present)actor=-1;
    }
}

inline void MergeNeutralTagOpponentLocks(std::array<int,2>& current,const std::array<int,2>& before){
    for(const int actor:before){
        if(actor<0 || std::ranges::find(current,actor)!=current.end())continue;
        if(const auto seat=std::ranges::find(current,-1);seat!=current.end())*seat=actor;
    }
}

enum class TagLockPass {Tick, Commit, BeforePrune, AfterPrune};
inline constexpr unsigned NeutralTagMotionTicks=24;

inline bool NeutralTagActorsMoving(size_t team,const TagOpponentLockTransfer& transfer){
    return tag_entry_actor[team].load(std::memory_order_relaxed)==transfer.incoming ||
           tag_teams[team].retreating_actor==transfer.outgoing;
}

inline void ServiceTagOpponentLock(TagOpponentLockTransfer& transfer,TagLockPass pass=TagLockPass::Tick,size_t team=0){
    if(transfer.actor<0)return;
    const auto& [actor,outgoing,incoming,component,updates,neutral,confirmed]=transfer;
    if(pass==TagLockPass::Tick)++transfer.updates;
    const bool moving=neutral && updates<NeutralTagMotionTicks && NeutralTagActorsMoving(team,transfer);
    const auto active=tag_active_pair.load(std::memory_order_relaxed);
    if((incoming+1!=int(active&0xfff) && incoming+1!=int((active>>24)&0xfff)) ||
       TagReserveSeat(actor) || TagLockComponent(actor)!=component){transfer={};return;}
    const int selected=RawTagLockCandidate(component);
    const bool locked=Read<int>(component+0x28)!=0;
    if(TagLockReleaseRequested(actor,component)){transfer={};return;}
    if(!neutral && locked && selected>=0 && selected!=outgoing && selected!=incoming){
        std::printf("JSTARS_TAG opponent-lock selection-changed actor=%d outgoing=%d incoming=%d selected=%d\n",
                    actor,outgoing,incoming,selected);
        transfer={};return;
    }
    const auto status=ReadTagTargetStatus(incoming);
    if(!status.Targetable()){
        // A fighter can still carry the entry exclusion before the native
        // sidestep settles. Wait for admission without locking an excluded actor.
        if(moving && status.present)return;
        if(!locked || selected==outgoing || selected==incoming){
            using SetLock=void(__attribute__((sysv_abi))*)(uintptr_t,int);
            Function<SetLock>(0x692a0)(component,0);
            if(tag_target_inherited)tag_target_inherited(actor,-1);
        }
        transfer={};
        return;
    }
    const bool fresh=TagPerceptionListsOpponent(actor,incoming);
    const bool already_transferred=locked && selected==incoming;
    const bool after_prune=pass==TagLockPass::AfterPrune;
    if(after_prune && fresh && (already_transferred || RetargetTagOpponentLock(actor,incoming,true))){
        if(!confirmed){
            if(already_transferred && tag_target_inherited)tag_target_inherited(actor,incoming);
            std::printf("JSTARS_TAG opponent-lock actor=%d outgoing=%d incoming=%d\n",actor,outgoing,incoming);
            JStarsLatency::Record("tag_opponent_lock",actor,incoming,1);
            transfer.confirmed=true;
        }
        // Neutral tags overlap two native sidesteps. A fresh row can still
        // be followed by an outgoing-only refresh until both finish.
        if(!moving)transfer={};
        return;
    }
    if(!after_prune && !already_transferred){
        if(selected==outgoing && BridgeTagOpponentLock(component,outgoing,incoming)){
            if(tag_target_inherited)tag_target_inherited(actor,incoming);
        }else if(fresh){
            RetargetTagOpponentLock(actor,incoming,pass==TagLockPass::BeforePrune);
        }
    }
    const unsigned limit=(neutral?NeutralTagMotionTicks:0u)+std::max(1u,dummy_hz/4u);
    if(pass==TagLockPass::Tick && updates>=limit){
        std::printf("JSTARS_TAG opponent-lock %s actor=%d outgoing=%d incoming=%d selected=%d locked=%d perception=%d\n",
                    already_transferred?"unconfirmed":"unavailable",actor,outgoing,incoming,selected,int(locked),int(fresh));
        JStarsLatency::Record("tag_opponent_lock",actor,incoming,0);
        transfer={};
    }
}

inline void RefreshTagLockTransferPending(){
    const auto pending=std::ranges::any_of(tag_opponent_locks,[](const auto& team){
        return std::ranges::any_of(team,[](const auto& transfer){return transfer.actor>=0;});
    });
    const bool neutral=std::ranges::any_of(tag_teams,[](const auto& state){
        return state.transition && std::ranges::any_of(state.transition->opponent_locks,[](int actor){return actor>=0;});
    });
    tag_lock_transfer_pending.store(pending || neutral,std::memory_order_relaxed);
}

inline void PreserveNeutralOpponentLock(size_t team,uintptr_t component){
    auto& state=tag_teams[team];
    if(!tag_roster || !state.transition)return;
    const auto& fighters=(*tag_roster)[team].fighters;
    const int leader=fighters[state.tag.Leader()],reserve=fighters[state.tag.Reserve()];
    const auto owner=Read<uintptr_t>(component+0x10);
    if(!owner)return;
    const int actor=Read<int>(owner+8);
    auto& actors=state.transition->opponent_locks;
    const auto intent=std::ranges::find(actors,actor);
    if(actor<0 || intent==actors.end())return;
    const auto status=ReadTagTargetStatus(leader);
    if(TagReserveSeat(actor) || !status.present || TagLockReleaseRequested(actor,component)){
        *intent=-1;
        return;
    }
    if(!status.Targetable() || (Read<int>(component+0x28) && RawTagLockCandidate(component)==leader))return;
    // The native candidate list was just refreshed. Keep a real outgoing
    // row selected, or repoint its reserve alias before normal pruning.
    if(BridgeTagOpponentLock(component,reserve,leader)){
        if(tag_target_inherited)tag_target_inherited(actor,leader);
    }else RetargetTagOpponentLock(actor,leader,true);
}

inline void TransferTagLockOnPrune(uintptr_t component,TagLockPass pass){
    std::lock_guard lock(gate);
    for(size_t team=0;team<tag_opponent_locks.size();++team){
        if(pass==TagLockPass::BeforePrune)PreserveNeutralOpponentLock(team,component);
        for(auto& transfer:tag_opponent_locks[team])if(transfer.component==component)
            ServiceTagOpponentLock(transfer,pass,team);
    }
    RefreshTagLockTransferPending();
}

inline void __attribute__((noinline,sysv_abi)) PruneTagTargets(void* component){
    // Native 690c0 has just added the latest perception rows. Replace the
    // tagged-out head here before the first prune and camera update.
    const bool native=tag_lock_transfer_pending.load(std::memory_order_relaxed) &&
        reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x690d7;
    if(native)TransferTagLockOnPrune(reinterpret_cast<uintptr_t>(component),TagLockPass::BeforePrune);
    JStarsGuest::Cast<Unary>(tag_target_prune_hook.Original())(component);
    if(native)TransferTagLockOnPrune(reinterpret_cast<uintptr_t>(component),TagLockPass::AfterPrune);
}

inline void PublishTagHandoff(size_t team,int outgoing,int incoming,const std::array<int,2>& locked_opponents,
                              bool neutral=false){
    PublishTagRoster();
    for(size_t seat=0;seat<locked_opponents.size();++seat){
        const int actor=locked_opponents[seat];
        if(actor<0)continue;
        const auto component=TagLockComponent(actor);
        if(!component)continue;
        auto& transfer=tag_opponent_locks[team][seat];
        transfer={actor,outgoing,incoming,component,0,neutral};
        ServiceTagOpponentLock(transfer,TagLockPass::Commit,team);
    }
    RefreshTagLockTransferPending();
}

inline bool CommitLocalTagHandoff(size_t team,int leader,int reserve,bool place_adjacent,
                                  std::array<int,2>& locked_opponents){
    auto& state=tag_teams[team];
    const bool cpu=NativeCpuTagPair(team,leader,reserve);
    const auto ownership=cpu?std::nullopt:ReadTagOwnership(team,leader,reserve);
    const auto route=ownership?JStarsTag::PlanLocalOwnershipHandoff(ownership->state,JStarsGalleryReplayInput::SimulatedOnline(),
                JStarsGalleryReplay::timeline.Playing()):std::nullopt;
    if(!cpu && !route)return false;
    const auto outgoing=TagFighterComponent(leader,6,0x7b1620);
    const auto incoming=TagFighterComponent(reserve,6,0x7b1620);
    if(!Writable(incoming,JStarsTag::MeterComponentBytes))return false;
    const auto from=Span(outgoing,JStarsTag::MeterComponentBytes);
    auto to=Span(incoming,JStarsTag::MeterComponentBytes);
    const auto first=JStarsTag::ReadFighterMeters(from);
    const auto second=JStarsTag::ReadFighterMeters(to);
    if(!first || !second || !Writable(outgoing+0x81,1))return false;
    const auto saved=second->stamina;
    const auto anchor=ReadTagPose(leader);
    const auto entry=ReadTagPose(reserve);
    if(!anchor || !entry || (place_adjacent && !state.transition))return false;
    const auto geometry=TagStageGeometry();
    const bool grounded=TagGrounded(leader);
    const bool hold_exit=tag_stationary_exit[team].load(std::memory_order_relaxed)==leader ||
                         !grounded || !TagRetreatClear(geometry,*anchor);
    bool boundary=hold_exit;
    std::optional<NeutralTagPlacement> placement;
    if(place_adjacent){
        boundary|=state.transition->boundary_entry;
        if(!TagPoseSupported(geometry,*entry)){
            // A native contact can nudge the reserve late in the animation.
            // Reuse its verified entrance while preserving the active clip.
            auto entrance=state.transition->entrance;
            if(!TagPoseSupported(geometry,entrance))return false;
            entrance.facing=entry->facing;
            placement=NeutralTagPlacement{entrance,0.f,false,state.entry_direction};
            boundary=true;
        }else if(!boundary){
            placement=PlanNeutralTagPlacement(geometry,*anchor,state.transition->direction,0.f);
            if(!placement || placement->moved_inward || placement->travel==0.f){
                // Keep the checked, already animated entrance near a wall.
                // There is no second teleport or action change at handoff.
                placement.reset();
                boundary=true;
            }
        }
    }else if(!TagGrounded(reserve) || !TagLandingReachable(geometry,*anchor,*entry)){
        if(!grounded)return false;
        placement=FindInwardTagPlacement(geometry,*anchor,JStarsTag::Direction::Right);
        if(!placement)return false;
        placement->pose.facing=entry->facing;
        boundary=true;
    }
    // Observe the lock before ownership and visibility mutations can trigger
    // native camera or targeting callbacks for either actor.
    locked_opponents=TagOpponentLocks(team,leader);
    if(place_adjacent)MergeNeutralTagOpponentLocks(locked_opponents,state.transition->opponent_locks);
    if(placement && !PlaceTagFighter(reserve,placement->pose))return false;
    if(!JStarsTag::CommitMeterHandoff(from,to,*first,*second,saved))return false;
    if(!cpu && !CommitTagOwnership(team,*route)){
        const std::array units{second->health.current,second->health.recoverable,second->health.maximum,
                               second->stamina.current,second->stamina.capacity};
        std::memcpy(to.data()+JStarsTag::HealthOffset,units.data(),sizeof(units));
        auto& flags=to[JStarsTag::StatusOffset];
        flags=(flags&~JStarsTag::StaminaBreak)|(second->stamina.broken?JStarsTag::StaminaBreak:std::byte{});
        return false;
    }
    if(place_adjacent && placement)SetNeutralTagMotion(state,*placement);
    state.stamina[state.tag.Leader()]=first->stamina;
    if(int(team)==TrainingPlayerTeam() && TrainingTagBattle()){
        player_fighter=reserve;
        if(spawn_ids[0]==leader)spawn_ids[0]=reserve;
    }
    if(cpu && TrainingTagBattle() && int(team)!=TrainingPlayerTeam()){
        cpu_fighters[0]=reserve;controllable_cpu_ids[0]=reserve;
        if(DummyBehaviorRecovers(cpu_behaviors[0]))cpu_activity[0]={};
        training_opponent_primary=reserve;
        if(spawn_ids[1]==leader)spawn_ids[1]=reserve;
    }else if(route){
        const int player=(TrainingTagBattle() || JStarsNetworkInput::enabled)?tag_team_controllers[team]:int(team);
        if(player>=0 && player<2)tag_expected_panel[player].store(route->after.player_roster_slot,std::memory_order_relaxed);
    }
    state.retreating_actor=leader;
    state.retreat_frames=0;
    state.retreat_started=place_adjacent;
    state.finishing_beam=place_adjacent && state.transition->finish_beam;
    tag_stationary_exit[team].store(hold_exit?leader:-1,std::memory_order_relaxed);
    tag_no_push[team].store(leader,std::memory_order_relaxed);
    SetTagTargetExclusion(outgoing,true);
    SetTagTargetExclusion(incoming,false);
    // Shared by neutral and attack-assist handoffs on either team. Only run
    // after ownership succeeds and the incoming actor is targetable/on field.
    InheritTagTarget(leader,reserve);
    if(cpu){
        if(const auto camera=ReadCpuTagCamera(leader,reserve)){
            TransferTagFollowCamera(camera->components,camera->follow,camera->reserve,
                leader,reserve,true,false,camera->manual);
            std::printf("JSTARS_TAG cpu-camera-owner team=%zu outgoing=%d incoming=%d\n",team+1,leader,reserve);
        }
    }
    if(boundary){
        const auto& to=placement?placement->pose.position:entry->position;
        state.boundary_actor=reserve;
        state.boundary_ticks=0;
        std::printf("JSTARS_TAG %s-boundary player=%zu hold-exit=%d repositioned=%d from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f\n",
                    place_adjacent?"neutral":"assist",team+1,int(hold_exit),int(placement.has_value()),
                    double(anchor->position[0]),double(anchor->position[1]),double(anchor->position[2]),
                    double(to[0]),double(to[1]),double(to[2]));
    }
    std::printf("JSTARS_TAG %s-commit player=%zu leader=%d reserve=%d frames=%u hp=%d stamina=%d locks=%d,%d\n",
                place_adjacent?"neutral":"assist",team+1,reserve,leader,
                place_adjacent?JStarsTag::NeutralHandoffTimer::HandoffFrame:0u,first->health.current,saved.current,
                locked_opponents[0],locked_opponents[1]);
    return true;
}

struct TagAssistPose {
    alignas(16) std::array<float,4> position,rotation;
};

inline int ReadTagAssistTarget(int caller,int cpu_target=-1){
    if(cpu_target>=0)return cpu_target;
    const auto targeting=TagFighterComponent(caller,12,0x7b1bf0);
    return Readable(targeting,0x200) && Read<int>(targeting+0x28)!=0 ? TagLockCandidate(targeting) : -1;
}

inline std::optional<TagAssistPose> ReadTagAssistPose(int caller,int cpu_target=-1){
    const auto transform=TagTransform(caller);
    if(!transform)return {};
    // L2 Support at 0x558f0 starts at the caller's full position and angles.
    // The skill graph then applies its authored entry movement. Only yaw
    // gets a target-relative correction, via the game's own helper.
    TagAssistPose pose{Read<std::array<float,4>>(transform+0x90),
                       Read<std::array<float,4>>(transform+0xc0)};
    const int target=ReadTagAssistTarget(caller,cpu_target);
    if(target>=0 && TagTransform(target)){
        alignas(16) std::array<float,4> correction{};
        using TargetAngles=int(__attribute__((sysv_abi))*)(float*,int,int);
        if(Function<TargetAngles>(0x404c0)(correction.data(),caller,target))
            pose.rotation[1]+=correction[1];
    }
    const auto finite=[](float value){return std::isfinite(value);};
    if(!std::ranges::all_of(pose.position,finite) ||
       !std::ranges::all_of(pose.rotation,finite))return {};
    return pose;
}

inline bool PlaceTagAssist(int actor,const TagAssistPose& pose){
    const auto transform=PlaceTagPosition(actor,pose.position);
    if(!transform)return false;
    Function<WriteTagVector>(0x625b0)(transform,pose.rotation.data());
    return true;
}

inline bool tsuna_front_assist{};
inline bool TsunaFrontAssist(int actor,int action){
    using Character=int(__attribute__((sysv_abi))*)(int);
    return tsuna_front_assist && action==JStarsTsunaSpecials::SupportUpCircle &&
           static_cast<unsigned>(actor)<JStarsMotionProbe::battle_entity_slots &&
           Function<Character>(0x3cd40)(actor)==JStarsTsunaSpecials::CharacterId;
}

inline std::optional<TagPoint> TsunaFrontAssistPosition(int caller){
    const auto anchor=ReadTagPose(caller);
    const auto stage=TagStageGeometry();
    if(!anchor || !stage)return {};
    const float length=std::hypot(anchor->facing[0],anchor->facing[2]);
    const bool grounded=TagGrounded(caller);
    for(float distance:{1.5f,1.f,.5f}){
        auto entry=anchor->position;
        entry[0]+=anchor->facing[0]*distance/length;
        entry[2]+=anchor->facing[2]*distance/length;
        if(grounded){
            const auto floor=FindTagFloor(stage,entry);
            if(!floor || !JStarsTag::ValidEntryHeight(*floor,anchor->position[1]))continue;
            entry[1]=*floor;
        }
        if(ClearTagBody(stage,entry) && ClearTagCorridor(stage,anchor->position,entry))return entry;
    }
    return {};
}

inline std::optional<TagAssistPose> ReadCharacterTagAssistPose(int caller,int incoming,int action,int cpu_target){
    auto pose=ReadTagAssistPose(caller,cpu_target);
    if(pose && TsunaFrontAssist(incoming,action)){
        if(const auto position=TsunaFrontAssistPosition(caller))pose->position=*position;
    }
    return pose;
}

inline void __attribute__((sysv_abi)) PositionNativeTsunaAssist(const void* support,int caller){
    using Actor=int(__attribute__((sysv_abi))*)(const void*);
    if(!support || Read<uintptr_t>(reinterpret_cast<uintptr_t>(support))!=base+0x7b1520)return;
    const auto actor=Function<Actor>(0x8a3a0)(support);
    const int action=109+Read<int>(reinterpret_cast<uintptr_t>(support)+0x28);
    if(!TsunaFrontAssist(actor,action))return;
    JStarsTsunaSpecials::SetAssistTarget(actor,ReadTagAssistTarget(caller));
    if(const auto position=TsunaFrontAssistPosition(caller))
        PlaceTagPosition(actor,*position);
}

inline void PrepareTsunaAssistPlacement(uintptr_t address,size_t size){
    using namespace JStarsGalleryReplayNative::Detail;
    using JStarsGalleryReplayNative::Bytes;
    constexpr size_t at=0x55a6e, resume=0x55a7d;
    auto before=JStarsMods::Hex("4889dfe82a4903004c8db5f0feffff");
    Verify(address,size,at,before);
    Bytes adapter;
    const auto call=[&](uintptr_t target){
        Append(adapter,JStarsMods::Hex("ff1502000000eb08"));
        const auto* bytes=reinterpret_cast<const unsigned char*>(&target);
        adapter.insert(adapter.end(),bytes,bytes+sizeof(target));
    };
    // Native L2 has copied the caller's position and adjusted yaw. Use its
    // live support component (rbx) and calling actor (r14d) before the action
    // descriptor is built, then resume the original support dispatch.
    Append(adapter,JStarsMods::Hex("4889df4489f6"));
    call(JStarsGuest::Address(&PositionNativeTsunaAssist));
    Append(adapter,JStarsMods::Hex("4889df"));
    call(address+0x8a3a0);
    Append(adapter,JStarsMods::Hex("4c8db5f0feffff"));
    Append(adapter,Jump(address+resume));
    const auto jump=Jump(Executable(adapter));
    Bytes after(before.size(),0x90);
    std::copy(jump.begin(),jump.end(),after.begin());
    JStarsMods::plan.patches.push_back({"replus:tsuna-assist-front",at,std::move(before),std::move(after)});
    tsuna_front_assist=true;
}

inline bool StartLocalAssistTag(size_t team,int leader,int reserve,JStarsTag::AssistSkill skill){
    auto& state=tag_teams[team];
    if(!prepare_tag_assist || !start_tag_assist || !query_tag_assist || !stop_tag_assist ||
       !ReadTagSidestepGroups(leader))return false;
    const bool cpu=NativeCpuTagPair(team,leader,reserve);
    const auto ownership=cpu?std::nullopt:ReadTagOwnership(team,leader,reserve);
    const auto first=TagMeters(leader),second=TagMeters(reserve);
    const auto ai=cpu?TagCpuAi(leader):0;
    const int cpu_target=ai?CpuTagTarget(ai):-1;
    const auto entrance=ReadCharacterTagAssistPose(leader,reserve,skill.action,cpu_target);
    const auto original=ReadTagPose(reserve);
    const auto wake=PlanTagReserveChange(reserve,false,team);
    if((!cpu && (!ownership || !JStarsTag::PlanLocalOwnershipHandoff(ownership->state,JStarsGalleryReplayInput::SimulatedOnline(),
                JStarsGalleryReplay::timeline.Playing()))) ||
       !first || !second || first->health.current<=0 || second->health.current<=0 ||
       !entrance || !original || !wake || !prepare_tag_assist(reserve,skill))return false;
    if(!PlaceTagAssist(reserve,*entrance)){
        stop_tag_assist(reserve);
        return false;
    }
    state.assist=TagTeamState::AssistRun{skill,*original};
    tag_no_push[team].store(reserve,std::memory_order_relaxed);
    ApplyTagReserveChange(*wake,true);
    const auto input=TagFighterComponent(reserve,1,0x7b1e20);
    if(input)NeutralizeTagInput(input+0x200);
    const bool tsuna=TsunaFrontAssist(reserve,skill.action);
    if(tsuna)JStarsTsunaSpecials::SetAssistTarget(reserve,ReadTagAssistTarget(leader,cpu_target));
    if(!start_tag_assist(reserve,skill)){
        if(tsuna)JStarsTsunaSpecials::SetAssistTarget(reserve,-1);
        stop_tag_assist(reserve);
        PlaceTagFighter(reserve,*original);
        SetTagReserve(team,reserve,true);
        tag_no_push[team].store(-1,std::memory_order_relaxed);
        state.assist.reset();
        return false;
    }
    TagOutgoingNameCall(leader,reserve);
    std::printf("JSTARS_TAG assist-start player=%zu leader=%d reserve=%d skill=%d action=%d\n",
                team+1,leader,reserve,skill.asset,skill.action);
    return true;
}

inline void CancelLocalAssistTag(size_t team,int leader,int reserve,const char* reason){
    auto& state=tag_teams[team];
    if(stop_tag_assist)stop_tag_assist(reserve);
    if(state.assist)PlaceTagFighter(reserve,state.assist->reserve_pose);
    if(state.suspended_actor!=reserve)SetTagReserve(team,reserve,true);
    tag_no_push[team].store(-1,std::memory_order_relaxed);
    state.tag.Tick(true,false,false,false);
    state.assist.reset();
    PublishTagRoster();
    std::printf("JSTARS_TAG assist-cancel player=%zu leader=%d reserve=%d reason=%s\n",
                team+1,leader,reserve,reason);
}

inline std::optional<JStarsTag::SidestepRequest> ReadAssistTagExit(int leader){
    const auto current=SampleFighter(leader);
    if(!JStarsTag::AssistHandoffReady(true,TagGrounded(leader),current.action,current.animation))return {};
    const auto model=TagFighterComponent(leader,3,0x7b1340);
    // Queued model and actor transitions may be observed on different ticks.
    // Neither one may still be executing the outgoing attack.
    if(!model || Read<int>(model+0x594)!=current.action)return {};
    const auto groups=ReadTagSidestepGroups(leader);
    using Row=uintptr_t(__attribute__((sysv_abi))*)(int,int);
    const auto row=Function<Row>(0x3e780)(leader,JStarsTag::SidestepAction);
    if(!groups || Read<int>(row)!=JStarsTag::SidestepAction)return {};
    return JStarsTag::SidestepRequest{leader,groups->backward,JStarsTag::BackwardSidestepClip,row};
}

inline void DispatchAssistTagExit(size_t team,const JStarsTag::SidestepRequest& step){
    using Describe=void(__attribute__((sysv_abi))*)(void*,int,int,uintptr_t,const void*,float,float);
    using Event=void(__attribute__((sysv_abi))*)(int,int,int,const void*,uintptr_t,uint64_t);
    alignas(16) std::array<std::byte,0xa0> descriptor{};
    Function<Describe>(0x34be0)(descriptor.data(),step.actor,0,step.row,nullptr,1.f,0.f);
    ClearTagEntryMotion(team);
    // Only the outgoing fighter is assigned a movement direction. The new
    // playable fighter keeps its own arena transform and receives no tag-in.
    tag_step_pairs[team].store(uint32_t(step.actor+1),std::memory_order_relaxed);
    const auto meter=TagMeters(step.actor);
    Function<Event>(0x3c730)(0x17,step.actor,step.actor,descriptor.data(),0,0);
    if(meter)WriteTagStamina(TagFighterComponent(step.actor,6,0x7b1620),meter->stamina);
}

inline std::array<int,3> NativeIdleStaminaRates(int actor,bool broken_stamina=true){
    using Row=uintptr_t(__attribute__((sysv_abi))*)(int,int);
    // Same lookup used by 34be0 to populate descriptor+90. Avoid constructing
    // an action/animation descriptor every bench tick.
    const auto rates=Function<Row>(0x3f460)(actor,0);
    std::array<int,8> rate_values;
    if(!ReadBattleField(rates,0,rate_values))return {};
    const int gain=rate_values[6],capacity=rate_values[7];
    if(gain<0 || gain>2000 || capacity<0 || capacity>2000)return {};
    if(!broken_stamina)return {gain*100,capacity*100,0};
    const auto defaults=Function<Row>(0x3e240)(actor,-1);
    std::array<int,5> default_rates;
    const int broken=ReadBattleField(defaults,0,default_rates)?default_rates[4]:0;
    return {gain*100,capacity*100,broken>=0&&broken<=2000?broken*100:0};
}
inline void RecoverTagReserve(size_t team,int reserve){
    auto& state=tag_teams[team];
    if(state.suspended_actor!=reserve || TagHiddenTrap(reserve) || state.assist || state.transition || state.retreating_actor>=0)return;
    if(enabled && TrainingTagBattle() && resource_settings.Shows(ResourceOption::Stamina))return;
    uintptr_t fighter{};
    const auto meter=TagMeters(reserve,&fighter);
    if(!meter || meter->health.current<=0 || JStarsBurstTypes::StaminaLocked(reserve) ||
       JStarsBurstTypes::StaminaBurstPenalty(reserve,reinterpret_cast<const void*>(fighter))==
           JStarsBurstTypes::StaminaPenalty::DelayedPassive)return;
    if(!meter->stamina.broken && meter->stamina.current>=JStarsTag::LevelOneStamina){
        state.stamina[state.tag.Reserve()]=meter->stamina;return;
    }
    using Maximum=int(__attribute__((sysv_abi))*)(uintptr_t);
    int limit=200000;
    if(meter->stamina.broken){
        const auto table=TagNativeField<uintptr_t>(fighter);
        uintptr_t get_max{};
        if(!ReadBattleField(table,0xd8,get_max) || !get_max)return;
        limit=JStarsGuest::Cast<Maximum>(get_max)(fighter);
    }
    // Suspended actors have no live action-rate producer. Derive passive
    // recovery from the authored idle action, not zero/stale charge rates.
    const auto rates=NativeIdleStaminaRates(reserve,meter->stamina.broken);
    const int multiplier=JStarsBurstTypes::ActiveType(reserve)==JStarsBurstTypes::Type::Friendship?3:1;
    const auto recovered=JStarsTag::RecoverReserveStamina(meter->stamina,rates[0]*multiplier/2,
        rates[1]/2,rates[2]/2,limit,dummy_hz);
    if(recovered!=meter->stamina)WriteTagStamina(fighter,recovered);
    state.stamina[state.tag.Reserve()]=recovered;
}

inline bool AdvanceTagCooldown(JStarsTag::TagState& state,unsigned hz,bool handoff_complete=true){
    if(!handoff_complete)return false;
    const bool was_full=state.CooldownFraction()>=1.f;
    state.AdvanceCooldown(hz);
    return !was_full && state.CooldownFraction()>=1.f;
}
inline void TagCooldownReadyVoice(size_t team,int actor){
    if(team>=tag_teams.size() || actor<0 || tag_teams[team].cpu_controlled)return;
    using Character=int(__attribute__((sysv_abi))*)(int);
    const int character=Function<Character>(0x3cd40)(actor);
    const int clip=Function<Character>(0x107270)(character);
    if(character<0 || clip<0)return;
    using Manager=uintptr_t(__attribute__((sysv_abi))*)();
    const auto manager=Function<Manager>(0x2ebbb0)();
    const auto channel=Read<uintptr_t>(manager+0x10+team*sizeof(uintptr_t));
    const auto table=Read<uintptr_t>(channel);
    const auto play=Read<uintptr_t>(table+0xe0);
    if(!manager || !channel || !table || play<base || play>=base+0x550000)return;
    // Same bank, character-to-cue lookup, channel and priority as Character
    // Select's confirmation at 10fd58..10fdcc. Native audio owns the stream.
    using Voice=void(__attribute__((sysv_abi))*)(uintptr_t,int,int,int,int,int);
    JStarsGuest::Cast<Voice>(play)(channel,1,character,clip,0,7);
}
inline std::optional<JStarsTag::Direction> NextCpuTag(size_t team,int leader,int reserve,bool friendship){
    using namespace JStarsTag;
    auto& state=tag_teams[team];
    if(!state.cpu_controlled)return {};
    if(state.cpu_tag_wait){--state.cpu_tag_wait;return {};}
    state.cpu_tag_wait=std::max(1u,dummy_hz/3);
    if(TrainingTagBattle()){
        const int slot=TrainingCpuSlot(leader);
        if((slot>=0 && (cpu_behaviors[slot]!=DummyBehavior::Cpu || (controlled_cpus.load()&(1u<<slot)))) ||
           (leader==TrainingTapeActor() && dummy_tape.Mode()!=TapeMode::Idle))return {};
    }
    const auto ai=TagCpuAi(leader);
    const int stars=ai?CpuTagStars(TagNativeField<int>(ai+0x30)):0;
    const auto fighter=SampleFighter(leader);
    if(stars<2 || !NativeCpuTagPair(team,leader,reserve) ||
       !AssistHandoffReady(true,TagGrounded(leader),fighter.action,fighter.animation))return {};
    const auto target=CpuTagTarget(ai);
    const auto first=TagMeters(leader),second=TagMeters(reserve);
    if(target<0 || !first || !second || first->health.current<=0 || second->health.current<=0 ||
       second->stamina.broken)return {};
    const bool neutral=state.tag.CooldownReady(Direction::Left,friendship);
    const bool tired=first->stamina.broken || first->stamina.current<LevelOneStamina/3;
    const bool prefer_attack=!state.cpu_last_tag_attack;
    bool up=false,down=false;
    if(stars>=3 && !tired && (prefer_attack || !neutral)){
        const auto origin=ReadTagPose(leader),opponent=ReadTagPose(target);
        if(origin && opponent && std::hypot(origin->position[0]-opponent->position[0],
                                           origin->position[2]-opponent->position[2])<=15.f){
            up=ReadTagAssistSkill(reserve,Direction::Up).has_value();
            down=ReadTagAssistSkill(reserve,Direction::Down).has_value();
            // Save the full meter for the next attack when one is available.
            // Spending each half bar would otherwise starve this branch.
            if((up || down) && !state.tag.CooldownReady(Direction::Up,friendship))return {};
        }
    }
    const auto command=CpuTagCommand(stars,neutral,up,down,prefer_attack,state.cpu_next_second_skill);
    if(command)JStarsLatency::Record("cpu_tag_requested",leader,stars,int(*command));
    return command;
}

inline void UpdateLocalTag(size_t team,std::optional<JStarsTag::Direction> direction){
    using namespace JStarsTag;
    auto& state=tag_teams[team];
    const auto& fighters=(*tag_roster)[team].fighters;
    if(fighters[1]<0)return;
    // Recover only after the handoff and successful reserve deactivation.
    // Evaluate before retirement cleanup: the first recovery step belongs to
    // the following gameplay update, after the outgoing actor has despawned.
    const bool handoff_complete=!state.transition && !state.assist && state.retreating_actor<0;
    if(TrainingTagBattle() && resource_settings.Shows(ResourceOption::TagCooldown))state.tag.ResetCooldown();
    const bool cooldown_ready=AdvanceTagCooldown(state.tag,dummy_hz,handoff_complete);
    const int leader=fighters[state.tag.Leader()],reserve=fighters[state.tag.Reserve()];
    if(state.boundary_actor==leader){
        const auto frame=++state.boundary_ticks;
        if(frame==1 || frame==3 || frame==8){
            const auto pose=ReadTagPose(leader);
            const auto physics=TagFighterComponent(leader,9,0x7b1780);
            if(pose && physics){
                const auto sweep=Read<TagPoint>(physics+0x180);
                const auto sample=SampleFighter(leader);
                std::printf("JSTARS_TAG boundary-contact player=%zu actor=%d frame=%u action=%d:%d flags=%02x pose=%.3f,%.3f,%.3f sweep=%.3f,%.3f,%.3f\n",
                            team+1,leader,frame,sample.action,sample.animation,unsigned(Read<uint8_t>(physics+0x80)),
                            double(pose->position[0]),double(pose->position[1]),double(pose->position[2]),
                            double(sweep[0]),double(sweep[1]),double(sweep[2]));
                std::fflush(stdout);
            }
        }
        if(frame>=8)state.boundary_actor=-1;
    }
    if(state.suspended_actor==reserve &&
       Function<int(__attribute__((sysv_abi))*)(int)>(0x3cd40)(reserve)==40){
        const auto model=TagFighterComponent(reserve,3,0x7b1340);
        const bool invoking=SampleFighter(reserve).action==93 || (model && Read<int>(model+0x594)==93);
        if(invoking)WakeReservedJoseph(team,reserve);
        if(invoking)state.trap_started=true;
        else if(TagHiddenTrap(reserve) && (state.trap_started || ++state.trap_wait>=dummy_hz)){
            if(const auto transform=TagTransform(reserve))SetTagTrapBackground(team,reserve,transform,false);
        }
    }
    RecoverTagReserve(team,reserve);
    if(cooldown_ready)TagCooldownReadyVoice(team,reserve);
    if(!state.transition && tag_entry_actor[team].load(std::memory_order_relaxed)==leader &&
       (++state.entry_frames>=NeutralTagMotionTicks || SampleFighter(leader).action!=SidestepAction))ClearTagEntryMotion(team);
    if(!state.transition && state.retreating_actor<0 &&
       tag_stationary_exit[team].load(std::memory_order_relaxed)==leader &&
       SampleFighter(leader).action!=SidestepAction)tag_stationary_exit[team].store(-1,std::memory_order_relaxed);
    if(state.retreating_actor>=0){
        const auto retreat=SampleFighter(state.retreating_actor);
        if(!state.finishing_beam && retreat.action==SidestepAction)state.retreat_started=true;
        const bool finished=state.finishing_beam ? retreat.action>=0 && retreat.action!=89 :
            (state.retreat_started && retreat.action!=SidestepAction) || ++state.retreat_frames>=NeutralTagMotionTicks;
        if(finished &&
           SetTagReserve(team,state.retreating_actor,true)){
            state.retreating_actor=-1;
            state.finishing_beam=false;
            tag_no_push[team].store(-1,std::memory_order_relaxed);
            tag_stationary_exit[team].store(-1,std::memory_order_relaxed);
            tag_step_pairs[team].store(0,std::memory_order_relaxed);
        }
    }
    if(auto& assist=state.assist;assist){
        const auto current=SampleFighter(leader);
        const auto first=TagMeters(leader),second=TagMeters(reserve);
        const bool hit=IsHitReaction(current.action);
        const auto progress=query_tag_assist?query_tag_assist(reserve):AssistProgress::Failed;
        ++assist->ticks;
        const bool timed_out=(!assist->finished && assist->ticks>dummy_hz*30u) ||
            (!assist->finished && progress==AssistProgress::Starting && assist->ticks>dummy_hz/2u);
        if(hit || !first || !second || first->health.current<=0 || second->health.current<=0 ||
           current.action<0 || progress==AssistProgress::Failed || timed_out){
            CancelLocalAssistTag(team,leader,reserve,hit?"outgoing-hitstun":timed_out?"timeout":"unavailable");
            return;
        }
        if(progress==AssistProgress::Playing && advance_tag_assist)
            advance_tag_assist(reserve,assist->ticks);
        if(progress==AssistProgress::Finished && !assist->finished){
            assist->finished=true;assist->ticks=0;
            std::printf("JSTARS_TAG assist-finished player=%zu reserve=%d skill=%d\n",
                        team+1,reserve,assist->skill.asset);
        }
        if(assist->finished){
            if(state.tag.CurrentPhase()!=JStarsTag::Phase::Assist){
                CancelLocalAssistTag(team,leader,reserve,"state");return;
            }
            const auto exit=ReadAssistTagExit(leader);
            if(!exit)return;
            // Preserve a usable assist landing and the outgoing sidestep.
            std::array<int,2> locked_opponents{-1,-1};
            const bool committed=CommitLocalTagHandoff(team,leader,reserve,false,locked_opponents);
            state.tag.FinishAssistSwitch(committed);
            if(!committed){CancelLocalAssistTag(team,leader,reserve,"handoff");return;}
            DispatchAssistTagExit(team,*exit);
            stop_tag_assist(reserve);
            assist.reset();
            PublishTagHandoff(team,leader,reserve,locked_opponents);
            std::fflush(stdout);
        }
        return;
    }
    if(auto& run=state.transition;run){
        CheckNeutralTagOpponentLocks(run->opponent_locks,leader);
        const auto first=SampleFighter(leader);
        const bool hit=IsHitReaction(first.action);
        bool entry_valid=false;
        if(first.action>=0 && !hit){
            if(const auto pose=ReadTagPose(reserve)){
                const float distance=std::hypot(pose->position[0]-run->entrance.position[0],
                                                pose->position[2]-run->entrance.position[2]);
                entry_valid=ValidEntryHeight(pose->position[1],run->entrance.position[1]) &&
                            distance<=TagEntryTravel+.15f;
            }
        }
        const auto command=state.tag.Tick(hit,entry_valid,false,run->timer.Advance());
        if(command!=Command::Cancel && command!=Command::SwitchLeader)return;
        std::array<int,2> locked_opponents{-1,-1};
        const bool committed=command==Command::SwitchLeader &&
            CommitLocalTagHandoff(team,leader,reserve,true,locked_opponents);
        if(command==Command::SwitchLeader)state.tag.FinishSwitch(committed);
        if(committed){
            PublishTagHandoff(team,leader,reserve,locked_opponents,true);
        }else{
            ClearTagEntryMotion(team);
            const auto second=SampleFighter(reserve);
            PlaceTagFighter(reserve,run->reserve_pose);
            if(state.suspended_actor!=reserve)SetTagReserve(team,reserve,true);
            tag_no_push[team].store(-1,std::memory_order_relaxed);
            PublishTagRoster();
            std::printf("JSTARS_TAG neutral-cancel player=%zu leader=%d action=%d:%d reserve-action=%d:%d frames=%u stage=%d\n",
                        team+1,leader,first.action,first.animation,second.action,second.animation,run->timer.Frames(),int(command));
        }
        tag_step_pairs[team].store(0,std::memory_order_relaxed);
        run.reset();
        RefreshTagLockTransferPending();
        std::fflush(stdout);
        return;
    }
    state.tag.Tick(false,true,false,false);
    if(state.retreating_actor>=0 || (!direction && !state.cpu_controlled))return;
    const bool friendship=JStarsBurstTypes::ActiveType(leader)==JStarsBurstTypes::Type::Friendship;
    const bool replaying=JStarsGalleryReplay::timeline.Playing();
    const bool cpu_request=replaying?state.cpu_controlled:!direction.has_value();
    if(cpu_request && !replaying)direction=NextCpuTag(team,leader,reserve,friendship);
    if(!direction)return;
    if(JStarsGalleryReplay::timeline.Current()==JStarsGalleryReplay::Status::Recording)
        JStarsGalleryReplay::timeline.RecordTag(team,uint8_t(*direction)+1);
    if(SeiyaTagLocked(leader,SampleFighter(leader)))return;
    if(*direction==Direction::Up || *direction==Direction::Down){
        if(!state.tag.CooldownReady(*direction,friendship))return;
        const auto skill=ReadTagAssistSkill(reserve,*direction);
        const auto current=SampleFighter(leader);
        if(skill && current.action>=0 && state.tag.Request(*direction,TagGrounded(leader),
            IsHitReaction(current.action),true,*direction==Direction::Up?1:2,friendship)!=Command::None){
            const bool started=StartLocalAssistTag(team,leader,reserve,*skill);
            state.tag.Started(started);
            if(started && cpu_request){
                state.cpu_last_tag_attack=true;
                state.cpu_next_second_skill=*direction==Direction::Up;
                state.cpu_tag_wait=2*dummy_hz;
            }
            if(started && JStarsBurstTypes::image && unsigned(reserve)<JStarsBurstTypes::ActorSlots)
                JStarsBurstTypes::tag_attack_owner[reserve].store(unsigned(leader+1),std::memory_order_relaxed);
            if(!started)std::printf("JSTARS_TAG assist-unavailable player=%zu reserve=%d skill=%d\n",
                                   team+1,reserve,skill->asset);
        }
        std::fflush(stdout);
        return;
    }
    if(!state.tag.CooldownReady(*direction,friendship))return;
    std::printf("JSTARS_TAG neutral-input direction=%d leader=%d reserve=%d\n",int(*direction),leader,reserve);
    const auto current=SampleFighter(leader);
    const bool grounded=TagGrounded(leader);
    if(state.tag.Request(*direction,grounded,IsHitReaction(current.action),true,0,friendship)==Command::StartSidesteps){
        const char* stage=nullptr;
        const bool started=StartLocalNeutralTag(team,leader,reserve,*direction,stage);
        state.tag.Started(started);
        if(started && cpu_request){state.cpu_last_tag_attack=false;state.cpu_tag_wait=2*dummy_hz;}
        if(!started)std::printf("JSTARS_TAG neutral-start-rejected stage=%s leader=%d action=%d:%d\n",
                                stage,leader,current.action,current.animation);
    }else if(!grounded || IsHitReaction(current.action)){
        std::printf("JSTARS_TAG neutral-blocked leader=%d action=%d:%d grounded=%d\n",
                    leader,current.action,current.animation,int(grounded));
    }
    std::fflush(stdout);
}

inline TrainingToolFrame ReadTrainingToolFrame(){
    if(!tools_requested.load())return {};
    // Presentation must never wait for the simulation's native CPU/action
    // routines. An unavailable optional diagnostic frame can be skipped.
    std::unique_lock lock(gate,std::try_to_lock);
    if(!lock.owns_lock())return {};
    if(session.phase()!=Phase::Battle || !session.Owns(token))return {};
    auto frame=tool_capture_token==token?tool_frame:TrainingToolFrame{};
    frame.settings=tool_settings;
    return frame;
}
inline TapeMode ActiveDummyTape(){
    return dummy_tape_status.load(std::memory_order_relaxed);
}

inline void ObserveTrainingPerformance(){
    if(!JStarsStageFrameProfile::enabled || !session.Owns(token) || session.phase()!=Phase::Battle)return;
    // State transitions label the existing bounded CPU/GPU timing windows.
    // No input frames or per-tick status lines are written to disk.
    const unsigned camera=free_camera_enabled.load(std::memory_order_relaxed);
    const unsigned tape=unsigned(dummy_tape.Mode());
    const unsigned tools=tools_requested.load(std::memory_order_relaxed);
    const unsigned controlled=controlled_cpus.load(std::memory_order_relaxed);
    const unsigned speed=unsigned(tool_settings.speed);
    const unsigned hud=HudVisibilityMask(hud_settings);
    const unsigned stamina=unsigned(resource_settings.stamina);
    const unsigned health=unsigned(training_health[0].mode)|(unsigned(training_health[1].mode)<<4);
    const unsigned debug_views=unsigned(tool_settings.hitboxes)|(unsigned(tool_settings.action_states)<<1);
    const std::array state{camera,tape,tools,controlled,speed,hud,resource_settings.mask,stamina,health,debug_views};
    static std::optional<std::array<unsigned,10>> last;
    static unsigned reports=0;
    static uint64_t observed_generation=~uint64_t{};
    const auto generation=JStarsStageFrameProfile::map_generation.load(std::memory_order_relaxed);
    if(generation!=observed_generation){observed_generation=generation;last.reset();reports=0;}
    if(last==state || reports>=128)return;
    last=state;++reports;
    JStarsDualView::PerformanceRecord(
        "JSTARS_TRAINING_STATE map=%d free_camera=%u tape=%u tools=%u speed=%u controlled=%u hud_mask=%u "
        "resource_mask=%u stamina_mode=%u health_modes=%u debug_views=%u timing=state_transition\n",
        JStarsStagePerfContext::map_id.load(std::memory_order_relaxed),camera,tape,tools,speed,controlled,hud,
        resource_settings.mask,stamina,health,debug_views);
}

inline uint64_t GalleryStateHash(){
    uint64_t value=14695981039346656037ull;
    const auto add=[&](uint32_t word){value=(value^word)*1099511628211ull;};
    for(int team=0;team<2;++team){
        for(const int actor:TeamFighters(team)){
            add(static_cast<uint32_t>(GalleryActorKey(actor)));
            if(actor<0)continue;
            const auto action=SampleFighter(actor);
            add(static_cast<uint32_t>(action.action));add(static_cast<uint32_t>(action.animation));
            if(const auto meters=TagMeters(actor)){
                add(static_cast<uint32_t>(meters->health.current));
                add(static_cast<uint32_t>(meters->health.recoverable));
                add(static_cast<uint32_t>(meters->health.maximum));
                add(static_cast<uint32_t>(meters->stamina.current));
                add(static_cast<uint32_t>(meters->stamina.capacity));
                add(meters->stamina.broken);
            }
            if(const auto transform=TagTransform(actor)){
                const auto pose=Read<std::array<float,4>>(transform+0x90);
                for(size_t n=0;n<3;++n)add(pose[n]==0.f?0:std::bit_cast<uint32_t>(pose[n]));
            }
        }
        if(tag_ready && tag_roster){
            const auto& state=tag_teams[team];
            add(static_cast<uint32_t>(state.tag.Leader()));
            add(static_cast<uint32_t>(state.tag.CurrentPhase()));
            add(static_cast<uint32_t>(GalleryActorKey(state.suspended_actor)));
            add(std::bit_cast<uint32_t>(state.tag.CooldownFraction()));
        }
    }
    return value?value:1;
}

inline JStarsOnlineMatchTrace::Burst TraceVictoryBurst(){
    const auto gauge=Read<uintptr_t>(base+0x7e5c18);
    if(!Readable(gauge,0x148) || Read<uintptr_t>(gauge)!=base+0x7b3570)return {};
    return {Read<int>(gauge+8),Read<int>(gauge+0x10),Read<int>(gauge+0x140),Read<int>(gauge+0x144),
            Read<uint32_t>(gauge+0x18),Read<uint32_t>(gauge+0x2c)};
}

inline bool BeginOnlineMatchTrace(uint64_t tick){
    using ActorForSlot=int(__attribute__((sysv_abi))*)(int,int);
    using Character=int(__attribute__((sysv_abi))*)(int);
    using Descriptor=const void*(__attribute__((sysv_abi))*)(int);
    std::array<JStarsOnlineMatchTrace::Fighter,6> roster;
    const std::array teams{TeamFighters(0),TeamFighters(1)};
    for(unsigned seat=0;seat<roster.size();++seat){
        const int actor=Function<ActorForSlot>(0x3b740)(static_cast<int>(seat),0);
        if(actor<0 || (std::ranges::find(teams[0],actor)==teams[0].end() &&
                       std::ranges::find(teams[1],actor)==teams[1].end()))continue;
        auto& fighter=roster[seat];
        const auto pose=SampleFighter(actor);
        fighter.actor=actor;
        fighter.route=TrainingInputRole(actor).route;
        fighter.action=pose.action;
        fighter.animation=pose.animation;
        fighter.character=Function<Character>(0x3cd40)(actor);
        const auto selected=reinterpret_cast<uintptr_t>(Function<Descriptor>(0x3ccb0)(actor));
        if(Readable(selected,0x48))fighter.type=Read<int>(selected+0x44);
        if(const auto meters=TagMeters(actor)){
            fighter.health=meters->health.current;
            fighter.recoverable=meters->health.recoverable;
            fighter.stamina=meters->stamina.current;
        }
        if(const auto transform=TagTransform(actor)){
            const auto position=Read<std::array<float,4>>(transform+0x90);
            for(unsigned axis=0;axis<fighter.position.size();++axis)
                fighter.position[axis]=position[axis]==0.f?0:std::bit_cast<uint32_t>(position[axis]);
        }
    }
    return JStarsOnlineMatchTrace::match.Begin(tick,roster,TraceVictoryBurst());
}

inline void __attribute__((sysv_abi)) TrainingBattleTick(void* scheduler){
    const auto original=JStarsGuest::Cast<Unary>(battle_tick_hook.Original());
    BattleToken sample_token;
    bool advanced_tags=false;
    uint64_t online_match_hash=0;
    std::optional<JStarsStageFrameProfile::Scope> pre_timing(std::in_place,JStarsStageFrameProfile::TrainingPre);
    {
        std::lock_guard lock(gate);
        ObserveTrainingPerformance();
        const bool recovery_guard=std::ranges::any_of(cpu_activity,[](const auto& state){return state.recovery.phase!=RecoveryGuard::Phase::Idle;});
        const bool reset_guard=std::ranges::any_of(reset_neutral_ticks,[](unsigned n){return n!=0;});
        using Flag=int(__attribute__((sysv_abi))*)(int);
        using Query=int(__attribute__((sysv_abi))*)();
        using SceneQuery=int(__attribute__((sysv_abi))*)(void*);
        const auto native_tick=[&](){
            return Function<SceneQuery>(0x16890)(scheduler) && !Function<Flag>(0x3c5a0)(0);
        };
        const auto tape_tick=[&](){
            // 37250 clears the native replay cursor before publishing
            // actor inputs on a restart. Tag dispatch precedes that call.
            return Read<int>(reinterpret_cast<uintptr_t>(scheduler)+0x50)?
                uint64_t{0}:Read<uint64_t>(base+0x7e5a88);
        };
        namespace gallery=JStarsGalleryReplay;
        const bool trace_match=gallery::enabled && JStarsNetworkInput::enabled && JStarsOnlineMatchTrace::Enabled() &&
            JStarsOnlineMatchTrace::match.frames<JStarsOnlineMatchTrace::Match::FrameLimit;
        const bool gallery_sampling=gallery::timeline.Participates();
        if(gallery_sampling || trace_match){
            if(native_tick() && !Function<Flag>(0x3c5a0)(1) && Function<Query>(0x3c5e0)()){
                RefreshGalleryActorKeys();
                const auto tick=tape_tick();
                if(trace_match && BeginOnlineMatchTrace(tick))online_match_hash=GalleryStateHash();
                if(gallery_sampling){
                    if(tick>std::numeric_limits<uint32_t>::max())gallery::timeline.Fail("native replay tick overflow");
                    else gallery::timeline.BeginTick(static_cast<uint32_t>(tick),
                        online_match_hash?online_match_hash:GalleryStateHash());
                }
            }else if(gallery_sampling)gallery::timeline.SuspendSampling();
        }
        const auto gallery_status=gallery::timeline.Current();
        if(gallery_status==gallery::Status::InvalidPlayback || gallery_status==gallery::Status::CompletedPlayback){
            // The native tape limit uses the same exit request to leave the
            // battle and return to Gallery.
            using Exit=int*(__attribute__((sysv_abi))*)();
            if(auto* exit=Function<Exit>(0x9d9c0)())*exit=0x10;
            return;
        }
        const int players=tag_players.load(std::memory_order_relaxed);
        if(players && !tag_roster && BattleContainsClock(tag_clock) && native_tick() && Function<Query>(0x3c5e0)()){
            const auto red=TeamFighters(0),blue=TeamFighters(1);
            tag_roster=ResolveRuntimeTagRoster({red,blue},TrainingTagBattle());
            if(tag_roster){
                std::printf("JSTARS_TAG roster red=%d,%d,%d,%d blue=%d,%d,%d,%d\n",
                    red[0],red[1],red[2],red[3],blue[0],blue[1],blue[2],blue[3]);
                std::fflush(stdout);
            }
        }
        tool_scheduler=scheduler;tool_tick_skipped=false;
        const bool tools_active=tools_requested.load();
        if((tools_active || dummy_tape_running.load() || controlled_cpus.load() || recovery_guard || reset_guard) && CurrentBattleContainsClock()){
            const bool right=tool_settings.speed==TrainingSpeed::FrameStep &&
                             read_step_input && read_step_input();
            const bool active=native_tick() && session.phase()==Phase::Battle &&
                              Function<Query>(0x3c5e0)();
            JStarsLatency::training_step_owns_dpad_right=active &&
                tool_settings.speed==TrainingSpeed::FrameStep;
            if(tool_capture_token!=token){
                tool_cadence={};tool_cadence.right_down=right;
                tool_frame={};tool_capture_token=token;
            }
            const bool advance=tool_cadence.Allow(tool_settings.speed,right,active);
            if(active && !advance){tool_tick_skipped=true;return;}
            if(active && recovery_guard)for(auto& state:cpu_activity)state.recovery.Advance();
            if(active)for(auto& ticks:reset_neutral_ticks)if(ticks)--ticks;
            if(active && dummy_tape_running.load()){
                const auto previous=dummy_tape.Mode();
                dummy_tape.BeginTick();
                dummy_tape_running=dummy_tape.Mode()!=TapeMode::Idle;
                dummy_tape_status=dummy_tape.Mode();
                if(previous==TapeMode::Recording && dummy_tape.Mode()==TapeMode::Idle)SaveTrainingPreferences();
                if(auto input=dummy_tape.ForDummy();input && input->tag>=0 && input->tag<4 &&
                   (dummy_tape.Mode()!=TapeMode::Recording || !TrainingTapeControlled()))
                    if(const int team=TrainingDummyTagTeam();team>=0)tag_pending_directions[team]=JStarsTag::Direction(input->tag);
            }
            if(active && tools_active){
                sample_token=token;
                tool_capture.settings=tool_settings;
                tool_capture.fighters={};
                tool_capture.attack_count=0;
                capture_attack_shapes=tool_settings.hitboxes;
            }
        }else{
            if(tool_capture_token.owner){
                tool_cadence={};
                tool_capture_token={};
            }
            JStarsLatency::training_step_owns_dpad_right=false;
        }
        if(enabled && std::ranges::any_of(cpu_behaviors,[](auto behavior){return DummyBehaviorUsesDrill(behavior) || DummyBehaviorRecovers(behavior);}) && cpu_roster_token==token &&
           session.phase()==Phase::Battle && session.Owns(token) && native_tick() && Function<Query>(0x3c5e0)()){
            AdvanceTrainingCpuActivities();
        }
        if(players && tag_roster){
            const JStarsStageFrameProfile::Scope tag_timing(JStarsStageFrameProfile::TagUpdate);
            UpdateTagPresentation();
            const auto frame=JStarsNetworkInput::enabled?JStarsOnlineTagCommands::accepted.load(std::memory_order_acquire):0;
            const bool open=TagBattleInputOpen();
            if(!open || frame)tag_pending_directions={};
            if(!open && frame)applied_tag_commands.Advance(frame);
            if(open && native_tick()){
                const auto commands=applied_tag_commands.Advance(frame);
                const bool gallery_playback=gallery::timeline.Playing();
                const bool tag_step=gallery_playback?gallery::timeline.TagStep():!frame || commands.has_value();
                if(!gallery_playback && gallery::timeline.Current()==gallery::Status::Recording)
                    gallery::timeline.RecordTagStep(tag_step);
                if(tag_ready){
                    advanced_tags=tag_step;
                    if(advanced_tags)for(size_t team=0;team<tag_teams.size();++team){
                        auto direction=std::exchange(tag_pending_directions[team],std::nullopt);
                        if(gallery_playback){
                            const auto code=gallery::timeline.Tag(team);
                            direction=code?std::optional(JStarsTag::Direction(code-1)):std::nullopt;
                        }else if(commands && (*commands)[team])direction=JStarsTag::Direction((*commands)[team]-1);
                        UpdateLocalTag(team,direction);
                    }
                }else if(tag_step && AnyRuntimeTagTeam() && tag_setup_frames<120 && ++tag_setup_frames%4==0){
                    const char* stage="ownership";
                    tag_ready=ArmLocalTagRound(stage);
                    if(!tag_ready && tag_setup_frames==120){
                        std::printf("JSTARS_TAG neutral-unavailable players=%d stage=%s\n",players,stage);
                        std::fflush(stdout);
                        if(gallery_playback)gallery::timeline.Fail("Tag roster could not be initialized");
                    }
                }
            }
        }
    }
    bool battle_active = false;
    if (observe_battle_tick || after_battle_tick) {
        using Flag = int (__attribute__((sysv_abi)) *)(int);
        using Query = int (__attribute__((sysv_abi)) *)();
        using SceneQuery = int (__attribute__((sysv_abi)) *)(void*);
        battle_active = Function<SceneQuery>(0x16890)(scheduler) &&
            !Function<Flag>(0x3c5a0)(0) && Function<Query>(0x3c5e0)();
        if (observe_battle_tick) observe_battle_tick(scheduler, battle_active);
    }
    std::optional<TrainingCameraView> pinned_route;
    if(free_camera_enabled){
        const JStarsStageFrameProfile::Scope pin_timing(JStarsStageFrameProfile::FreeCameraPin);
        pinned_route=PinTrainingView(true);
    }
    pre_timing.reset();
    {
        const JStarsStageFrameProfile::Scope native_timing(JStarsStageFrameProfile::Scheduler);
        const ScopedTrainingCameraRoute route_scope(pinned_route);
        const NativePhaseObservation observation(0x37250,scheduler);
        original(scheduler);
    }
    if (battle_active && after_battle_tick) after_battle_tick();
    if(online_match_hash){
        std::lock_guard lock(gate);
        JStarsOnlineMatchTrace::match.Finish(TraceVictoryBurst(),online_match_hash);
    }
    const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::TrainingPost);
    if(tag_ready){
        const JStarsStageFrameProfile::Scope tag_timing(JStarsStageFrameProfile::TagService);
        std::lock_guard lock(gate);
        UpdateTagPresentation();
        if(advanced_tags && tag_lock_transfer_pending.load(std::memory_order_relaxed)){
            for(size_t team=0;team<tag_opponent_locks.size();++team)
                for(auto& transfer:tag_opponent_locks[team])ServiceTagOpponentLock(transfer,TagLockPass::Tick,team);
            RefreshTagLockTransferPending();
        }
    }
    if(free_camera_enabled){
        const JStarsStageFrameProfile::Scope pin_timing(JStarsStageFrameProfile::FreeCameraPin);
        PinTrainingView(false);
    }
    capture_attack_shapes=false;
    if(!sample_token.owner)return;
    std::lock_guard lock(gate);
    if(!session.Owns(sample_token) || token!=sample_token || session.phase()!=Phase::Battle)return;
    if(tool_capture.settings.action_states)
        for(int team=0;team<2;++team)tool_capture.fighters[team]=SampleFighter(TrainingFighters(team)[0]);
    tool_frame.settings=tool_capture.settings;
    tool_frame.fighters=tool_capture.fighters;
    tool_frame.attack_count=tool_capture.attack_count;
    std::copy_n(tool_capture.attacks.begin(),tool_capture.attack_count,tool_frame.attacks.begin());
}

template<EntryHook& Hook>
inline void __attribute__((sysv_abi)) TrainingBattlePhase(void* scheduler){
    static_assert(&Hook==&battle_collision_hook || &Hook==&battle_finalize_hook);
    constexpr uint32_t rva=&Hook==&battle_collision_hook?0x375d0:0x376e0;
    const auto original=JStarsGuest::Cast<Unary>(Hook.Original());
    if(!tools_requested.load()){
        const NativePhaseObservation observation(rva,scheduler);
        original(scheduler);return;
    }
    BattleToken sample_token;
    {
        std::lock_guard lock(gate);
        if(scheduler==tool_scheduler && tool_capture_token==token && session.Owns(token) &&
           session.phase()==Phase::Battle){
            if(tool_tick_skipped)return;
            if(tool_settings.hitboxes){
                sample_token=token;
                tool_capture.attack_count=0;
                capture_attack_shapes=true;
            }
        }
    }
    {
        const NativePhaseObservation observation(rva,scheduler);
        original(scheduler);
    }
    capture_attack_shapes=false;
    if(!sample_token.owner || !tool_capture.attack_count)return;
    std::lock_guard lock(gate);
    if(token!=sample_token || !session.Owns(token) || session.phase()!=Phase::Battle)return;
    for(size_t i=0;i<tool_capture.attack_count && tool_frame.attack_count<tool_frame.attacks.size();++i)
        tool_frame.attacks[tool_frame.attack_count++]=tool_capture.attacks[i];
}

template<EntryHook& Hook, uint32_t Site>
inline void __attribute__((sysv_abi)) ObserveNativeBattleCall(void* object){
    const auto original=JStarsGuest::Cast<Unary>(Hook.Original());
    if constexpr(Site==0x912e0)
        if(around_native_battle_driver&&around_native_battle_driver(object,original))return;
    const NativePhaseObservation observation(Site,object);
    original(object);
}

using NativeCollisionSubmit=void(__attribute__((sysv_abi))*)(void*,int,int,int,const void*,int,uintptr_t,uintptr_t);
inline void CaptureAttack(AttackShapeKind kind,int group,const void* geometry,uintptr_t caller){
    if(!capture_attack_shapes)return;
    const uintptr_t site=kind==AttackShapeKind::Segment?0x6502d:
                         kind==AttackShapeKind::Capsule?0x65168:0x64f45;
    // 4df00 submits one native body collision capsule per eligible fighter.
    // It is useful as a reference, but is not a complete damage hurtbox map.
    const bool fighter_body=kind==AttackShapeKind::Capsule && group==4 && caller==base+0x4e084;
    if((!fighter_body && (group!=5 || caller!=base+site)) ||
       tool_capture.attack_count>=tool_capture.attacks.size())return;
    const size_t floats=kind==AttackShapeKind::Segment?8:kind==AttackShapeKind::Capsule?9:20;
    if(!Readable(reinterpret_cast<uintptr_t>(geometry),floats*sizeof(float)))return;
    AttackShape shape{kind,fighter_body};
    std::memcpy(shape.values.data(),geometry,floats*sizeof(float));
    if(ValidAttackShape(shape))tool_capture.attacks[tool_capture.attack_count++]=shape;
}

template<AttackShapeKind Kind,EntryHook& Hook>
inline void __attribute__((sysv_abi)) TrainingAttackShape(
    void* object,int group,int mask,int filter,const void* geometry,int flags,uintptr_t extra,uintptr_t owner){
    CaptureAttack(Kind,group,geometry,reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
    JStarsGuest::Cast<NativeCollisionSubmit>(Hook.Original())(object,group,mask,filter,geometry,flags,extra,owner);
}

inline void __attribute__((sysv_abi)) TrainingCpuInput(void* state){
    const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::TrainingInput);
    std::lock_guard lock(gate);
    auto* bytes=static_cast<unsigned char*>(state);
    int actor{};std::memcpy(&actor,bytes+0xc,sizeof(actor));
    const bool training=enabled && session.phase()==Phase::Battle &&
        cpu_roster_token==token && session.Owns(token);
    const unsigned controlled=controlled_cpus.load();
    // The native input producer owns this live object for the callback.
    const auto input_address=reinterpret_cast<uintptr_t>(state);
    const int route=TagNativeField<int>(input_address+0x14);
    const bool native_human=route==1;
    bool selected=false;
    if(training && actor>=0 && actor!=player_fighter)
        for(size_t slot=0;slot<controllable_cpu_ids.size();++slot)
            selected|=(controlled&(1u<<slot)) && controllable_cpu_ids[slot]==actor;
    const bool direct=selected && !native_human &&
        (dummy_tape.Mode()!=TapeMode::Playing || actor!=TrainingTapeActor());
    const bool taped=training && !native_human && dummy_tape.Mode()!=TapeMode::Idle && !direct && actor==TrainingTapeActor();
    const bool network_human=JStarsNetworkInput::enabled && JStarsNetworkInput::Human(route);
    uint32_t command_mask{};
    if(network_human){
        command_mask=Read<uint32_t>(input_address+0x2c);
        const auto mask=command_mask|JStarsNetworkInput::ExtensionMask;
        std::memcpy(bytes+0x2c,&mask,4);
    }
    namespace gallery=JStarsGalleryReplay;
    const bool modern=gallery::timeline.ModernPlayback();
    std::optional<JStarsGalleryReplayNative::Detail::Sample> sample;
    const bool trace_match=JStarsOnlineMatchTrace::match.active;
    if(modern || trace_match || gallery::timeline.Current()==gallery::Status::Recording)sample.emplace(modern);
    JStarsBattleCamera::NetworkSample camera_sample(JStarsBattleCamera::enabled && network_human?state:nullptr);
    if(!modern || route==4){
        ProduceDummyInput(state,direct,taped,JStarsGuest::Cast<Unary>(cpu_input_hook.Original()));
    }
    uint8_t camera_profile{};
    if(modern && sample->tick){
        const auto command=unsigned(actor)<24?
            gallery::timeline.ReadInput(GalleryActorKey(actor),*sample->tick):std::nullopt;
        const uint32_t buttons=command?command->buttons:0;
        const auto axes=command?command->axes:std::array<uint32_t,4>{};
        std::memcpy(bytes+0x1c,&buttons,sizeof(buttons));
        std::memcpy(bytes+0x2e8,axes.data(),sizeof(axes));
        bytes[0x36c]=(bytes[0x36c]&0xfe)|(command?command->raw_flags&1:0);
        if(command)camera_profile=command->raw_flags>>1;
    }else if(JStarsBattleCamera::enabled && !modern){
        if(network_human)camera_profile=camera_sample.profile;
        else if(route==1)camera_profile=JStarsBattleCamera::PlayerProfile(Read<int>(input_address+8));
    }
    if(JStarsBattleCamera::enabled)JStarsBattleCamera::Assign(actor,camera_profile);
    JStarsNativeInputLatency::InputReturn(state);
    if(network_human){
        std::memcpy(bytes+0x2c,&command_mask,4);
        const auto commands=Read<uint32_t>(input_address+0x1c);
        const auto code=JStarsNetworkInput::Code(commands);
        auto native=JStarsNetworkInput::Strip(commands);
        if(code==JStarsNetworkInput::LockRequest){
            const auto target=TagFighterComponent(actor,12,0x7b1bf0);
            if(target && !Read<int>(target+0x28))native|=1u<<12;
        }
        std::memcpy(bytes+0x1c,&native,4);
        if(tag_ready && tag_roster && !JStarsOnlineTagCommands::accepted.load(std::memory_order_acquire))
          for(size_t team=0;team<2;++team){
            const auto& roster=(*tag_roster)[team];
            if(actor!=roster.fighters[tag_teams[team].tag.Leader()])continue;
            const auto previous=std::exchange(network_tag_code[team],code);
            if(code && code<=4 && code!=previous && TagBattleInputOpen())
                tag_pending_directions[team]=JStarsTag::Direction(code-1);
        }
    }
    const auto trace_published_input=[&](){
        if(trace_match && sample->tick)
            JStarsOnlineMatchTrace::match.Observe(*sample->tick,actor,Read<uint32_t>(input_address+0x1c),
                bytes[0x36c]&1,Read<std::array<uint32_t,4>>(input_address+0x2e8));
    };
    if(sample && sample->tick && gallery::timeline.Current()==gallery::Status::Recording &&
       unsigned(actor)<24){
        JStarsGalleryReplay::ActorInput recorded{};
        recorded.actor=static_cast<uint8_t>(GalleryActorKey(actor));
        const int device=Read<int>(input_address+8),source=Read<int>(input_address+0x10);
        const int route=Read<int>(input_address+0x14),slot=Read<int>(input_address+0x18);
        if(!std::in_range<int8_t>(device) || !std::in_range<int8_t>(source) ||
           !std::in_range<int8_t>(route) || !std::in_range<int8_t>(slot)){
            JStarsGalleryReplay::timeline.Fail("unsupported native controller binding");
        }else{
            recorded.device=static_cast<int8_t>(device);
            recorded.source=static_cast<int8_t>(source);
            recorded.route=static_cast<int8_t>(route);
            recorded.replay_slot=static_cast<int8_t>(slot);
            recorded.raw_flags=(bytes[0x36c]&1)|(camera_profile<<1);
            recorded.buttons=Read<uint32_t>(input_address+0x1c);
            recorded.axes=Read<std::array<uint32_t,4>>(input_address+0x2e8);
            gallery::timeline.ObserveInput(recorded,*sample->tick);
        }
    }
    if(training && static_cast<unsigned>(actor)<reset_neutral_ticks.size() && reset_neutral_ticks[actor]){
        NeutralizeTagInput(reinterpret_cast<uintptr_t>(state));
        trace_published_input();
        return;
    }
    if(tag_ready){
        auto* bytes=static_cast<unsigned char*>(state);
        const int id=TagNativeField<int>(reinterpret_cast<uintptr_t>(bytes)+0xc);
        for(size_t team=0;id>=0 && team<tag_teams.size();++team){
            const auto& active=tag_teams[team];
            const auto& fighters=(*tag_roster)[team].fighters;
            if(id==fighters[active.tag.Reserve()] || id==active.retreating_actor ||
               (active.transition && (id==fighters[0] || id==fighters[1]))){
                NeutralizeTagInput(reinterpret_cast<uintptr_t>(state));
                trace_published_input();
                return;
            }
        }
    }
    trace_published_input();
    struct ObserveOnReturn{void* state;~ObserveOnReturn(){if(observe_fighter_input)observe_fighter_input(state);}} observe_on_return{state};
    if(!enabled){
        if(!JStarsOnline::friendly_formats && !JStarsOnline::roster_trace_enabled)return;
        // The input producer selects a native route using +0x14. Capture
        // the actor and controller source before interpreting room formats.
        struct Slot {int actor=-1,source=-1,route=-1;};
        static std::array<Slot,32> observed;
        static unsigned reports=0;
        const auto address=reinterpret_cast<uintptr_t>(state);
        const Slot current{Read<int>(address+0xc),Read<int>(address+0x10),Read<int>(address+0x14)};
        if(current.actor>=0 && current.actor<static_cast<int>(observed.size()) && reports<40){
            auto& previous=observed[current.actor];
            if(previous.actor!=current.actor || previous.source!=current.source || previous.route!=current.route){
                previous=current;++reports;
                std::fprintf(stderr,"JSTARS_ONLINE_ROSTER actor=%d input_source=%d input_route=%d\n",
                    current.actor,current.source,current.route);
            }
        }
        return;
    }
    if(session.phase()!=Phase::Battle ||
       cpu_roster_token!=token || !session.Owns(token))return;
    int id=-1;
    std::memcpy(&id,bytes+0xc,sizeof(id));
    if(id<0)return;
    const int cpu_slot=TrainingCpuSlot(id);
    const auto behavior=cpu_slot>=0?cpu_behaviors[cpu_slot]:DummyBehavior::Cpu;
    const bool input_blocked=(bytes[0x36c]&1)!=0;
    if(input_blocked && !(cpu_slot>=0 && behavior==DummyBehavior::StaminaBurst)){
        if(cpu_slot>=0 && behavior!=DummyBehavior::Stand)
            JStarsLatency::Record("training_dummy_blocked",id,int(behavior),bytes[0x36c]);
        return;
    }
    const auto write=[&](const DummyInput& input){
        std::memcpy(bytes+0x1c,&input.buttons,sizeof(input.buttons));
        std::memcpy(bytes+0x2e8,input.axes.data(),sizeof(input.axes));
    };
    if(id==player_fighter && dummy_tape.Mode()==TapeMode::Recording && !TrainingTapeControlled()){
        DummyInput input;
        std::memcpy(&input.buttons,bytes+0x1c,sizeof(input.buttons));
        std::memcpy(input.axes.data(),bytes+0x2e8,sizeof(input.axes));
        dummy_tape.TakePlayerInput(input);
        write({});
        return;
    }
    if(id==TrainingTapeActor() && direct && dummy_tape.Mode()==TapeMode::Recording){
        DummyInput input;
        std::memcpy(&input.buttons,bytes+0x1c,sizeof(input.buttons));
        std::memcpy(input.axes.data(),bytes+0x2e8,sizeof(input.axes));
        dummy_tape.TakePlayerInput(input);
    }
    if(direct)return;
    if(native_human)return;
    if(cpu_slot<0)return;
    auto& activity=cpu_activity[cpu_slot];
    // Native 0x84e20 publishes the synthesized command here before the
    // input finalizer derives press/release edges. Leave actor simulation live.
    if(id==TrainingTapeActor() && dummy_tape.Mode()!=TapeMode::Idle){
        if(auto input=dummy_tape.ForDummy())write(*input);
        return;
    }
    if(behavior==DummyBehavior::Cpu){
        if(JStarsLatency::enabled.load(std::memory_order_relaxed))
            JStarsLatency::Record("training_dummy_native",id,Read<uint32_t>(input_address+0x1c),
                                  Read<int>(input_address+0x14));
        return;
    }
    const bool guard_pending=DummyBehaviorGuardsAfterHit(behavior) &&
        activity.recovery.phase!=RecoveryGuard::Phase::Idle;
    const bool recovers=DummyBehaviorRecovers(behavior);
    FighterSample fighter_sample;
    if(behavior==DummyBehavior::Jump || guard_pending || recovers)fighter_sample=SampleFighter(id);
    // Release Cross while airborne so the next eligible grounded update
    // produces a fresh edge. The battle clock is not an input cadence.
    const bool jump=behavior==DummyBehavior::Jump && fighter_sample.action==0 &&
        ClassifyFighterState(fighter_sample.action,fighter_sample.animation)==FighterState::Ready;
    const bool recovery_guard=guard_pending && activity.recovery.Command(
        ClassifyFighterState(fighter_sample.action,fighter_sample.animation)==FighterState::Ready,dummy_hz);
    auto command=DummyCommand(behavior,recovery_guard,jump || activity.pulse);
    if(recovers){
        // Sample the live native action again at publication so entering
        // ukemi/get-up during the tick releases Cross immediately. Native
        // suppression, tape playback, and human ownership still take priority.
        if(TrainingRecoveryHitstun(fighter_sample.action))command={activity.mash.Command(id)?0x80u:0u};
        else activity.mash={};
    }
    if(behavior==DummyBehavior::EffortCounter && activity.effort_gesture){
        // Prime the detector with neutral before the one complete gesture;
        // newly bound CPU input must not start with a stick already held up.
        command=EffortDrillCommand(activity.effort_gesture);
    }
    if(behavior!=DummyBehavior::Stand)
        JStarsLatency::Record("training_dummy_command",id,command.buttons,int(behavior));
    write(command);
}

inline void OnlineChannelInput(void* object,EntryHook& hook,int variant){
    using GetInputRoot=void*(__attribute__((sysv_abi))*)();
    using GetInput=uintptr_t(__attribute__((sysv_abi))*)(void*,int);
    using GetWidget=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto original=JStarsGuest::Cast<Unary>(hook.Original());
    const auto scene=reinterpret_cast<uintptr_t>(object);
    const auto owner=Read<uintptr_t>(scene+0xa0);
    const auto getter=Read<uintptr_t>(Read<uintptr_t>(owner)+0x80);
    if(Read<int>(scene+0xec)!=4 || !getter){original(object);return;}
    const auto widget=JStarsGuest::Cast<GetWidget>(getter)(owner,5);
    if(!Writable(widget+0x50,sizeof(int)) || Read<int>(widget+0x4c)!=variant){
        original(object);return;
    }
    static uintptr_t last_widget=0;
    static uint64_t last_tick=0;
    static bool extra=false;
    const auto now=GetTickCount64();
    if(last_widget!=widget || now-last_tick>250){
        extra=false;
    }
    auto format=JStarsOnline::RequestedFormat();
    last_widget=widget;
    last_tick=now;
    const int native_rows=JStarsOnline::ChannelNativeRows(variant);
    const auto input=Function<GetInput>(0x273c50)(Function<GetInputRoot>(0x2725f0)(),0);
    const auto directions=Read<uint32_t>(input+0x44);
    const int horizontal=(directions&0x8008)?1:(directions&0x4004)?-1:0;
    const int vertical=horizontal?0:(directions&0x1001)?-1:(directions&0x2002)?1:0;
    const auto change=JStarsOnline::HandleChannelFormatInput(variant,
        extra?native_rows:Read<int>(widget+0x50),format,vertical,horizontal,true);
    if(change){
        extra=change->row==native_rows;
        format=change->format;
        JStarsOnline::SelectFormat(format);
        if(!extra)std::memcpy(reinterpret_cast<void*>(widget+0x50),&change->row,sizeof(int));
    }else if(extra && (horizontal || vertical)){
        // Native value handlers require an original row index.
        return;
    }else{
        const bool confirming=(Read<uint32_t>(input+0x3c)&Read<uint32_t>(input+0x7c))!=0;
        if(extra && confirming){
            JStarsOnline::SelectFormat(format);
            return; // The added format row has no native confirmation handler.
        }
        if(confirming)JStarsOnline::SelectFormat(format);
        original(object);
        if(Read<int>(scene+0xec)!=4){
            extra=false;
            JStarsOnline::channel_display.store(0);
            return;
        }
    }
    JStarsOnline::channel_display.store(1u+unsigned(variant)*8u+(extra?4u:0u)+unsigned(format));
    JStarsOnline::channel_seen_ms.store(now);
}
inline void __attribute__((sysv_abi)) OnlineChannelCreate(void* object){
    OnlineChannelInput(object,online_channel_create_hook,0);
}
inline void __attribute__((sysv_abi)) OnlineChannelSearch(void* object){
    OnlineChannelInput(object,online_channel_search_hook,1);
}
inline void EnterOnlineMenu(void* object,EntryHook& hook){
    // Native channel state 0 also persists while child format dialogs are
    // editing. Reset once at Friendly/Ranked scene entry, never on that state.
    JStarsOnline::SelectFormat(JStarsOnline::FriendlyFormat::Default);
    JStarsOnline::channel_display.store(0);
    JStarsGuest::Cast<Unary>(hook.Original())(object);
}
inline void __attribute__((sysv_abi)) EnterOnlineFriendly(void* object){
    EnterOnlineMenu(object,online_friendly_enter_hook);
}
inline void __attribute__((sysv_abi)) EnterOnlineRanked(void* object){
    EnterOnlineMenu(object,online_ranked_enter_hook);
}
inline void __attribute__((sysv_abi)) TraceOnlineChannelTick(void* object){
    const auto scene=reinterpret_cast<uintptr_t>(object);
    const auto before=Read<uint32_t>(scene+0xbc);
    JStarsGuest::Cast<Unary>(online_channel_tick_hook.Original())(object);
    if(!Readable(scene+0xb4,0x34))return;
    const auto after=Read<uint32_t>(scene+0xbc);
    static unsigned reports=0;
    static std::array<uint32_t,5> previous{};
    const std::array<uint32_t,5> sample{before,after,Read<uint32_t>(scene+0xb4),
        Read<uint32_t>(scene+0xc4),Read<uint32_t>(scene+0xe4)};
    if(reports>=160 || (reports!=0 && sample==previous))return;
    previous=sample;
    ++reports;
    std::fprintf(stderr,"JSTARS_ONLINE_CHANNEL state=%u->%u b4=%u c4=%u e4=%u\n",
                 sample[0],sample[1],sample[2],sample[3],sample[4]);
}
// Called after the native single-player start prompt has been confirmed.
// The paired start and both players' Ready inputs stay in the native code.
inline void __attribute__((sysv_abi)) OnlineStartSoloLobby(uintptr_t worker,void* object){
    auto* state=reinterpret_cast<int*>(reinterpret_cast<uintptr_t>(object)+0xec);
    JStarsOnline::solo_duel_room.store(0);
    if(JStarsOnline::ConfirmedDuelRoom())JStarsOnline::ConfirmSoloDuelStart();
    using Start=void(__attribute__((sysv_abi))*)(uintptr_t);
    using SaveEngine=void*(__attribute__((sysv_abi))*)();
    using Save=void(__attribute__((sysv_abi))*)(void*,int,int);
    using SetPrompt=void(__attribute__((sysv_abi))*)(void*,int);
    Function<Start>(0x2dccd0)(Read<uintptr_t>(worker+8));
    *state=8;
    Function<Save>(0x27cf40)(Function<SaveEngine>(0x27c4e0)(),2,0);
    Function<SetPrompt>(0x1a3d80)(object,0x11);
}
inline void __attribute__((sysv_abi)) OnlineDuelStartResources(){
    if(reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x1d9683){
        const bool rejected=std::exchange(online_duel_roster_rejected,false);
        if(JStarsOnlinePalette::Active()){
            const auto config=Read<uintptr_t>(base+0x7e4fe8);
            JStarsOnlinePalette::BindMatch(rejected?std::span<const std::byte>{}:Span(config,0x3c0));
        }
        if(rejected)return;
    }
    using Native=void(__attribute__((sysv_abi))*)();
    JStarsGuest::Cast<Native>(online_duel_resources_hook.Original())();
}
inline void __attribute__((sysv_abi)) BuildOnlineDuelRoster(void* lobby){
    online_duel_roster_rejected=false;
    const bool solo_confirmed=JStarsOnline::ConsumeSoloDuelStart();
    const auto original=JStarsGuest::Cast<Unary>(online_roster_builder_hook.Original());
    // This builder also handles standard public rooms. Only a room that
    // completed format negotiation may opt into the two-human roster.
    if(!JStarsOnline::ConfirmedDuelRoom()){
        original(lobby);
        return;
    }
    original(lobby);
    const auto config=Read<uintptr_t>(base+0x7e4fe8);
    const auto roster=JStarsOnline::ReadFriendlyConfiguration(Span(config,0x3c0));
    std::optional<JStarsOnline::FriendlyTeams> duel;
    bool play_alone=false;
    if(roster){
        duel=JStarsOnline::PlanFriendlyTeams(JStarsOnline::FriendlyFormat::Duel,
            roster->teams,roster->fighters);
        if(!duel && solo_confirmed){
            duel=JStarsOnline::PlanFriendlyTeams(JStarsOnline::FriendlyFormat::Duel,
                roster->teams,roster->fighters,true);
            play_alone=duel.has_value();
        }
    }
    if(!duel || !Writable(config+0x34,0x28) || !Writable(config+0x414,0x28)){
        // State 5 is the native loading screen's cancellation path. The
        // caller's next resource kick must be skipped for this attempt.
        const auto loading=reinterpret_cast<uintptr_t>(lobby);
        if(Writable(loading+0x60,4))*reinterpret_cast<int*>(loading+0x60)=5;
        online_duel_roster_rejected=true;
        std::fputs("JSTARS_ONLINE_DUEL start_cancelled reason=invalid_roster\n",stderr);
        return;
    }
    for(size_t side=0;side<2;++side){
        const auto& seats=(*duel)[side];
        std::memcpy(reinterpret_cast<void*>(config+0x34+side*0x18),seats.data(),sizeof(seats));
        std::memcpy(reinterpret_cast<void*>(config+0x414+side*0x18),seats.data(),sizeof(seats));
    }
    std::fprintf(stderr,"JSTARS_ONLINE_DUEL applied opponent=%s\n",play_alone?"cpu":"human");
}
inline void __attribute__((sysv_abi)) TraceOnlineBattleConfig(void* scene,void* parent){
    static unsigned reports=0;
    const bool duel_confirmed=JStarsOnline::duel_room_confirmed.load();
    const auto config=Read<uintptr_t>(base+0x7e4fe8);
    const auto roster=(reports<12 || duel_confirmed)?
        JStarsOnline::ReadFriendlyConfiguration(Span(config,0x3c0)):std::nullopt;
    if(roster){
        const unsigned capture=++reports;
        const auto duel=JStarsOnline::PlanFriendlyTeams(JStarsOnline::FriendlyFormat::Duel,
                                                       roster->teams,roster->fighters);
        if(duel)std::fprintf(stderr,"JSTARS_ONLINE_DUEL_PLAN capture=%u fighters=%d,%d supports=%d,%d\n",
            capture,(*duel)[0][0],(*duel)[1][0],(*duel)[0][1],(*duel)[1][1]);
        else std::fprintf(stderr,"JSTARS_ONLINE_DUEL_PLAN capture=%u rejected\n",capture);
        for(unsigned team=0;team<2;++team){
            for(unsigned seat=0;seat<4;++seat){
                const int index=roster->teams[team][seat];
                if(index<0 || index>=6){
                    std::fprintf(stderr,"JSTARS_ONLINE_CONFIG capture=%u team=%u seat=%u index=%d\n",
                                 capture,team,seat,index);
                    continue;
                }
                const auto fighter=roster->fighters[index];
                std::fprintf(stderr,"JSTARS_ONLINE_CONFIG capture=%u team=%u seat=%u index=%d kind=%d controller=%d source=%d\n",
                    capture,team,seat,index,fighter.kind,fighter.controller,fighter.source);
            }
        }
    }
    // dbc7a passes the parent in RSI. The original constructor inserts the
    // scene into that parent's child list before any roster is spawned.
    using Construct=void(__attribute__((sysv_abi))*)(void*,void*);
    JStarsGuest::Cast<Construct>(online_battle_config_hook.Original())(scene,parent);
}
inline void __attribute__((sysv_abi)) TraceOnlineTeamCopy(void* config,int team,const void* descriptor){
    using Copy=void(__attribute__((sysv_abi))*)(void*,int,const void*);
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const auto address=reinterpret_cast<uintptr_t>(descriptor);
    static unsigned reports=0;
    if((caller==base+0x1da044 || caller==base+0x1da054) && reports<24 && Readable(address,24)){
        ++reports;
        std::fprintf(stderr,"JSTARS_ONLINE_TEAM_COPY team=%d slots=%d,%d,%d,%d\n",
            team,Read<int>(address+4),Read<int>(address+8),Read<int>(address+12),Read<int>(address+16));
    }
    JStarsGuest::Cast<Copy>(online_team_copy_hook.Original())(config,team,descriptor);
}

inline void* TrainingTransformComponent(int id){
    using Component=void*(__attribute__((sysv_abi))*)(int);
    auto* component=Function<Component>(0x3b710)(id);
    return component && Read<uintptr_t>(reinterpret_cast<uintptr_t>(component))==base+0x7b1840
        ? component : nullptr;
}

inline void ApplyTrainingPositions(void* first,void* second){
    using Position=void(__attribute__((sysv_abi))*)(void*,const float*);
    const auto position=Function<Position>(0x52a6f0);
    alignas(16) const auto player=spawn_points[0];
    alignas(16) const auto opponent=spawn_points[1];
    position(first,player.data());
    position(second,opponent.data());
}

inline void SetupTrainingFighters(){
    if(session.phase()!=Phase::Battle || placed_pair==token)return;
    using Ready=int(__attribute__((sysv_abi))*)();
    // The clock's live update has advanced at least one tick and the game's
    // own pad gate has admitted battle input. Leave authored intro poses alone.
    if(!Read<uint32_t>(token.owner+0x34) || !Function<Ready>(0x3c5e0)())return;
    // Native Player may be assigned to either visible member/team. Resolve it
    // once during setup, before building logical player/opponent tool slots.
    const std::array native{TeamFighters(0),TeamFighters(1)};
    std::array<int,2> humans{-1,-1},human_teams{-1,-1};
    for(int team=0;team<2;++team)for(int slot=0;slot<2;++slot){
        const int id=native[team][slot],device=TrainingHumanController(id);
        if(device>=0 && humans[device]<0){humans[device]=id;human_teams[device]=team;}
    }
    const int device=humans[0]>=0?0:humans[1]>=0?1:-1;
    if(device<0)return;
    training_player_team=human_teams[device];training_primary_device=device;
    training_native_humans=humans;training_opponent_primary=-1;training_roles_token=token;
    player_fighter=humans[device];
    const auto player=TrainingFighters(0);
    auto enemy=TrainingFighters(1);
    for(int slot=0;slot<2;++slot)if(enemy[slot]>=0 && TrainingInputRole(enemy[slot]).route==3){
        training_opponent_primary=enemy[slot];break;
    }
    if(training_opponent_primary<0)training_opponent_primary=enemy[0];
    cpu_fighters=TrainingFighters(1);
    if(player[0]<0 || cpu_fighters[0]<0 || player[0]==cpu_fighters[0])return;
    player_fighter=player[0];
    const auto cpu=[](int actor){return TrainingInputRole(actor).route==3?actor:-1;};
    controllable_cpu_ids={cpu(cpu_fighters[0]),cpu(cpu_fighters[1]),cpu(player[1])};
    cpu_roster_token=token;
    using Transform=int(__attribute__((sysv_abi))*)(float*,int);
    const auto transform=Function<Transform>(0x3d0e0);
    auto* first=TrainingTransformComponent(player[0]);
    auto* second=TrainingTransformComponent(cpu_fighters[0]);
    if(!first || !second)return;
    alignas(16) std::array<float,16> a{},b{};
    if(!transform(a.data(),player[0]) || !transform(b.data(),cpu_fighters[0]))return;
    if(spawn_sample_token!=token){
        spawn_sample_token=token;
        settled_spawn_samples=0;
        spawn_ids={player[0],cpu_fighters[0]};
        previous_spawn_height={a[13],b[13]};
        for(size_t i=0;i<4;++i){spawn_points[0][i]=a[12+i];spawn_points[1][i]=b[12+i];}
        return;
    }
    using Lookup=const void*(__attribute__((sysv_abi))*)(int);
    const auto idle=[&](int id){
        const auto controller=reinterpret_cast<uintptr_t>(Function<Lookup>(0x3bce0)(id));
        if(Read<uintptr_t>(controller)!=base+0x7b13c0)return false;
        const auto actor=Read<uintptr_t>(controller+0x28);
        return Readable(actor+0x158,4) && Read<int>(actor+0x158)==0 &&
               Read<int>(actor+0xb4)==0;
    };
    // Sample the settled standing heights rather than the intro/arrival Y.
    if(idle(player[0]) && idle(cpu_fighters[0]) &&
       std::abs(a[13]-previous_spawn_height[0])<0.005f &&
       std::abs(b[13]-previous_spawn_height[1])<0.005f)++settled_spawn_samples;
    else settled_spawn_samples=0;
    previous_spawn_height={a[13],b[13]};
    if(settled_spawn_samples<3)return;
    placed_pair=token;
    std::printf("JSTARS_TRAINING_CPU_MAP cpu1=%d cpu2=%d ally=%d\n",
        controllable_cpu_ids[0],controllable_cpu_ids[1],controllable_cpu_ids[2]);
    const auto start=spawn_points;
    const float dx=start[1][0]-start[0][0],dz=start[1][2]-start[0][2];
    const float length=std::hypot(dx,dz);
    if(!(length>1.f && length<1000.f) || !(std::abs(a[13]-b[13])<=0.5f)){
        spawn_ids={-1,-1};
        Log("training-center-skipped",token.owner);
        return;
    }
    constexpr float half_gap=0.4572f;
    const float x=(start[0][0]+start[1][0])*0.5f,z=(start[0][2]+start[1][2])*0.5f;
    const float ox=dx/length*half_gap,oz=dz/length*half_gap;
    spawn_points={{{x-ox,a[13],z-oz,a[15]},{x+ox,b[13],z+oz,b[15]}}};
    ApplyTrainingPositions(first,second);
    consumed_reset_press=reset_chord_presses.load();
    Log("training-center-placed",token.owner,cpu_fighters[0]);
}

inline void ObserveResetChord(int handle,uint32_t buttons){
    if(handle!=1)return;
    constexpr uint32_t r1_l3=0x802;
    const bool down=(buttons&r1_l3)==r1_l3;
    if(!reset_chord_down.exchange(down) && down)++reset_chord_presses;
}

inline bool TrainingResetFighterReady(uintptr_t fighter){
    constexpr uint8_t knocked_out=1u<<5; // Set by native fighter event 52.
    return fighter && Readable(fighter+0x80,0x30) && Read<int>(fighter+0xac)>0 &&
           !(Read<uint8_t>(fighter+0x80)&knocked_out);
}

inline void ResetTrainingPositions(){
    const auto presses=reset_chord_presses.load();
    if(presses==consumed_reset_press && !menu_reset_requested)return;
    consumed_reset_press=presses;
    menu_reset_requested=false;
    if(session.phase()!=Phase::Battle || placed_pair!=token || spawn_sample_token!=token ||
       spawn_ids[0]<0 || spawn_ids[1]<0)return;
    if(TrainingFighters(0)[0]!=spawn_ids[0] || TrainingFighters(1)[0]!=spawn_ids[1])return;
    // The KO/respawn action re-enables combat and removes the Down marker.
    // Replacing it with idle moves the model while leaving the fighter KO'd.
    // Keep both reset entry points pending until the native revival finishes.
    for(const int id:spawn_ids){
        const auto fighter=TagFighterComponent(id,6,0x7b1620);
        if(!TrainingResetFighterReady(fighter)){
            menu_reset_requested=true;
            return;
        }
    }
    auto* first=TrainingTransformComponent(spawn_ids[0]);
    auto* second=TrainingTransformComponent(spawn_ids[1]);
    if(!first || !second)return;
    // Prepare both idle descriptors before changing either fighter. The same
    // native action event used by Tag/Limit Burst exits the previous action
    // through its normal component handlers, including hit-reaction cleanup.
    using Row=uintptr_t(__attribute__((sysv_abi))*)(int,int);
    using Describe=void(__attribute__((sysv_abi))*)(void*,int,int,uintptr_t,const void*,float,float);
    using Event=void(__attribute__((sysv_abi))*)(int,int,int,const void*,uintptr_t,uint64_t);
    using Input=uintptr_t(__attribute__((sysv_abi))*)(int);
    alignas(16) std::array<std::array<std::byte,0xa0>,2> descriptors{};
    std::array<uintptr_t,2> inputs{};
    for(size_t i=0;i<spawn_ids.size();++i){
        const int id=spawn_ids[i];
        if(static_cast<unsigned>(id)>=reset_neutral_ticks.size())return;
        const auto row=Function<Row>(0x3e780)(id,0);
        const auto controller=Function<Input>(0x3b7d0)(id);
        if(!row || Read<int>(row)!=0 || Read<uintptr_t>(controller)!=base+0x7b1e20 ||
           !Writable(controller+0x21c,0x2dc))return;
        inputs[i]=controller+0x200;
        Function<Describe>(0x34be0)(descriptors[i].data(),id,0,row,nullptr,1.f,0.f);
    }
    StopDummyTape();
    for(size_t i=0;i<spawn_ids.size();++i){
        NeutralizeTagInput(inputs[i]);
        // Clear the native hold durations and buffered edges too. Preserve
        // controller bindings (+2f8), route, device and command mask.
        std::memset(reinterpret_cast<void*>(inputs[i]+0x30),0,0x2c8);
        reset_neutral_ticks[spawn_ids[i]]=2;
        Function<Event>(0x3c730)(0x17,spawn_ids[i],spawn_ids[i],descriptors[i].data(),0,0);
    }
    ApplyTrainingPositions(first,second);
    cpu_activity={};
    Log("training-position-reset",token.owner,spawn_ids[1]);
}
inline bool HideHudDraw(uintptr_t context){
    if(!hud_draw.settings || !context || hud_draw.index>=HudWidgets.size())return false;
    auto part=HudWidgets[hud_draw.index].part;
    // bf170 renders three independent contexts: the player panel, then two
    // battle_down_team animations. Do not couple KO banners to health display.
    if(hud_draw.index==18){
        if(hud_draw.settings->Shows(HudPart::PlayerPanel) &&
           hud_draw.settings->Shows(HudPart::TeamAlerts))return false;
        JStarsHudMemory::Snapshot<0x48> panel;
        if(!panel.Load(hud_draw.widget))return false;
        if(context==panel.Field<uintptr_t>(0x38) || context==panel.Field<uintptr_t>(0x40))part=HudPart::TeamAlerts;
        else if(context!=panel.Field<uintptr_t>(0x30))return false;
    }
    return !hud_draw.settings->Shows(part);
}
inline bool CaptureHudWidgets(uintptr_t manager,std::array<uintptr_t,48>& widgets,
                              std::array<uintptr_t,48>* captured_nodes=nullptr,
                              JStarsHudMemory::Pages<>* provided_pages=nullptr){
    auto& pages=provided_pages?*provided_pages:JStarsHudMemory::BeginPass();
    JStarsHudMemory::Snapshot<0x1d8> header;
    if(!header.Load(pages,manager) || header.Field<uintptr_t>(0)!=base+0x7b9d70 ||
       header.Field<int>(0x48)!=48 || header.Field<int>(0x50)!=48)return false;
    auto node=header.Field<uintptr_t>(0x38);uintptr_t last=0;
    for(size_t i=0;i<widgets.size();++i){
        JStarsHudMemory::Snapshot<16> link;
        if(!link.Load(pages,node))return false;
        const auto widget=link.Field<uintptr_t>(8);
        JStarsHudMemory::Snapshot<0x48> object;
        if(!object.Load(pages,widget) || widget!=header.Field<uintptr_t>(0x58+i*8) ||
           object.Field<uintptr_t>(0)!=base+HudWidgets[i].vtable ||
           JStarsHudMemory::Read<uintptr_t>(pages,base+HudWidgets[i].vtable+0x28)!=base+HudWidgets[i].draw)return false;
        for(size_t j=0;j<i;++j)if(widgets[j]==widget)return false;
        widgets[i]=widget;
        if(captured_nodes)(*captured_nodes)[i]=node;
        last=node;node=link.Field<uintptr_t>(0);
    }
    return node==0 && last==header.Field<uintptr_t>(0x40);
}
// The original HUD factory maintains both the linked-list and a fixed 48-slot
// pointer table. A single bounded table comparison detects list replacements
// without revalidating 48 vtable draw slots every frame. Still verify every
// cached object's committed memory and vtable before the caller dereferences it.
// The slow path retains the original exhaustive linked-list safety checks.
// Checked page copies are shared only within this invocation.
inline bool CaptureHudWidgetsCached(uintptr_t manager,std::array<uintptr_t,48>& widgets,
                                    JStarsHudMemory::Pages<>* provided_pages=nullptr){
    auto& pages=provided_pages?*provided_pages:JStarsHudMemory::BeginPass();
    JStarsHudMemory::Snapshot<0x1d8> header;
    if(!header.Load(pages,manager)){
        hud_widget_cache={};return false;
    }
    const auto first=header.Field<uintptr_t>(0x38);
    const auto last=header.Field<uintptr_t>(0x40);
    if(hud_widget_cache.valid && hud_widget_cache.token==token &&
       hud_widget_cache.manager==manager &&
       hud_widget_cache.first_node==first && hud_widget_cache.last_node==last &&
       header.Field<uintptr_t>(0)==base+0x7b9d70 &&
       header.Field<int>(0x48)==48 && header.Field<int>(0x50)==48 &&
       std::memcmp(header.bytes.data()+0x58,
                   hud_widget_cache.widgets.data(),sizeof(hud_widget_cache.widgets))==0){
        // Copy exact structural spans rather than querying a whole Windows
        // allocation region. No cached or unchecked live pointer dereferences.
        bool stable=true;
        for(size_t i=0;i<hud_widget_cache.widgets.size();++i){
            const auto widget=hud_widget_cache.widgets[i];
            const auto node=hud_widget_cache.nodes[i];
            JStarsHudMemory::Snapshot<0x48> object;
            JStarsHudMemory::Snapshot<16> link;
            if(!object.Load(pages,widget) || !link.Load(pages,node)){stable=false;break;}
            const auto expected_next=i+1<hud_widget_cache.nodes.size()?
                hud_widget_cache.nodes[i+1]:uintptr_t{0};
            if(object.Field<uintptr_t>(0)!=base+HudWidgets[i].vtable ||
               link.Field<uintptr_t>(0)!=expected_next || link.Field<uintptr_t>(8)!=widget){stable=false;break;}
        }
        if(stable){++hud_probe_metrics.hud_cache_hits;widgets=hud_widget_cache.widgets;return true;}
        ++hud_probe_metrics.hud_cache_rejects;
        hud_widget_cache={};
        return false; // Fail closed rather than dispatch a changed object.
    }
    std::array<uintptr_t,48> nodes{};
    ++hud_probe_metrics.hud_cache_rebuilds;
    if(!CaptureHudWidgets(manager,widgets,&nodes,&pages)){
        hud_widget_cache={};return false;
    }
    HudWidgetCache next{};
    next.nodes=nodes;
    next.token=token;
    next.manager=manager;
    next.first_node=first;
    next.last_node=last;
    next.widgets=widgets;
    next.valid=true;
    hud_widget_cache=next;
    if(hud_snapshot_reports++<1)Log("hud-snapshot-admitted",manager,48);
    return true;
}
inline bool OwnsHud(uintptr_t manager,JStarsHudMemory::Pages<>& pages){
    const uintptr_t owner=gallery_camera_scene?gallery_camera_clock:
        (enabled && session.Owns(token)?token.owner:0);
    if(!owner)return false;
    const auto battle=JStarsHudMemory::Read<uintptr_t>(pages,base+0x7e6f40);
    JStarsHudMemory::Snapshot<16> battle_header;
    if(!battle_header.Load(pages,battle))return false;
    auto scene=battle_header.Field<uintptr_t>(8);
    if(!scene)scene=JStarsHudMemory::Read<uintptr_t>(pages,battle_header.Field<uintptr_t>(0)+0x88);
    // Exact original d3ab0 / d3a70 getters, plus component type/vtable.
    JStarsHudMemory::Snapshot<0x88> scene_header;
    JStarsHudMemory::Snapshot<0xc> clock;
    if(!scene_header.Load(pages,scene) || scene_header.Field<uintptr_t>(0x80)!=owner ||
       !clock.Load(pages,owner) || clock.Field<uintptr_t>(0)!=base+0x7b99f0 ||
       clock.Field<int>(8)!=15)return false;
    JStarsHudMemory::Snapshot<0x30> hud;
    return hud.Load(pages,scene_header.Field<uintptr_t>(0x68)) && hud.Field<uintptr_t>(0)==base+0x7b9eb0 &&
        hud.Field<int>(8)==12 && hud.Field<uintptr_t>(0x20)==manager;
}
using NativeHudDraw=uintptr_t(__attribute__((sysv_abi))*)(void*);
inline uintptr_t __attribute__((sysv_abi)) HudRender(void* p){
    std::lock_guard lock(gate);
    struct RestoreGateScope {bool old;~RestoreGateScope(){hud_owns_gate=old;}} scope{std::exchange(hud_owns_gate,true)};
    const bool gallery=gallery_camera_scene;
    if(gallery && JStarsPerformance::DetailedEnabled())HudProbeReport(true);
    HudProbeHudCall measure;
    auto manager=reinterpret_cast<uintptr_t>(p);
    auto original=JStarsGuest::Cast<NativeHudDraw>(hud_hook.Original());
    // Passthrough measures installed hook and lock overhead while using the
    // original native iterator, without HUD filtering or caching.
    if(!gallery && (!enabled || !RunHudFilter(hud_probe_mode)))return original(p);
    const auto& active=gallery?ReplayHudSettings():hud_settings;
    // Show All must cost no more than the original native HUD iterator.
    const auto visible=HudVisibilityMask(active);
    if(visible==HudAllVisibleMask)return original(p);
    // These filters own only the native single-player factory. Reject split
    // modes before touching or validating its 48-widget list.
    using Config=uintptr_t(__attribute__((sysv_abi))*)();
    auto config=Function<Config>(0x17220)();
    JStarsHudMemory::Snapshot<0x1c> configuration;
    if(!configuration.Load(config) || (!gallery && configuration.Field<int>(0x18)!=0))return original(p);
    // Ownership and roster admission share checked pages within this call.
    // Do not carry these snapshots across any widget callback.
    auto& pages=JStarsHudMemory::BeginPass();
    ++hud_probe_metrics.hud_filter_calls;
    const auto owner_started=HudProbeClock::now();
    const bool owns=OwnsHud(manager,pages);
    hud_probe_metrics.hud_owner_ns+=HudProbeNs(owner_started);
    if(!owns || !JStarsHudMemory::Read<int>(pages,manager+0x2c))return original(p);
    std::array<uintptr_t,48> widgets{};
    const auto capture_started=HudProbeClock::now();
    const bool captured=CaptureHudWidgetsCached(manager,widgets,&pages);
    hud_probe_metrics.hud_capture_ns+=HudProbeNs(capture_started);
    if(!captured)return original(p);
    const int mode=configuration.Field<int>(4);
    if(hud_reports<3){Log("hud-owner-admitted",manager,int(active.preset));++hud_reports;}
    // Preserve native order and the mode-6 mask. Skip verified submission-only
    // callbacks when wholly hidden. RenderHook handles the remaining filters.
    // The character-state forwarder at slot 33 is always retained.
    // This never changes native visibility flags or writes to guest objects.
    for(auto slots=HudDispatchSlots(visible,mode);slots;slots&=slots-1){
        const auto i=static_cast<size_t>(std::countr_zero(slots));
        // Read activity at its original dispatch point: earlier callbacks may
        // change later widgets. A failed read cannot dispatch a stale object.
        if(!JStarsHudMemory::Read<int>(widgets[i]+0x2c))continue;
        const auto previous=hud_draw;
        struct Restore {HudDrawScope old;~Restore(){hud_draw=old;}} restore{previous};
        hud_draw={&active,widgets[i],i};
        Function<Unary>(HudWidgets[i].draw)(reinterpret_cast<void*>(widgets[i]));
    }
    return Function<Config>(0x17220)();
}
inline bool IsRootPause(uintptr_t child){
    return Readable(child,0x3e0) && Read<uintptr_t>(child)==base+0x7b3860 && Read<int>(child+0x3c0)==0;
}
inline bool OwnsPause(uintptr_t child){
    return child==pause_child && pause_token==token && CurrentBattleContainsClock() &&
        IsRootPause(child);
}
inline bool OwnsReplayPause(uintptr_t child){
    return replay_pause_child==child && gallery_camera_scene && replay_pause_clock==gallery_camera_clock &&
        IsRootPause(child) && BattleContainsClock(replay_pause_clock);
}
inline bool AtReplayPauseRoot(uintptr_t child){
    return Read<uintptr_t>(child+0x38)==JStarsGuest::Address(&replay_pause_root);
}
inline bool AtTrainingOptions(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.options);}
inline bool AtHudSettings(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.hud);}
inline bool AtTrainingResources(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.resources);}
inline bool AtTrainingCpu(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.cpu);}
inline bool AtTrainingTools(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.tools);}
inline bool AtTrainingTape(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.tape);}
inline bool AtTrainingMeters(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.meters);}
inline bool AtTrainingQuickSelect(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.quick_select);}
inline bool AtTrainingRoot(uintptr_t child){return Read<uintptr_t>(child+0x38)==reinterpret_cast<uintptr_t>(&pause_menus.root);}
inline void LayoutPause(uintptr_t child,const PauseDescriptor& descriptor,int selected){
    JStarsGuest::Cast<NativePauseLayout>(pause_layout_hook.Original())(reinterpret_cast<void*>(child),&descriptor,0,selected);
}
inline void BuildTrainingCpuMenu(){
    const auto actors=cpu_roster_token==token?controllable_cpu_ids:std::array<int,3>{-1,-1,-1};
    pause_menus.BuildCpu(actors,cpu_behaviors,controlled_cpus.load());
    if(dummy_tape_slot>=3 || actors[dummy_tape_slot]<0){
        dummy_tape_slot=0;
        for(unsigned slot=0;slot<3;++slot)if(actors[slot]>=0){dummy_tape_slot=slot;break;}
    }
}
inline void BuildTrainingTapeMenu(){
    BuildTrainingCpuMenu();
    const auto count=cpu_roster_token==token?std::ranges::count_if(controllable_cpu_ids,[](int actor){return actor>=0;}):0;
    pause_menus.BuildTape(dummy_tape,dummy_tape_slot,int(count));
}
inline bool ChangeTrainingCpuActivity(uintptr_t child,int action,int direction){
    const int slot=action-ControlCpu2;
    if(slot<0 || slot>=3 || cpu_roster_token!=token || controllable_cpu_ids[slot]<0)return false;
    constexpr unsigned controlled_mode=unsigned(DummyMenuOrder.size()),modes=controlled_mode+1;
    const auto controlled=controlled_cpus.load();
    const unsigned current=(controlled&(1u<<slot))?controlled_mode:DummyMenuIndex(cpu_behaviors[slot]);
    const unsigned next=(current+(direction<0?modes-1:1))%modes;
    // Controller two controls one selected fighter. The others keep their
    // own authored behavior instead of receiving the same physical input.
    controlled_cpus=next==controlled_mode?1u<<slot:controlled&~(1u<<slot);
    if(next<controlled_mode)cpu_behaviors[slot]=DummyMenuOrder[next];
    cpu_activity[slot]={};
    if(unsigned(slot)==dummy_tape_slot || ((controlled^controlled_cpus.load())&(1u<<dummy_tape_slot)))StopDummyTape();
    BuildTrainingCpuMenu();
    LayoutPause(child,pause_menus.cpu,PauseRowFor(pause_menus.cpu,action));
    Log("cpu-slot-activity",controllable_cpu_ids[slot],int(next));
    return true;
}
inline void __attribute__((sysv_abi)) PauseLayout(void* p,const void* descriptor,int reset,int selected){
    std::lock_guard lock(gate);auto child=reinterpret_cast<uintptr_t>(p),source=reinterpret_cast<uintptr_t>(descriptor);
    auto original=JStarsGuest::Cast<NativePauseLayout>(pause_layout_hook.Original());
    const bool root=IsRootPause(child);
    if(root && gallery_camera_scene){
        const int id=Read<int>(child+0x50);
        const auto table=Read<uintptr_t>(child+0x48);
        constexpr auto bytes=offsetof(PauseDescriptor,rows)+ReplayHudRow*sizeof(PauseRow);
        if((id==BattleReplayPause || id==GalleryReplayPause) && Readable(table,16) && Readable(source,bytes) &&
            BattleContainsClock(gallery_camera_clock)){
            PauseDescriptor stock{};
            std::memcpy(&stock,descriptor,bytes);
            if(BuildReplayPauseRoot(replay_pause_root,stock,id)){
                replay_pause_child=child;
                replay_pause_clock=gallery_camera_clock;
                replay_pause_text_table=table;
                original(p,&replay_pause_root,reset,selected);
                return;
            }
        }
    }
    if(root && CurrentBattleContainsClock()){
        int count=Read<int>(source);
        if(count>0 && count<16 && Readable(source,16+size_t(count)*sizeof(PauseRow)) &&
           Readable(Read<uintptr_t>(child+0x48),16) &&
           pause_menus.Build(Span(source,16+size_t(count)*sizeof(PauseRow)),original_clock_seconds>0)){
            pause_child=child;pause_token=token;pause_text_table=Read<uintptr_t>(child+0x48);pause_original_descriptor=source;
            session.Pause(token);
            JStarsLatency::training_step_owns_dpad_right=false;
            original(p,&pause_menus.root,reset,pause_menus.ToAugmented(selected));
            Log("pause-options-inserted",child,pause_menus.inserted);return;
        }
    }
    original(p,descriptor,reset,selected);
}
inline const char16_t* __attribute__((sysv_abi)) PauseText(void* table,int id){
    // Text stays alive until the native menu is destroyed, including its closing
    // animation. Do not fall through to out-of-range native lookup for our IDs.
    if(id>=TrainingText && id<=TapeTarget){
        std::lock_guard lock(gate);
        const auto address=reinterpret_cast<uintptr_t>(table);
        if(address==replay_pause_text_table)
            if(auto text=pause_menus.HudTextFor(id))return text;
        if(address==pause_text_table){
            if(auto text=pause_menus.Text(id,session.settings(),resource_settings,dummy_behavior,
                                          tool_settings,dummy_tape.Loop(),TrainingTapeControlled()?1u:0u))return text;
            return u""; // Never perform native out-of-range indexing for reserved IDs.
        }
    }
    return JStarsGuest::Cast<NativePauseText>(pause_text_hook.Original())(table,id);
}
inline int __attribute__((sysv_abi)) PauseIndex(void* p){
    std::lock_guard lock(gate);int row=JStarsGuest::Cast<NativePauseAction>(pause_index_hook.Original())(p);
    auto child=reinterpret_cast<uintptr_t>(p);
    // Native container uses this to reopen the same root item and select its
    // confirmation dialog. Added rows must not shift any original action.
    if(child==replay_pause_child && AtReplayPauseRoot(child) && row==ReplayHudRow)return -1;
    return OwnsPause(child) && AtTrainingRoot(child)?pause_menus.ToNative(row):row;
}
inline bool ApplyPauseRules(Rules rules){
    if(!CurrentBattleContainsClock() || session.phase()!=Phase::Paused)return false;
    if(!rules.infinite_match_time && original_clock_seconds<=0)return false;
    auto previous=session.settings();
    if(!session.SetRules(token,rules))return false;
    if(previous.infinite_match_time!=rules.infinite_match_time){
        Function<NativeClockInitialize>(0xb0ce0)(reinterpret_cast<void*>(token.owner),
            reinterpret_cast<void*>(token.owner+0x18),rules.infinite_match_time?0:original_clock_seconds);
        // The native elapsed-time subobject is preserved. Restoring Original
        // does not restart a match clock or modify saved match configuration.
    }
    Log("pause-rules",token.owner,(rules.infinite_match_time?1:0)|(rules.suppress_match_completion?2:0));return true;
}
inline void CloseTrainingOptions(uintptr_t child){LayoutPause(child,pause_menus.root,pause_menus.inserted);Log("pause-options-back",child);}
inline void CloseTrainingHud(uintptr_t child){LayoutPause(child,pause_menus.options,PauseRowFor(pause_menus.options,OpenHud));Log("hud-settings-back",child);}
inline void OpenHudSettings(uintptr_t child,const HudSettings& settings){
    pause_menus.BuildHud(settings,0);
    LayoutPause(child,pause_menus.hud,0);
    Log("hud-settings-open",child);
}
inline void ChangeHudSettings(uintptr_t child,HudSettings& settings,int index,int action){
    auto page=pause_menus.hud_page;
    if(action==HudPresetText)settings.NextPreset();
    else if(action==HudNextText){page=(page+1)%PauseMenus::HudPages;index=0;}
    else if(action>=HudToggleText && action<=HudTextEnd)settings.Toggle(action-HudToggleText);
    else return;
    pause_menus.BuildHud(settings,page);
    LayoutPause(child,pause_menus.hud,index);
    Log("hud-settings-changed",child,int(settings.preset));
}
inline void CloseReplayHud(uintptr_t child){LayoutPause(child,replay_pause_root,ReplayHudRow);}
inline void CloseTrainingResources(uintptr_t child){LayoutPause(child,pause_menus.options,PauseRowFor(pause_menus.options,OpenResources));}
inline void CloseTrainingCpu(uintptr_t child){LayoutPause(child,pause_menus.options,PauseRowFor(pause_menus.options,OpenCpu));}
inline void CloseTrainingTools(uintptr_t child){LayoutPause(child,pause_menus.options,PauseRowFor(pause_menus.options,OpenTools));}
inline void CloseTrainingTape(uintptr_t child){BuildTrainingCpuMenu();LayoutPause(child,pause_menus.cpu,PauseRowFor(pause_menus.cpu,OpenTape));}
inline void CloseTrainingMeters(uintptr_t child){LayoutPause(child,pause_menus.resources,int(ResourceOption::Count)+2);}
inline void CloseTrainingQuickSelect(uintptr_t child){
    LayoutPause(child,pause_menus.options,PauseRowFor(pause_menus.options,OpenQuickSelect));
}
using QuickNativeGet=uintptr_t(__attribute__((sysv_abi))*)();
using QuickSeatGet=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
using QuickStageGet=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t);
inline bool LocalQuickSelectContext(uintptr_t progress){
    return Readable(progress,0x1c) && Read<int>(progress+0x18)==0 &&
        Read<int>(progress+0x10)>=0 && Read<int>(progress+0x10)<=1;
}
inline std::optional<TrainingQuickSelect> CaptureTrainingQuickSelect(){
    const auto progress=Function<QuickNativeGet>(0xde310)();
    if(!LocalQuickSelectContext(progress))return {};
    const auto settings=Function<QuickNativeGet>(0x192900)();
    const auto roster=Function<QuickNativeGet>(0x108610)();
    const auto config=Function<QuickNativeGet>(0x17220)();
    if(!settings || !roster || !Readable(config,0x3d8))return {};
    const auto stage=Function<QuickStageGet>(0x1927c0)(settings);
    if(!Readable(stage,0x20))return {};
    TrainingQuickSelect draft;
    draft.stage_settings=Read<std::array<int,8>>(stage);
    draft.selection.selected[QuickSelection::StageRow]=Read<int>(config+0xc);
    for(size_t row=0;row<QuickSelection::NativeSeats.size();++row){
        const auto seat=Function<QuickSeatGet>(0x108460)(roster,int(QuickSelection::NativeSeats[row]));
        if(!Readable(seat,sizeof(NativeSelectSeat)))return {};
        auto& record=draft.seats[row];
        record=Read<NativeSelectSeat>(seat);
        const auto id=QuickSelection::ConfigRecords[row];
        const auto team=row/3;
        const auto member=Read<std::array<int,4>>(config+0x34+team*0x18);
        const auto end=std::find(member.begin(),member.end(),-1);
        const bool registered=std::find(member.begin(),end,id)!=end;
        if(registered && record[3]!=int(team))return {};
        draft.selection.selected[row]=registered?Read<int16_t>(config+0x60+id*0x94):-1;
        if(!QuickSelection::Optional(row) && draft.selection.selected[row]<0)return {};
    }
    draft.initial=draft.selection;
    return draft;
}
inline void ChangeQuickSelect(uintptr_t child,int row,int direction){
    quick_select_draft.selection.Cycle(size_t(row),direction);
    pause_menus.BuildQuickSelect(quick_select_draft.selection);
    LayoutPause(child,pause_menus.quick_select,row);
}
inline bool ApplyQuickSelection(uintptr_t character_scene){
    if(!quick_select_pending || session.phase()!=Phase::Selecting)return false;
    const auto progress=Function<QuickNativeGet>(0xde310)();
    if(!LocalQuickSelectContext(progress) || Read<uintptr_t>(character_scene)!=base+0x7be340)return false;
    const auto queue=Read<uintptr_t>(character_scene+0x20);
    const auto count=Read<int>(queue+0x140);
    const auto roster=Function<QuickNativeGet>(0x108610)();
    const auto settings=Function<QuickNativeGet>(0x192900)();
    if(!Writable(character_scene+0x37,1) || !Writable(character_scene+0x70,4) ||
       !Writable(queue+0x40,0x104) || count<0 || count>29 || !roster || !settings)return false;
    auto request=*quick_select_pending;
    std::array<uintptr_t,6> seats{};
    for(size_t row=0;row<seats.size();++row){
        seats[row]=Function<QuickSeatGet>(0x108460)(roster,int(QuickSelection::NativeSeats[row]));
        if(!Writable(seats[row],sizeof(NativeSelectSeat)))return false;
    }
    const auto native_stage=Function<QuickStageGet>(0x1927c0)(settings);
    if(!Writable(native_stage,0x20))return false;
    for(size_t row=0;row<seats.size();++row){
        auto selected=request.selection.selected[row];
        auto record=request.seats[row];
        if(request.initial.selected[row]<0 && selected>=0)
            record=Read<NativeSelectSeat>(base+0x53b830+QuickSelection::NativeSeats[row]*sizeof(NativeSelectSeat));
        record[1]=selected<0?2:0; // Native participation state, resolved or absent.
        if(selected>=0)record[2]=selected;
        if(selected!=request.initial.selected[row]){
            record[7]=-1; // Equipment is specific to the outgoing selection.
            record[9]=0;  // Start the new character at its first native skill/variant.
        }
        std::memcpy(reinterpret_cast<void*>(seats[row]),record.data(),sizeof(record));
    }
    request.stage_settings[3]=request.selection.selected[QuickSelection::StageRow];
    using SetStage=void(__attribute__((sysv_abi))*)(uintptr_t,const int*);
    Function<SetStage>(0x192770)(settings,request.stage_settings.data());
    // Combine the exit of native Character Select (106452) with the
    // confirmed offline Stage Select destination (191fd2). Scene 19 builds
    // the native match configuration and starts the original loading screen.
    using QueueScene=void(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    const auto enqueue=Function<QueueScene>(0x2b12d0);
    enqueue(queue,14,2);
    enqueue(queue,18,1);
    enqueue(queue,19,1);
    *reinterpret_cast<int*>(character_scene+0x70)=0;
    *reinterpret_cast<unsigned char*>(character_scene+0x37)|=0x40;
    quick_select_pending.reset();
    Log("quick-select-loading",character_scene,request.stage_settings[3]);
    return true;
}
inline void __attribute__((sysv_abi)) QuickSelectHandoff(void* p,int arg){
    std::lock_guard lock(gate);
    JStarsGuest::Cast<void(__attribute__((sysv_abi))*)(void*,int)>(quick_select_handoff_hook.Original())(p,arg);
    ApplyQuickSelection(reinterpret_cast<uintptr_t>(p));
}
inline void ReleaseTrainingBattleForReload(){
    token={};pause_token={};original_clock_seconds=0;
    hud_widget_cache={};ResetHudProbe();
    postko_verdict_observations=0;verdict_reports=0;stock_rearm_reports=0;
    StopDummyTape();cpu_activity={};menu_reset_requested=false;
    stamina_recovery={};
    health_recovery={};
    for(auto& health:training_health)health.pending=health.mode!=HealthMode::Normal;
    for(auto& meter:meter_settings)meter.pending=meter.preset!=MeterPreset::Normal;
}
inline int __attribute__((sysv_abi)) PauseConfirm(void* p){
    std::lock_guard lock(gate);auto child=reinterpret_cast<uintptr_t>(p);
    if(child==replay_pause_child && AtHudSettings(child)){
        if(!OwnsReplayPause(child))return -1;
        const auto index=Read<int>(child+0x54);
        if(index<0 || index>=pause_menus.hud.count)return -1;
        const auto& row=pause_menus.hud.rows[index];
        if(!(row.flags&1))return -1;
        if(row.action==HudBackText)CloseReplayHud(child);
        else {
            const auto action=row.action;
            auto settings=ReplayHudSettings();
            ChangeHudSettings(child,settings,index,action);
            if(action==HudPresetText || (action>=HudToggleText && action<=HudTextEnd))SaveReplayHudSettings(settings);
        }
        return -1;
    }
    if(child==replay_pause_child && AtReplayPauseRoot(child) && Read<int>(child+0x54)==ReplayHudRow){
        if(OwnsReplayPause(child))OpenHudSettings(child,ReplayHudSettings());
        return -1;
    }
    const bool custom=child==pause_child && (AtTrainingRoot(child)||AtTrainingOptions(child)||AtHudSettings(child)||
        AtTrainingResources(child)||AtTrainingCpu(child)||AtTrainingTools(child)||AtTrainingTape(child)||AtTrainingMeters(child)||
        AtTrainingQuickSelect(child));
    if(custom && !OwnsPause(child)){
        // Never return a private host action to the game's switch when the
        // battle token has expired; do not mutate a replacement battle either.
        return -1;
    }
    if(custom){
        struct SaveOnReturn{~SaveOnReturn(){SaveTrainingPreferences();}} save_on_return;
        session.Pause(token);
        int index=Read<int>(child+0x54);
        auto& descriptor=AtTrainingQuickSelect(child)?pause_menus.quick_select:AtTrainingMeters(child)?pause_menus.meters:
            AtTrainingTape(child)?pause_menus.tape:AtTrainingTools(child)?pause_menus.tools:
            AtTrainingCpu(child)?pause_menus.cpu:AtTrainingResources(child)?pause_menus.resources:
            AtHudSettings(child)?pause_menus.hud:AtTrainingOptions(child)?pause_menus.options:pause_menus.root;
        if(index<0 || index>=descriptor.count)return -1;
        auto& row=descriptor.rows[index];
        if(!(row.flags&1))return -1;
        if(AtTrainingQuickSelect(child)){
            if(row.action!=QuickSelectConfirm){
                ChangeQuickSelect(child,index,1);
                return -1;
            }
            if(!session.Reselect(token))return -1;
            if(tag_players){
                RestoreTagLocalSlot();
                ResetTagObservation();
                tag_clock=0;
            }
            quick_select_pending=quick_select_draft;
            ReleaseTrainingBattleForReload();
            Log("quick-select-confirmed",child);
            return 91; // Native Character Reselect is the full battle teardown.
        }
        if(AtTrainingMeters(child)){
            if(row.action==MeterBack){CloseTrainingMeters(child);return -1;}
            if(row.action>=MeterSelect && row.action<MeterBack){
                const auto meter=row.action-MeterSelect;
                meter_settings[meter].Next(meter>=2);
                pause_menus.BuildMeters(meter_settings,resource_settings);
                LayoutPause(child,pause_menus.meters,index);
            }
            return -1;
        }
        if(AtTrainingTape(child)){
            switch(row.action){
            case TapeRecord:dummy_tape.Record(dummy_hz);index=1;break;
            case TapeStop:StopDummyTape();index=dummy_tape.Size()?2:0;break;
            case TapePlay:if(dummy_tape.Play())index=1;break;
            case TapeLoop:dummy_tape.ToggleLoop();break;
            case TapeClear:dummy_tape.Clear();index=0;break;
            case TapeTarget:
                StopDummyTape();
                for(unsigned step=1;step<=3;++step){
                    const auto next=(dummy_tape_slot+step)%3;
                    if(controllable_cpu_ids[next]>=0){dummy_tape_slot=next;break;}
                }
                break;
            case TapeBack:CloseTrainingTape(child);return -1;
            default:return -1;
            }
            dummy_tape_running=dummy_tape.Mode()!=TapeMode::Idle;
            dummy_tape_status=dummy_tape.Mode();
            cpu_activity[dummy_tape_slot]={};
            BuildTrainingTapeMenu();LayoutPause(child,pause_menus.tape,index);
            Log("dummy-tape",child,int(dummy_tape.Mode()));
            return -1;
        }
        if(AtTrainingTools(child)){
            if(row.action==ToggleClock || row.action==ToggleVictory){
                auto rules=session.settings();
                if(row.action==ToggleClock)rules.infinite_match_time=!rules.infinite_match_time;
                else rules.suppress_match_completion=!rules.suppress_match_completion;
                if(ApplyPauseRules(rules))LayoutPause(child,pause_menus.tools,index);
                return -1;
            }
            switch(row.action){
            case NextSpeed:tool_settings.NextSpeed();break;
            case ToggleStates:tool_settings.action_states=!tool_settings.action_states;break;
            case ToggleHitboxes:tool_settings.hitboxes=!tool_settings.hitboxes;break;
            case ToolsBack:CloseTrainingTools(child);return -1;
            default:return -1;
            }
            PublishTools();
            tool_frame={};
            LayoutPause(child,pause_menus.tools,index);
            return -1;
        }
        if(AtTrainingCpu(child)){
            if(row.action==CpuBack)CloseTrainingCpu(child);
            if(row.action>=ControlCpu2 && row.action<=ControlCpu4){
                ChangeTrainingCpuActivity(child,row.action,1);
            }
            if(row.action==OpenTape){
                BuildTrainingTapeMenu();
                LayoutPause(child,pause_menus.tape,dummy_tape_running.load()?1:0);
            }
            return -1;
        }
        if(AtTrainingResources(child)){
            if(row.action==ResourceBack)CloseTrainingResources(child);
            else if(row.action==StaminaSelect){
                resource_settings.NextStamina();stamina_recovery={};meter_settings[0]={};meter_settings[1]={};
                LayoutPause(child,pause_menus.resources,index);
            }
            else if(row.action==VoltageSelect){
                resource_settings.NextVoltage();LayoutPause(child,pause_menus.resources,index);
            }
            else if(row.action==OpenMeters){
                pause_menus.BuildMeters(meter_settings,resource_settings);
                const auto row=std::find_if(pause_menus.meters.rows.begin(),pause_menus.meters.rows.begin()+5,
                    [](const auto& item){return item.flags&1;});
                LayoutPause(child,pause_menus.meters,int(row-pause_menus.meters.rows.begin()));
            }
            else if(row.action==PlayerHealth || row.action==EnemyHealth){
                training_health[row.action-PlayerHealth].Next();
                health_recovery[row.action-PlayerHealth]={};
                pause_menus.BuildHealth(training_health);LayoutPause(child,pause_menus.resources,index);
            }
            else if(row.action>=ResourceToggle && row.action<ResourceBack){
                resource_settings.Toggle(static_cast<ResourceOption>(row.action-ResourceToggle));
                LayoutPause(child,pause_menus.resources,index);
                if(resource_reports<32){Log("resource-settings",child,int(resource_settings.mask));++resource_reports;}
            }
            return -1;
        }
        if(row.action==OpenTraining){
            LayoutPause(child,pause_menus.options,0);Log("pause-options-open",child);return -1;
        }
        if(AtHudSettings(child)){
            if(row.action==HudBackText){CloseTrainingHud(child);return -1;}
            ChangeHudSettings(child,hud_settings,index,row.action);
            return -1;
        }
        if(AtTrainingOptions(child)){
            if(row.action==BackToPause){CloseTrainingOptions(child);return -1;}
            if(row.action==OpenHud){OpenHudSettings(child,hud_settings);return -1;}
            if(row.action==OpenResources){pause_menus.BuildHealth(training_health);LayoutPause(child,pause_menus.resources,0);return -1;}
            if(row.action==OpenCpu){BuildTrainingCpuMenu();LayoutPause(child,pause_menus.cpu,0);return -1;}
            if(row.action==OpenQuickSelect){
                if(auto draft=CaptureTrainingQuickSelect()){
                    quick_select_draft=*draft;
                    pause_menus.BuildQuickSelect(draft->selection);
                    LayoutPause(child,pause_menus.quick_select,0);
                }else Log("quick-select-roster-unavailable",child);
                return -1;
            }
            if(row.action==OpenTools){LayoutPause(child,pause_menus.tools,original_clock_seconds>0?0:1);return -1;}
            if(row.action==ResetPositions){
                menu_reset_requested=true;CloseTrainingOptions(child);return -1;
            }
            if(row.action!=ResetRules)return -1;
            hud_settings={};resource_settings={};ResetDummySettings();tool_settings={};tool_cadence={};PublishTools();
            if(ApplyPauseRules({}))LayoutPause(child,pause_menus.options,index);
            return -1;
        }
    }
    const bool training_confirmation=child==pause_child && pause_token==token &&
        Read<uintptr_t>(child)==base+0x7b3860 && Read<int>(child+0x3c0)==1 &&
        CurrentBattleContainsClock();
    // 2F7F70 saves the nested descriptor ID at +0x50 + depth * 0x58.
    const int confirmation_id=training_confirmation?Read<int>(child+0xa8):-1;
    SaveTrainingPreferences();
    const int result=JStarsGuest::Cast<NativePauseAction>(pause_confirm_hook.Original())(p);
    if (result == 90) JStarsDualView::SetSession(false);
    if(tag_players && (result==90 || result==91 || result==98)){
        if(result!=98)RestoreTagLocalSlot();
        ResetTagObservation();
        if(result!=98)tag_clock=0;
        if(result==90){
            tag_players=0;
            tag_menu_return_pending=!training_confirmation && !tag_player_only;
            tag_player_only=false;
        }
    }
    if(training_confirmation){
        if(confirmation_id==23 && result==98 && session.phase()==Phase::Paused &&
           session.Restart(token)){
            restart_pending=true;
            restart_clock_owner=token.owner;
            ReleaseTrainingBattleForReload();
            Log("restart-training",child,result);
        }
        // Native descriptor 22 returns 91 for confirmed character reselection.
        // Keep the Training selection and its settings, but release battle ownership.
        if(confirmation_id==22 && result==91 && session.phase()==Phase::Paused &&
           session.Reselect(token)){
            ReleaseTrainingBattleForReload();
            Log("reselect-training",child,result);
        }
        if(result==90){session.Leave();token={};resource_settings={};tool_settings={};ResetDummySettings();PublishTools();}
    }
    return result;
}
inline int __attribute__((sysv_abi)) PauseCancel(void* p){
    std::lock_guard lock(gate);auto child=reinterpret_cast<uintptr_t>(p);
    if(child==replay_pause_child && AtHudSettings(child)){
        if(OwnsReplayPause(child))CloseReplayHud(child);
        return -1;
    }
    if(OwnsPause(child) && AtTrainingQuickSelect(child)){CloseTrainingQuickSelect(child);return -1;}
    if(OwnsPause(child) && AtTrainingTape(child)){CloseTrainingTape(child);return -1;}
    if(OwnsPause(child) && AtTrainingMeters(child)){CloseTrainingMeters(child);return -1;}
    if(OwnsPause(child) && AtTrainingTools(child)){CloseTrainingTools(child);return -1;}
    if(OwnsPause(child) && AtTrainingCpu(child)){CloseTrainingCpu(child);return -1;}
    if(OwnsPause(child) && AtTrainingResources(child)){CloseTrainingResources(child);return -1;}
    if(OwnsPause(child) && AtHudSettings(child)){CloseTrainingHud(child);return -1;}
    if(OwnsPause(child) && AtTrainingOptions(child)){CloseTrainingOptions(child);return -1;}
    int result=JStarsGuest::Cast<NativePauseAction>(pause_cancel_hook.Original())(p);
    if(OwnsPause(child) && result==0x5e)session.Resume(token);
    return result;
}
inline int __attribute__((sysv_abi)) PauseInput(void* p){
    std::lock_guard lock(gate);auto child=reinterpret_cast<uintptr_t>(p);
    int quick_row=-1;
    int direction=0;
    if(OwnsPause(child)){
        session.Pause(token);
        consumed_reset_press=reset_chord_presses.load();
        if(tool_settings.speed==TrainingSpeed::FrameStep && read_step_input)
            tool_cadence.Allow(tool_settings.speed,read_step_input(),false);
        if((AtTrainingQuickSelect(child) || AtTrainingCpu(child)) && Read<int>(child+0x10)==3){
            quick_row=Read<int>(child+0x54);
            // Match the native pause menu's device resolution and direction masks.
            using PadQuery=int(__attribute__((sysv_abi))*)(uintptr_t,int);
            const auto pads=Function<QuickNativeGet>(0x2725f0)();
            auto index=Read<int>(child+0x24);
            if(!Function<PadQuery>(0x273d20)(pads,index) &&
                Function<PadQuery>(0x273d70)(pads,index))index=0;
            const auto pad=Function<QuickSeatGet>(0x273c50)(pads,index);
            const auto buttons=Read<unsigned>(pad+0x44);
            if(!(buttons&0x3003))
                direction=buttons&0x4004?-1:buttons&0x8008?1:0;
        }
    }
    int result=JStarsGuest::Cast<NativePauseAction>(pause_input_hook.Original())(p);
    if(result==-1 && direction && quick_row>=0 && quick_row<int(QuickSelection::StageRow+1) &&
        OwnsPause(child) && AtTrainingQuickSelect(child) && Read<int>(child+0x54)==quick_row)
        ChangeQuickSelect(child,quick_row,direction);
    if(result==-1 && direction && quick_row>=0 && quick_row<pause_menus.cpu.count &&
       OwnsPause(child) && AtTrainingCpu(child) && Read<int>(child+0x54)==quick_row &&
       ChangeTrainingCpuActivity(child,pause_menus.cpu.rows[quick_row].action,direction))SaveTrainingPreferences();
    // Options/Start is a direct return in 2f7d80, bypassing virtual Cancel.
    if(result==0x5e && child==replay_pause_child && AtHudSettings(child)){
        if(OwnsReplayPause(child))CloseReplayHud(child);
        return -1;
    }
    if(OwnsPause(child) && result==0x5e){
        if(AtTrainingQuickSelect(child)){CloseTrainingQuickSelect(child);return -1;}
        if(AtTrainingTape(child)){CloseTrainingTape(child);return -1;}
        if(AtTrainingMeters(child)){CloseTrainingMeters(child);return -1;}
        if(AtTrainingTools(child)){CloseTrainingTools(child);return -1;}
        if(AtTrainingCpu(child)){CloseTrainingCpu(child);return -1;}
        if(AtTrainingResources(child)){CloseTrainingResources(child);return -1;}
        if(AtHudSettings(child)){CloseTrainingHud(child);return -1;}
        if(AtTrainingOptions(child)){CloseTrainingOptions(child);return -1;}
        session.Resume(token);
    }
    return result;
}
// Experimental endless-stock correction, executed within the game's original
// rule tick, BEFORE its native threshold check. The third stock is never
// reached: after the second loss, re-arm one stock (2/3 -> 1/3) using the
// same authoritative counters that 0x38f80 reads. Never touch normal modes.
inline bool Writable(uintptr_t p,size_t n) {
    if(!p || n>UINTPTR_MAX-p)return false;
    const auto end=p+n;
    while(p<end){
        MEMORY_BASIC_INFORMATION m{};
        if(!VirtualQuery(reinterpret_cast<void*>(p),&m,sizeof(m)) || m.State!=MEM_COMMIT ||
           (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return false;
        const auto protect=m.Protect&0xff;
        if(protect!=PAGE_READWRITE && protect!=PAGE_WRITECOPY &&
           protect!=PAGE_EXECUTE_READWRITE && protect!=PAGE_EXECUTE_WRITECOPY)return false;
        auto next=reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize;
        if(next<=p)return false;p=std::min(next,end);
    }return true;
}
// Resource hooks run on the original gameplay callers. Resolve from the
// current scene on each admitted operation and retain no guest resource pointers.
template<class ReadValue> inline uintptr_t ResourceSceneWith(ReadValue read){
    if(!enabled || session.phase()!=Phase::Battle || !session.Owns(token))return 0;
    const auto manager=read.template operator()<uintptr_t>(base+0x7e6f40);
    auto scene=read.template operator()<uintptr_t>(manager+8);
    if(!scene)scene=read.template operator()<uintptr_t>(read.template operator()<uintptr_t>(manager)+0x88);
    if(read.template operator()<uintptr_t>(scene+0x80)!=token.owner ||
       read.template operator()<uintptr_t>(token.owner)!=base+0x7b99f0 ||
       read.template operator()<int>(token.owner+8)!=15)return 0;
    return scene;
}
// Reuse mapping checks only within one synchronous refill attempt. This
// retains no guest addresses or permissions across calls to native code.
class ResourceMemory {
    struct Region { uintptr_t begin,end;DWORD protection; };
    std::array<Region,12> regions_{};
    size_t count_=0;
public:
    DWORD Protection(uintptr_t p,size_t bytes){
        if(!p || bytes>UINTPTR_MAX-p)return 0;
        const auto end=p+bytes;
        for(size_t i=0;i<count_;++i)
            if(p>=regions_[i].begin && end<=regions_[i].end)return regions_[i].protection;
        MEMORY_BASIC_INFORMATION m{};
        if(!VirtualQuery(reinterpret_cast<const void*>(p),&m,sizeof(m)) ||
           m.State!=MEM_COMMIT || (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return 0;
        const auto begin=reinterpret_cast<uintptr_t>(m.BaseAddress);
        if(p<begin || m.RegionSize>UINTPTR_MAX-begin || end>begin+m.RegionSize)return 0;
        if(count_<regions_.size())regions_[count_++]={begin,begin+m.RegionSize,m.Protect};
        return m.Protect;
    }
    template<class T> T Get(uintptr_t p){
        T value{};
        if(Protection(p,sizeof(value)))std::memcpy(&value,reinterpret_cast<const void*>(p),sizeof(value));
        return value;
    }
    bool CanWrite(uintptr_t p,size_t bytes){
        const auto protect=Protection(p,bytes)&0xff;
        return protect==PAGE_READWRITE || protect==PAGE_WRITECOPY ||
               protect==PAGE_EXECUTE_READWRITE || protect==PAGE_EXECUTE_WRITECOPY;
    }
};
inline int FighterResourceId(uintptr_t fighter,ResourceMemory& memory){
    const auto owner=memory.Get<uintptr_t>(fighter+0x10);
    return memory.Protection(owner,0x24)?memory.Get<int>(owner+8):-1;
}
inline bool OwnsFighterResource(uintptr_t fighter,ResourceMemory& memory){
    if(!enabled || session.phase()!=Phase::Battle || !session.Owns(token))return false;
    const int id=FighterResourceId(fighter,memory);
    const auto manager=memory.Get<uintptr_t>(base+0x7e5bb8);
    const auto capacity=memory.Get<unsigned>(manager+0x98)>>1;
    if(id<0 || unsigned(id)>=capacity)return false;
    const auto entities=memory.Get<uintptr_t>(manager+0x90);
    const auto node=entities?memory.Get<uintptr_t>(entities+size_t(id)*8):0;
    if(node!=memory.Get<uintptr_t>(fighter+0x10) || !memory.Protection(node,0x24) ||
       (memory.Get<unsigned>(node+0x20)>>1)<=6)return false;
    const auto components=memory.Get<uintptr_t>(node+0x18);
    if(!components || memory.Get<uintptr_t>(components+6*8)!=fighter)return false;
    // 3b920 -> 38810 -> 8b0e0. Resolve the six primary roster records,
    // then verify component slot 6 against the entity's current object.
    const auto scene=ResourceSceneWith([&]<class T>(uintptr_t p){return memory.Get<T>(p);});
    if(!scene)return false;
    const auto teams=memory.Get<uintptr_t>(scene+0x30);
    if(!teams)return false;
    for(unsigned slot=0;slot<6;++slot){
        const auto roster=memory.Get<uintptr_t>(teams+0x20+slot*8);
        const auto actor=memory.Get<uintptr_t>(roster+8);
        if(actor && memory.Protection(actor+8,4) && memory.Get<int>(actor+8)==id)return true;
    }
    return false;
}
inline int TrainingResourceTeam(uintptr_t fighter,ResourceMemory& memory,bool infinite_health_only=false){
    if(cpu_roster_token!=token || session.phase()!=Phase::Battle || !session.Owns(token) ||
       memory.Get<uintptr_t>(fighter)!=base+0x7b1620)return -1;
    const int id=FighterResourceId(fighter,memory);
    const int team=id<0?-1:id==player_fighter?0:id==cpu_fighters[0]?1:-1;
    if(team<0 || (infinite_health_only && training_health[team].mode!=HealthMode::Infinite))return -1;
    return OwnsFighterResource(fighter,memory)?team:-1;
}
struct NativeHealth {int current,recoverable,maximum;};
inline bool ValidHealth(NativeHealth hp){
    return hp.current>0 && hp.current<=hp.recoverable && hp.recoverable<=hp.maximum && hp.maximum>=100;
}
inline void SetTrainingHealth(uintptr_t fighter,int value,int recoverable){
    const std::array<int,2> health{value,recoverable};
    std::memcpy(reinterpret_cast<void*>(fighter+0xac),health.data(),sizeof(health));
}
inline void ApplyTrainingHealthPreset(uintptr_t fighter){
    if(std::ranges::none_of(training_health,[](const HealthSetting& setting){
        return setting.pending || setting.Regenerates();
    }))return;
    ResourceMemory memory;
    const int team=TrainingResourceTeam(fighter,memory);
    if(team<0 || !memory.CanWrite(fighter+0xac,8))return;
    const auto hp=memory.Get<NativeHealth>(fighter+0xac);
    if(!ValidHealth(hp))return;
    auto& setting=training_health[team];
    if(auto target=setting.Target(hp.maximum)){
        if(setting.Regenerates()){
            auto& recovery=health_recovery[team];
            // Team settings follow the active fighter after a tag. Start a
            // fresh quiet interval when the active fighter or setting changes.
            if(recovery.fighter!=fighter || setting.pending)recovery={fighter,hp.current,{}};
            const int action=SampleFighter(FighterResourceId(fighter,memory)).action;
            const bool busy=action<0 || (action>=23 && action<=46) || (action>=84 && action<=128) ||
                JStarsTag::IsHitReaction(action) || hp.current<recovery.last_health;
            const int current=std::min(hp.current,*target);
            const int next=std::min(*target,recovery.clock.Apply(StaminaMode::Regenerate,
                current,hp.maximum,busy,dummy_hz));
            // Keep the current and recoverable bars in native order, and cap
            // both so passively recoverable damage cannot exceed the setting.
            const int recoverable=std::clamp(hp.recoverable,next,*target);
            if(next!=hp.current || recoverable!=hp.recoverable)SetTrainingHealth(fighter,next,recoverable);
            recovery.last_health=next;
        }else{
            SetTrainingHealth(fighter,*target,*target);
            JStarsLatency::Record("training_health_preset",team,*target,hp.maximum);
        }
        setting.pending=false;
    }
}
inline void ApplyTrainingStaminaPreset(uintptr_t fighter){
    if(resource_settings.Shows(ResourceOption::Stamina) ||
       (!meter_settings[0].pending && !meter_settings[1].pending))return;
    ResourceMemory memory;
    const int team=TrainingResourceTeam(fighter,memory);
    if(team<0 || !memory.CanWrite(fighter+0xb8,4) || memory.Get<int>(fighter+0xac)<=0)return;
    const auto stamina=memory.Get<StaminaValues>(fighter+0xb8);
    if(stamina.current<0 || stamina.current>stamina.capacity || stamina.capacity>StaminaMaximum)return;
    auto& setting=meter_settings[team];
    if(auto target=setting.Target(stamina.capacity)){
        std::memcpy(reinterpret_cast<void*>(fighter+0xb8),&*target,sizeof(*target));
        if(*target>stamina.current)Function<Unary>(0x5de10)(reinterpret_cast<void*>(fighter));
        setting.pending=false;
    }
}
using NativeDamage=int(__attribute__((sysv_abi))*)(void*,int,int);
inline int __attribute__((sysv_abi,noinline)) TrainingHealthDamage(void* object,int damage,int permanent_damage){
    const auto original=JStarsGuest::Cast<NativeDamage>(health_damage_hook.Original());
    if(damage>0 && JStarsBurstTypes::image){
        const int id=JStarsBurstTypes::FighterId(object);
        const auto type=JStarsBurstTypes::ActiveType(id);
        if(type==JStarsBurstTypes::Type::Effort &&
           reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x57d3f)
            JStarsBurstTypes::RetainContactHealth(object);
        JStarsBurstTypes::ApplyDefense(type,damage,permanent_damage);
    }
    int auxiliary_result{};
    if(JStarsAuxiliary::damage && JStarsAuxiliary::damage(object,damage,permanent_damage,original,auxiliary_result))
        return auxiliary_result;
    std::lock_guard lock(gate);
    const bool trace=JStarsLatency::enabled.load(std::memory_order_relaxed);
    const bool guard_configured=std::ranges::any_of(cpu_behaviors,[](auto behavior){
        return DummyBehaviorGuardsAfterHit(behavior);
    });
    if(damage<=0 || (training_health[0].mode!=HealthMode::Infinite &&
        training_health[1].mode!=HealthMode::Infinite &&
        !guard_configured && !trace))
        return original(object,damage,permanent_damage);
    const auto fighter=reinterpret_cast<uintptr_t>(object);
    if(trace && session.phase()==Phase::Battle && session.Owns(token))
        JStarsLatency::Record("training_damage_entry",static_cast<int64_t>(fighter),damage,permanent_damage);
    if(cpu_roster_token!=token || session.phase()!=Phase::Battle || !session.Owns(token))
        return original(object,damage,permanent_damage);
    ResourceMemory memory;
    const int team=TrainingResourceTeam(fighter,memory,!trace);
    const int guard_slot=guard_configured?TrainingCpuSlot(FighterResourceId(fighter,memory)):-1;
    const bool guard=guard_slot>=0 && DummyBehaviorGuardsAfterHit(cpu_behaviors[guard_slot]) &&
        !(controlled_cpus.load()&(1u<<guard_slot)) &&
        (TrainingTapeActor()!=controllable_cpu_ids[guard_slot] || dummy_tape.Mode()==TapeMode::Idle) &&
        (team>=0 || OwnsFighterResource(fighter,memory));
    if(team<0){
        if(!guard)return original(object,damage,permanent_damage);
        const int before=memory.Get<int>(fighter+0xac);
        const auto result=original(object,damage,permanent_damage);
        if(Read<int>(fighter+0xac)<before)cpu_activity[guard_slot].recovery.Hit();
        return result;
    }
    auto hp=memory.Get<NativeHealth>(fighter+0xac);
    const bool infinite=training_health[team].mode==HealthMode::Infinite &&
                        ValidHealth(hp) && hp.maximum>100 && memory.CanWrite(fighter+0xac,8);
    if(infinite && hp.current<=100){
        hp.current=hp.recoverable=hp.maximum;
        SetTrainingHealth(fighter,hp.current,hp.recoverable);
    }
    const auto result=original(object,infinite?NonlethalDamage(damage,hp.current):damage,permanent_damage);
    ResourceMemory after;
    if(trace || guard){
        const int remaining=after.Get<int>(fighter+0xac);
        if(trace && remaining<hp.current)
            JStarsLatency::Record("training_damage",team,hp.current-remaining,remaining);
        if(guard && remaining<hp.current)cpu_activity[guard_slot].recovery.Hit();
    }
    if(infinite && TrainingResourceTeam(fighter,after)==team && after.CanWrite(fighter+0xac,8))
        SetTrainingHealth(fighter,hp.maximum,hp.maximum);
    return result;
}
inline void LogResourceAdmission(ResourceOption option,uintptr_t owner){
    const unsigned bit=1u<<unsigned(option);
    if(resource_admissions&bit)return;
    resource_admissions|=bit;
    Log("resource-owner-admitted",owner,int(option));
}
inline void RefillFighterStamina(uintptr_t fighter,bool recovery_only=false){
    if(!resource_settings.Shows(ResourceOption::Stamina) || !enabled ||
       session.phase()!=Phase::Battle || !session.Owns(token))return;
    struct Sample {
        bool active=(++hud_probe_metrics.stamina_checks & 127)==0;
        HudProbeClock::time_point start=active?HudProbeClock::now():HudProbeClock::time_point{};
        ~Sample(){if(active){++hud_probe_metrics.stamina_samples;
            hud_probe_metrics.stamina_sample_ns+=HudProbeNs(start);}}
    } sample;
    ResourceMemory memory;
    if(!memory.CanWrite(fighter,0xc4))return;
    if(recovery_only && !(memory.Get<uint8_t>(fighter+0x80)&0x40))return;
    const auto values=memory.Get<StaminaValues>(fighter+0xb8);
    if(!CanRefillStamina(values) || memory.Get<uintptr_t>(fighter)!=base+0x7b1620 ||
       memory.Get<int>(fighter+0xac)<=0 || !OwnsFighterResource(fighter,memory))return;
    constexpr std::array<int,2> full{StaminaMaximum,StaminaMaximum};
    std::memcpy(reinterpret_cast<void*>(fighter+0xb8),full.data(),sizeof(full));
    ++hud_probe_metrics.stamina_writes;
    LogResourceAdmission(ResourceOption::Stamina,fighter);
}
inline void (*stamina_rate_filter)(const void*,std::array<int,3>&){};
inline void (*observe_stamina_tick)(void*){};
inline bool NativeStaminaNeedsRefill(const void* component,bool recovery_only){
    // The native updater passes a live component. Its copied descriptor
    // records the ordinal used at roster insertion (38660 -> 85fa0).
    // Training refills only ordinal zero in each of the six native seats.
    // Tag switches controller routes without changing these ordinals.
    const auto fighter=reinterpret_cast<uintptr_t>(component);
    if(TagNativeField<uintptr_t>(fighter)!=base+0x7b1620 ||
       TagNativeField<int>(fighter+0x30)>0 || TagNativeField<int>(fighter+0xac)<=0)return false;
    const auto* bytes=static_cast<const unsigned char*>(component);
    if(recovery_only && !(bytes[0x80]&0x40))return false;
    StaminaValues values;
    std::memcpy(&values,bytes+0xb8,sizeof(values));
    return CanRefillStamina(values);
}
inline void NativeStaminaTick(void* p){
    const auto fighter=reinterpret_cast<uintptr_t>(p);
    std::optional<JStarsTag::Stamina> before;
    if(tag_ready && std::ranges::any_of(tag_step_pairs,[](const auto& pair){
        return pair.load(std::memory_order_relaxed)!=0;
    })){
        const auto owner=Read<uintptr_t>(fighter+0x10);
        const int id=Read<int>(owner+8);
        if(TagMovementActor(id) && TagFighterComponent(id,6,0x7b1620)==fighter)
            if(auto meter=TagMeters(id))before=meter->stamina;
    }
    struct PreserveTagStep {
        uintptr_t fighter;std::optional<JStarsTag::Stamina> before;
        ~PreserveTagStep(){
            if(!before)return;
            const auto current=JStarsTag::ReadFighterMeters(Span(fighter,JStarsTag::MeterComponentBytes));
            if(!current)return;
            auto value=current->stamina;
            if(value.current<before->current){value.current=before->current;value.broken=before->broken;}
            value.capacity=std::max(value.capacity,before->capacity);
            if(value!=current->stamina)WriteTagStamina(fighter,value);
        }
    } preserve{fighter,before};
    auto original=JStarsGuest::Cast<Unary>(stamina_hook.Original());
    // The battle tick adds these three authored integers directly at
    // 5c538 (break recovery), 5c633 (charge capacity) and 5c670 (charge gain).
    // Scale only positive recovery values, without scaling pending debits.
    auto* fields=static_cast<unsigned char*>(p)+0x140;
    std::array<int,3> rates{};
    std::memcpy(rates.data(),fields,sizeof(rates));
    auto scaled=rates;
    if(stamina_rate_filter)stamina_rate_filter(p,scaled);
    if(JStarsBurstTypes::image){
        const int id=JStarsBurstTypes::FighterId(p);
        if(JStarsBurstTypes::StaminaLocked(id)){
            for(auto& gain:scaled)gain=std::min(gain,0);
        }else if(JStarsBurstTypes::ActiveType(id)==JStarsBurstTypes::Type::Friendship && scaled[0]>0){
            using Action=int(__attribute__((sysv_abi))*)(int);
            const int action=JStarsBurstTypes::Native<Action>(0x3fbe0)(id);
            const bool charge=action==83 || (Read<int>(fighter+0x3c)==13 && (action==93 || action==94));
            if(!charge)scaled[0]=std::min(scaled[0],INT32_MAX/3)*3;
        }
    }
    if(JStarsRate::mode==60)for(auto& gain:scaled)if(gain>0)gain=(gain+1)/2;
    std::memcpy(fields,scaled.data(),sizeof(scaled));
    original(p);
    std::memcpy(fields,rates.data(),sizeof(rates));
}
inline void __attribute__((sysv_abi)) StaminaTick(void* p){
    const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::TrainingStamina);
    if(tag_ready){
        std::lock_guard lock(gate);
        const auto fighter=reinterpret_cast<uintptr_t>(p);
        uintptr_t owner{};
        int id{};
        // Reserve recovery is owned by the tag simulation, once per admitted
        // game tick. Do not also run a charging/debit tick on the hidden actor.
        if(ReadBattleField(fighter,0x10,owner) && ReadBattleField(owner,8,id))
            for(const auto& state:tag_teams)
                if(state.suspended_actor==id && TagFighterComponent(id,6,0x7b1620)==fighter)return;
    }
    if(!enabled){
        NativeStaminaTick(p);
        if(observe_stamina_tick)observe_stamina_tick(p);
        return;
    }
    const auto fighter=reinterpret_cast<uintptr_t>(p);
    const bool locked=JStarsBurstTypes::StaminaLocked(JStarsBurstTypes::FighterId(p));
    if(!locked && NativeStaminaNeedsRefill(p,true)){
        std::lock_guard lock(gate);
        RefillFighterStamina(fighter,true);
    }
    NativeStaminaTick(p);
    if(observe_stamina_tick)observe_stamina_tick(p);
    {std::lock_guard lock(gate);
        ApplyTrainingHealthPreset(fighter);
        if(locked)return;
        if(NativeStaminaNeedsRefill(p,false))RefillFighterStamina(fighter);
        ApplyTrainingStaminaPreset(fighter);
        if(resource_settings.stamina>=StaminaMode::Regenerate && session.phase()==Phase::Battle && session.Owns(token)){
            ResourceMemory memory;
            const int team=TrainingResourceTeam(fighter,memory);
            const int id=team>=0?FighterResourceId(fighter,memory):-1;
            if(unsigned(id)<stamina_recovery.size() && memory.Get<int>(fighter+0xac)>0 && memory.CanWrite(fighter+0xb8,8)){
                const auto v=memory.Get<StaminaValues>(fighter+0xb8);
                if(v.current>=0 && v.current<=StaminaMaximum && v.capacity>0 && v.capacity<=StaminaMaximum &&
                   v.base_limit>0 && v.base_limit<=StaminaMaximum){
                    const int maximum=std::min(JStarsTag::LevelOneStamina,std::max(v.capacity,v.base_limit));
                    const auto action=SampleFighter(id).action;
                    const bool attack=(action>=23 && action<=46)||(action>=84 && action<=128);
                    int next=stamina_recovery[id].Apply(resource_settings.stamina,v.current,maximum,attack,dummy_hz);
                    if(next>v.current && JStarsBurstTypes::StaminaBurstPenalty(id,p)==
                       JStarsBurstTypes::StaminaPenalty::DelayedPassive)next=v.current;
                    const int cap=resource_settings.stamina==StaminaMode::Quarter?maximum/4:
                        resource_settings.stamina==StaminaMode::Half?maximum/2:
                        resource_settings.stamina==StaminaMode::ThreeQuarter?maximum*3/4:maximum;
                    if(resource_settings.stamina!=StaminaMode::Regenerate)next=std::min(next,cap);
                    const std::array values{next,std::max(next,v.capacity)};
                    std::memcpy(reinterpret_cast<void*>(fighter+0xb8),values.data(),sizeof(values));
                    // A 25/50/75% ceiling may sit below the native full-meter
                    // break-recovery threshold. Finish the training recovery at
                    // its selected ceiling instead of leaving permanent break.
                    if(next>=cap && stamina_recovery[id].quiet_ticks>=3*dummy_hz){
                        auto status=Read<uint8_t>(fighter+0x80);status&=~0x40;
                        if(Writable(fighter+0x80,1))std::memcpy(reinterpret_cast<void*>(fighter+0x80),&status,1);
                    }
                }
            }
        }
    }
}
inline void ExpireSupportCooldown(uintptr_t support){
    if(!resource_settings.Shows(ResourceOption::SupportCooldown) || !enabled ||
       session.phase()!=Phase::Battle || !session.Owns(token))return;
    ResourceMemory memory;
    if(!memory.CanWrite(support,0x4c) ||
       memory.Get<uintptr_t>(support)!=base+0x7b1520 ||
       memory.Get<uintptr_t>(support+0x30)!=base+0x7d4740 ||
       memory.Get<int>(support+0x38)!=1)return;
    const float elapsed=memory.Get<float>(support+0x3c),duration=memory.Get<float>(support+0x48);
    if(!std::isfinite(duration) || !(elapsed>=0.f && elapsed<duration))return;
    const auto scene=ResourceSceneWith([&]<class T>(uintptr_t p){return memory.Get<T>(p);});
    if(!scene)return;
    const auto owner=memory.Get<uintptr_t>(support+0x10);
    if(!memory.Protection(owner,0x24))return;
    const auto id=memory.Get<int>(owner+8);
    const auto manager=memory.Get<uintptr_t>(base+0x7e5bb8);
    const auto entities=memory.Get<uintptr_t>(manager+0x90);
    const auto components=memory.Get<uintptr_t>(owner+0x18);
    if(!entities || id<0 || unsigned(id)>=(memory.Get<unsigned>(manager+0x98)>>1) ||
       memory.Get<uintptr_t>(entities+size_t(id)*8)!=owner ||
       !components || (memory.Get<unsigned>(owner+0x20)>>1)<=14 ||
       memory.Get<uintptr_t>(components+14*8)!=support)return;
    const auto teams=memory.Get<uintptr_t>(scene+0x30);
    if(!teams)return;
    // The game's 3cc50 -> 38810 path resolves each team's support roster
    // index (+1c), then its actor. Admit only those two current roster owners.
    for(unsigned team=0;team<2;++team){
        const auto slot=memory.Get<int>(teams+0x9c+team*0x40);
        if(slot<0 || slot>=6)continue;
        const auto roster=memory.Get<uintptr_t>(teams+0x20+size_t(slot)*8);
        const auto actor=memory.Get<uintptr_t>(roster+8);
        if(!actor || !memory.Protection(actor+8,4) || memory.Get<int>(actor+8)!=id)continue;
        // 55770 still advances, checks and resets the native timer. The
        // secondary timer (+50) and support actor lifecycle are untouched.
        std::memcpy(reinterpret_cast<void*>(support+0x3c),&duration,sizeof(duration));
        LogResourceAdmission(ResourceOption::SupportCooldown,support);
        return;
    }
}
inline void __attribute__((sysv_abi)) SupportCooldownTick(void* p){
    {std::lock_guard lock(gate);ExpireSupportCooldown(reinterpret_cast<uintptr_t>(p));}
    JStarsGuest::Cast<Unary>(support_cooldown_hook.Original())(p);
}
inline bool OwnsVoltage(uintptr_t owner,ResourceMemory& memory){
    return owner && memory.Get<uintptr_t>(base+0x7e5c18)==owner &&
        memory.Get<uintptr_t>(owner)==base+0x7b3570 &&
        ResourceSceneWith([&]<class T>(uintptr_t p){return memory.Get<T>(p);});
}
inline void RefillVoltage(){
    if((resource_settings.mask&6u)==0 && !meter_settings[2].pending && !meter_settings[3].pending)return;
    if(!enabled || session.phase()!=Phase::Battle || !session.Owns(token))return;
    ++hud_probe_metrics.voltage_checks;
    ResourceMemory memory;
    const auto owner=memory.Get<uintptr_t>(base+0x7e5c18);
    if((!memory.Protection(owner,0x154) && !Readable(owner,0x154)) ||
       memory.Get<uintptr_t>(owner)!=base+0x7b3570 ||
       memory.Get<int>(owner+8)!=0 || !memory.Get<int>(owner+0x150))return;
    const std::array current{memory.Get<int>(owner+0x140),memory.Get<int>(owner+0x144)};
    struct Adjustment {int delta{};bool apply_preset{};};
    std::array<Adjustment,2> changes{};
    for(unsigned team=0;team<2;++team){
        const auto infinite=team==0?ResourceOption::Voltage1:ResourceOption::Voltage2;
        auto& change=changes[team];
        change.delta=VoltageRefill(resource_settings,team,current[team]);
        if(!resource_settings.Shows(infinite) && current[team]>=0 && current[team]<=VoltageMaximum)
            if(auto target=meter_settings[team+2].Target(VoltageMaximum))
                change={*target-current[team],true};
    }
    // A full meter requires no scene traversal or writable-memory check.
    if(std::ranges::none_of(changes,[](auto change){return change.delta || change.apply_preset;}))return;
    ++hud_probe_metrics.voltage_owner_checks;
    if(!OwnsVoltage(owner,memory))return;
    using Gain=void(__attribute__((sysv_abi))*)(void*,unsigned,int);
    for(unsigned team=0;team<2;++team){
        const auto [delta,apply_preset]=changes[team];
        if(!(delta || apply_preset) || !memory.CanWrite(owner+0x140+team*4,4))continue;
        if(apply_preset)meter_settings[team+2].pending=false;
        if(delta){
            Function<Gain>(0x8f2d0)(reinterpret_cast<void*>(owner),team,delta);
            ++hud_probe_metrics.voltage_writes;
            LogResourceAdmission(team==0?ResourceOption::Voltage1:ResourceOption::Voltage2,owner);
        }
    }
}
inline void __attribute__((sysv_abi)) BurstDuration(void* p){
    std::lock_guard lock(gate);
    const auto original=JStarsGuest::Cast<Unary>(burst_duration_hook.Original());
    const bool training_hold=resource_settings.Shows(ResourceOption::Burst) &&
        session.phase()==Phase::Battle && session.Owns(token);
    const bool battle_hold=hold_burst_timer && hold_burst_timer(p);
    if(!training_hold && !battle_hold){
        original(p);return;
    }
    const auto owner=reinterpret_cast<uintptr_t>(p),timer=owner+0x20;
    ResourceMemory memory;
    const int state=memory.Get<int>(owner+8);
    if(state!=3 || (!memory.Protection(owner,0x3c) && !Readable(owner,0x3c)) ||
       memory.Get<uintptr_t>(timer)!=base+0x7d4740){
        original(p);return;
    }
    const float step=memory.Get<float>(timer+0x14);
    if(!CanHoldBurstTimer(state,memory.Get<int>(owner+0x10),
         memory.Get<int>(timer+8),memory.Get<float>(timer+0xc),step,memory.Get<float>(timer+0x18)) ||
       memory.Get<uintptr_t>(base+0x7d4740+0x20)!=base+0x2f2df0 ||
       memory.Get<uintptr_t>(base+0x7e5c18)!=owner ||
       memory.Get<uintptr_t>(owner)!=base+0x7b3570 ||
       (!battle_hold && !OwnsVoltage(owner,memory)) || !memory.CanWrite(timer+0x14,4)){
        original(p);return;
    }
    // 8ed70 advances this timer and evaluates expiry. Temporarily zero only
    // the rate of advance, keeping the original dispatch and all other guards.
    constexpr float zero=0;
    std::memcpy(reinterpret_cast<void*>(timer+0x14),&zero,4);
    if(training_hold)LogResourceAdmission(ResourceOption::Burst,owner);
    original(p);
    ResourceMemory after;
    if(after.Get<uintptr_t>(base+0x7e5c18)==owner && after.Get<int>(owner+8)==3 &&
       after.Get<uintptr_t>(timer)==base+0x7d4740 && after.Get<float>(timer+0x14)==0 &&
       after.CanWrite(timer+0x14,4))std::memcpy(reinterpret_cast<void*>(timer+0x14),&step,4);
}
inline void __attribute__((sysv_abi)) SpendUltimateCharge(void* p,int fighter){
    if(enabled){
        std::lock_guard lock(gate);
        if(resource_settings.Shows(ResourceOption::Burst) &&
           session.phase()==Phase::Battle && session.Owns(token)){
            ResourceMemory memory;
            const auto owner=reinterpret_cast<uintptr_t>(p);
            // The native ultimate-start routine adds the move's charge cost to
            // both elapsed-time fields, separate from the ordinary Burst tick.
            // During the owned active Training Burst, leave both fields intact.
            if(OwnsVoltage(owner,memory) && memory.Get<int>(owner+8)==3 &&
               unsigned(memory.Get<int>(owner+0x10))<2 &&
               memory.Get<uintptr_t>(owner+0x20)==base+0x7d4740 &&
               memory.Get<int>(owner+0x28)==1)return;
        }
    }
    using Spend=void(__attribute__((sysv_abi))*)(void*,int);
    JStarsGuest::Cast<Spend>(ultimate_charge_hook.Original())(p,fighter);
}
using RuleManager=uintptr_t(__attribute__((sysv_abi))*)();
inline void RearmStockBeforeVerdict() {
    if(!admitted_rule || session.phase()!=Phase::Battle ||
       !session.SuppressMatchCompletion(token))return;
    // The original verdict callback resolves and reads these same counters
    // unconditionally. Reacquire its result after any synchronous reset.
    using Result=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t);
    const auto manager=Function<RuleManager>(0xd3790)();
    if(!manager)return;
    const auto teams=Function<Result>(0xd3930)(manager);
    std::array<int,18> counters;
    if(!ReadBattleField(teams,0xa8,counters))return;
    for(unsigned team=0;team<2;++team){
        const uintptr_t counter=teams+0xa8+team*0x40;
        const int current=counters[team*16];
        const int limit=counters[team*16+1];
        const auto replacement=JStarsTraining::RearmStock(current,limit);
        if(!replacement || !Writable(counter,sizeof(int)))continue;
        const int next=*replacement;
        std::memcpy(reinterpret_cast<void*>(counter),&next,sizeof(next));
        if(stock_rearm_reports<32){
            std::printf("JSTARS_TRAINING stock-rearmed team=%u from=%d to=%d limit=%d manager=%llx rule=%llx\n",
                team,current,next,limit,static_cast<unsigned long long>(teams),
                static_cast<unsigned long long>(admitted_rule));
            std::fflush(stdout);++stock_rearm_reports;
        }
    }
}
inline int __attribute__((sysv_abi)) RuleDispatch(void* p){
    const JStarsStageFrameProfile::Scope timing(JStarsStageFrameProfile::TrainingRules);
    std::lock_guard lock(gate);auto prior=admitted_rule;
    {
        const JStarsStageFrameProfile::Scope checks(JStarsStageFrameProfile::TrainingRuleChecks);
        admitted_rule=CurrentBattleContainsClock()?reinterpret_cast<uintptr_t>(p):0;
        if(admitted_rule){
            SetupTrainingFighters();
            ResetTrainingPositions();
            RearmStockBeforeVerdict();
            RefillVoltage();
        }
    }
    using Decide=int(__attribute__((sysv_abi))*)(void*);
    int result=JStarsGuest::Cast<Decide>(rule_hook.Original())(p);
    HudProbeReport();
    admitted_rule=prior;return result;
}
// Read-only snapshot of the exact 0x38f80 team-threshold inputs used by
// a0830, plus the native result flags. Called only from its live verdict hook.
// The original d3790 -> d3930 getter is implemented here with the same
// validated scene-pointer chain, avoiding extra guest calls and writes.
inline void LogTerminalThreshold(int reason,uintptr_t rule,uint64_t occurrence) {
    const auto manager=Read<uintptr_t>(base+0x7e6f40); // d3790 singleton
    auto scene=Read<uintptr_t>(manager+8);
    if(!scene)scene=Read<uintptr_t>(Read<uintptr_t>(manager)+0x88);
    const auto teams=Read<uintptr_t>(scene+0x30); // d3930 result
    const bool available=Readable(teams,0xf0);
    const int team0_current=available?Read<int>(teams+0xa8):0;
    const int team0_limit=available?Read<int>(teams+0xac):0;
    const int team1_current=available?Read<int>(teams+0xe8):0;
    const int team1_limit=available?Read<int>(teams+0xec):0;
    const auto result=Read<uintptr_t>(base+0x7e5d88); // 9d9c0 singleton
    const bool result_available=Readable(result,0x10);
    const uint32_t result0=result_available?Read<uint32_t>(result):0;
    const uint32_t result1=result_available?Read<uint32_t>(result+4):0;
    std::printf("JSTARS_TRAINING postko-diagnostic event=%llu reason=%d rule=%llx "
                "team_manager=%llx values_valid=%d "
                "team0=%d/%d team1=%d/%d result_flags=%08x:%08x "
                "result_valid=%d training=%d prevent=%d phase=%d clock=%llx\n",
        static_cast<unsigned long long>(occurrence),reason,
        static_cast<unsigned long long>(rule),static_cast<unsigned long long>(teams),
        static_cast<int>(available),team0_current,team0_limit,team1_current,team1_limit,
        result0,result1,static_cast<int>(result_available),
        static_cast<int>(session.Owns(token)),
        static_cast<int>(session.SuppressMatchCompletion(token)),
        static_cast<int>(session.phase()),static_cast<unsigned long long>(token.owner));
    std::fflush(stdout);
}
inline int __attribute__((sysv_abi)) Verdict(void* p,int reason,void* bits){
    std::lock_guard lock(gate);
    const bool admitted=admitted_rule==reinterpret_cast<uintptr_t>(p) &&
        session.Owns(token) && bits && reason>=1 && reason<=4;
    if(admitted){
        ++postko_verdict_observations;
        const auto n=postko_verdict_observations;
        // Sample initial entries and approximately 0.5s/2s/10s if called at 60 Hz.
        // Event counts are NOT guaranteed to correspond to individual frames.
        if(n<=4 || n==30 || n==120 || n==600) LogTerminalThreshold(reason,admitted_rule,n);
    }
    if(admitted && session.SuppressMatchCompletion(token) && verdict_reports<8){
        Log("automatic-result-suppressed",admitted_rule,reason);++verdict_reports;
    }
    return EvaluateTrainingVerdict(session,token,admitted_rule,p,reason,bits,
        JStarsGuest::Cast<NativeVerdict>(verdict_hook.Original()));
}
template<class Add> void PreparePauseHooks(Add& add){
    add(pause_layout_hook,0x2f6b60,"554889e54157415641554154534883ec38",JStarsGuest::Address(&PauseLayout));
    add(pause_confirm_hook,0x2f7f70,"554889e54157415653504889fb486383c0030000",JStarsGuest::Address(&PauseConfirm));
    add(pause_cancel_hook,0x2f8090,"554889e54156534889fb83bbc003000000",JStarsGuest::Address(&PauseCancel));
    add(pause_index_hook,0x2f8120,"486387c0030000486bc0588b440754",JStarsGuest::Address(&PauseIndex));
    add(pause_text_hook,0x3436d0,"4863c6488d044048c1e0044863440710",JStarsGuest::Address(&PauseText));
    add(pause_input_hook,0x2f7d80,"554889e541574156415541545350",JStarsGuest::Address(&PauseInput));
}
template<class Add> void PrepareResourceHooks(Add& add){
    add(support_cooldown_hook,0x55770,"554889e553504889fbbf02000000",JStarsGuest::Address(&SupportCooldownTick));
    add(stamina_hook,0x5c4f0,"554889e54157415653504889fb488b03",JStarsGuest::Address(&StaminaTick));
    add(burst_duration_hook,0x8ed70,"554889e54156534889fb837b2801",JStarsGuest::Address(&BurstDuration));
    add(ultimate_charge_hook,0x8f310,"554889e54157415653504189f64889fb",JStarsGuest::Address(&SpendUltimateCharge));
}
template<class Add> void PrepareBattlePhaseHooks(Add& add){
    if(!battle_collision_hook.Size())
        add(battle_collision_hook,0x375d0,"554889e5415653e8b4f2fdff85c0",
            reinterpret_cast<uintptr_t>(&TrainingBattlePhase<battle_collision_hook>));
    if(!battle_finalize_hook.Size())
        add(battle_finalize_hook,0x376e0,"554889e5415653e8a4f1fdff85c0",
            reinterpret_cast<uintptr_t>(&TrainingBattlePhase<battle_finalize_hook>));
    if(observe_native_phase||around_native_battle_driver)
        add(native_battle_driver_hook,0x912e0,"554889e54157415653504989ffe89e240400",
            reinterpret_cast<uintptr_t>(&ObserveNativeBattleCall<native_battle_driver_hook,0x912e0>));
    if(observe_native_phase)
        add(native_battle_phase_four_hook,0x377c0,"554889e541574156415541545350",
            reinterpret_cast<uintptr_t>(&ObserveNativeBattleCall<native_battle_phase_four_hook,0x377c0>));
}

template<class Add> void PrepareHealthHook(Add& add){
    JStarsAuxiliary::damage_routed=true;
    add(health_damage_hook,0x5dfa0,"554889e54156534889fb448b83ac000000",
        JStarsGuest::Address(&TrainingHealthDamage));
}
template<class Add> void PrepareHudHooks(Add& add){
    add(hud_hook,0xb3760,"554889e54157415653504889fb837b2c00",JStarsGuest::Address(&HudRender));
}
inline JStarsStagePerfContext::FrameContext CapturePresentationContext(){
    using namespace JStarsStagePerfContext;
    FrameContext state;
    state.map=map_id.load(std::memory_order_relaxed);
    if(state.map>=0 && JStarsGalleryReplay::stage_map.load(std::memory_order_relaxed)==state.map)
        state.stage_variant=JStarsGalleryReplay::stage_destroyed.load(std::memory_order_relaxed);
    std::unique_lock lock(gate,std::try_to_lock);
    if(!lock)return state;
    const bool gallery=gallery_camera_scene.load(std::memory_order_relaxed);
    const bool training=enabled && session.Owns(token);
    state.view.scene=gallery?Scene::Replay:(training?Scene::Training:Scene::Battle);
    if(free_camera_enabled.load(std::memory_order_relaxed)){
        switch(free_camera_tracking.load(std::memory_order_relaxed)){
        case JStarsFreeCamera::Tracking::Manual:state.view.camera=Camera::Manual;break;
        case JStarsFreeCamera::Tracking::Orbital:state.view.camera=Camera::Orbital;break;
        case JStarsFreeCamera::Tracking::Follow:state.view.camera=Camera::Follow;break;
        }
    }
    if(gallery || training)
        state.view.hud_mask=HudVisibilityMask(gallery?ReplayHudSettings():hud_settings);
    return state;
}

inline void Prepare(uintptr_t address,size_t size,bool burst_types=false){
    if(burst_types)PrepareTsunaAssistPlacement(address,size);
    if(JStarsPerformance::DetailedEnabled())JStarsStagePerfContext::capture_context=&CapturePresentationContext;
    if(JStarsGalleryReplay::enabled || free_camera_feature)PrepareFreeCameraRenderer(address,size);
    if(!enabled && (JStarsRate::mode==60 || JStarsTag::preview_enabled || burst_types)){
        auto patch=stamina_hook.Prepare(address,size,0x5c4f0,
            JStarsMods::Hex("554889e54157415653504889fb488b03"),
            JStarsGuest::Address(&StaminaTick));
        patch.owner="builtin-fps60:stamina-recovery";
        JStarsMods::plan.patches.push_back(std::move(patch));
    }
    if(!enabled && !JStarsTag::preview_enabled){
        if(burst_types){
            base=address;
            auto add=[&](EntryHook& hook,size_t rva,const char* before,uintptr_t callback){
                JStarsMods::plan.patches.push_back(hook.Prepare(base,size,rva,JStarsMods::Hex(before),callback));
            };
            PrepareHealthHook(add);
            add(burst_duration_hook,0x8ed70,"554889e54156534889fb837b2801",
                JStarsGuest::Address(&BurstDuration));
        }
        if(follow_camera_observer){
            base=address;
            auto patch=tag_camera_follow_hook.Prepare(base,size,0x48200,
                JStarsMods::Hex("554889e54157415641554154534881ec18010000"),
                JStarsGuest::Address(&TagCameraFollow));
            patch.owner="launcher:auto-lock-shoulder-camera";
            JStarsMods::plan.patches.push_back(std::move(patch));
        }
        if (JStarsDualView::enabled || JStarsGalleryReplay::enabled) {
            base = address;
            const auto add_session_hook = [&](EntryHook& hook, size_t rva,
                                              const char* prefix, uintptr_t callback) {
                auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
                patch.owner = "graphics:local-dual-session";
                JStarsMods::plan.patches.push_back(std::move(patch));
            };
            add_session_hook(init_hook, 0x137f00, "554889e5415741564154534881e4e0ffffff",
                             JStarsGuest::Address(&MenuInit));
            add_session_hook(dispatch_hook, 0x136560, "554889e54157415641554154534881e4e0ffffff",
                             JStarsGuest::Address(&MenuDispatchHook));
            if(!JStarsGalleryReplay::enabled)
                add_session_hook(pause_confirm_hook, 0x2f7f70, "554889e54157415653504889fb486383c0030000",
                                 JStarsGuest::Address(&PauseConfirm));
        }
        if(JStarsGalleryReplay::enabled){
            base=address;
            auto add=[&](EntryHook& hook,size_t rva,const char* prefix,uintptr_t callback){
                JStarsMods::plan.patches.push_back(hook.Prepare(base,size,rva,JStarsMods::Hex(prefix),callback));
            };
            add(render_hook,0x1fbbc0,"554889e54157415641554154534883ec48",JStarsGuest::Address(&RenderHook));
            PreparePauseHooks(add);
            PrepareHudHooks(add);
            JStarsMods::plan.patches.push_back(clock_ctor_hook.Prepare(base,size,0xb0ab0,
                JStarsMods::Hex("554889e54156534889fbbe0f000000"),JStarsGuest::Address(&ClockCtor)));
        }
        if (burst_types || observe_battle_tick || observe_native_phase || JStarsStageFrameProfile::enabled ||
            JStarsGalleryReplay::enabled) {
            base = address;
            JStarsMods::plan.patches.push_back(battle_tick_hook.Prepare(base, size, 0x37250,
                JStarsMods::Hex("554889e541574156415541545350"),
                JStarsGuest::Address(&TrainingBattleTick)));
        }
        if(observe_native_phase||around_native_battle_driver){
            base=address;
            const auto add_phase=[&](EntryHook& hook,size_t rva,const char* prefix,uintptr_t callback){
                auto patch=hook.Prepare(base,size,rva,JStarsMods::Hex(prefix),callback);
                patch.owner="diagnostic:native-phase-observer";
                JStarsMods::plan.patches.push_back(std::move(patch));
            };
            PrepareBattlePhaseHooks(add_phase);
        }
        if ((observe_fighter_input || JStarsGalleryReplay::enabled || JStarsBattleCamera::enabled ||
             JStarsLatency::enabled.load(std::memory_order_relaxed)) &&
            !JStarsOnline::friendly_formats && !JStarsOnline::roster_trace_enabled) {
            base = address;
            JStarsMods::plan.patches.push_back(cpu_input_hook.Prepare(base, size, 0x84e20,
                JStarsMods::Hex("554889e54157415641554154534883ec18"),
                JStarsGuest::Address(&TrainingCpuInput)));
        }
        if(JStarsOnline::friendly_formats || JStarsOnline::roster_trace_enabled){
            base=address;
            auto& patches=JStarsMods::plan.patches;
            if(JStarsOnline::friendly_formats)
            {
                patches.push_back(online_channel_tick_hook.Prepare(base,size,0x2b3590,
                    JStarsMods::Hex("554889e54157415653504989ffe8ce8a0000"),
                    JStarsGuest::Address(&TraceOnlineChannelTick)));
                patches.push_back(online_friendly_enter_hook.Prepare(base,size,0x1a39c0,
                    JStarsMods::Hex("554889e54157415653504989ffe80e8b0000"),
                    JStarsGuest::Address(&EnterOnlineFriendly)));
                patches.push_back(online_ranked_enter_hook.Prepare(base,size,0x1b36a0,
                    JStarsMods::Hex("554889e5415741564154534989fc"),
                    JStarsGuest::Address(&EnterOnlineRanked)));
                const auto prefix=JStarsMods::Hex("554889e5415741564155415453504889fb");
                patches.push_back(online_channel_create_hook.Prepare(base,size,0x1a4120,prefix,
                    JStarsGuest::Address(&OnlineChannelCreate)));
                patches.push_back(online_channel_search_hook.Prepare(base,size,0x1a4620,prefix,
                    JStarsGuest::Address(&OnlineChannelSearch)));
            }
            if(JStarsOnline::friendly_formats)
                patches.push_back(online_roster_builder_hook.Prepare(base,size,0x1d96d0,
                    JStarsMods::Hex("554889e54157415641554154534881e4e0ffffff"),
                    JStarsGuest::Address(&BuildOnlineDuelRoster)));
            patches.push_back(cpu_input_hook.Prepare(base,size,0x84e20,
                JStarsMods::Hex("554889e54157415641554154534883ec18"),
                JStarsGuest::Address(&TrainingCpuInput)));
            patches.push_back(online_battle_config_hook.Prepare(base,size,0x90920,
                JStarsMods::Hex("554889e54157415641554154534883ec58"),
                JStarsGuest::Address(&TraceOnlineBattleConfig)));
            patches.push_back(online_team_copy_hook.Prepare(base,size,0x17550,
                JStarsMods::Hex("4863c6488d0440488b4a1048894cc740"),
                JStarsGuest::Address(&TraceOnlineTeamCopy)));
            std::ranges::sort(patches,{},&JStarsMods::Patch::rva);
        }
        return;
    }
    hud_probe_mode=HudProbeEnvironment();ResetHudProbe();
    JStarsMods::Require(!base && size>=0x81ac40,"invalid Training module");base=address;
    auto& patches=JStarsMods::plan.patches;
    auto add=[&](EntryHook& hook,size_t rva,const char* before,uintptr_t callback){patches.push_back(hook.Prepare(base,size,rva,JStarsMods::Hex(before),callback));};
    add(init_hook,0x137f00,"554889e5415741564154534881e4e0ffffff",JStarsGuest::Address(&MenuInit));
    add(dispatch_hook,0x136560,"554889e54157415641554154534881e4e0ffffff",JStarsGuest::Address(&MenuDispatchHook));
    add(widget_hook,0x13b090,"554889e54157415641554154534881ecd8010000",JStarsGuest::Address(&WidgetUpdate));
    if(free_camera_feature || JStarsTag::preview_enabled || follow_camera_observer)
        add(tag_camera_follow_hook,0x48200,"554889e54157415641554154534881ec18010000",
            JStarsGuest::Address(&TagCameraFollow));
    if(JStarsTag::preview_enabled){
        add(tag_target_prune_hook,0x69850,"554889e54157415641554154534883ec38",
            JStarsGuest::Address(&PruneTagTargets));
        add(tag_camera_lock_hook,0x47240,"554889e54157415641554154534883ec58",
            reinterpret_cast<uintptr_t>(&TagCameraTargetUpdate<tag_camera_lock_hook>));
        add(tag_camera_effect_hook,0x47990,"554889e541574156534881ec88000000",
            reinterpret_cast<uintptr_t>(&TagCameraTargetUpdate<tag_camera_effect_hook>));
        add(tag_camera_transition_hook,0x4a9c0,"554889e5415741564154534883ec30",
            JStarsGuest::Address(&TagCameraTransition));
        add(tag_card_role_hook,0x10edb0,"554889e54157415641554154534883ec28",
            JStarsGuest::Address(&TagCardRole));
        add(tag_setup_hook,0x113ee0,"554889e54156534989f64889fb418b4628",JStarsGuest::Address(&TagSetupExchange));
        add(tag_select_roster_hook,0x1115c0,"554889e54157415653504989f64889fb",
            JStarsGuest::Address(&TagSelectRosterExchange));
        add(tag_player_edit_hook,0x113290,"554889e54157415641554154534883ec38",JStarsGuest::Address(&TagPlayerEdit));
        add(tag_setup_text_hook,0x112510,"554889e54157415641554154534883ec18",reinterpret_cast<uintptr_t>(&TagSetupText<tag_setup_text_hook,false>));
        add(tag_compare_text_hook,0x112af0,"554889e5415741564154534889fb",reinterpret_cast<uintptr_t>(&TagSetupText<tag_compare_text_hook,true>));
        add(tag_burst_collect_hook,0x8fae0,"554889e5415741564154534883ec20",
            JStarsGuest::Address(&TagBurstCollect));
        add(tag_lifecycle_event_hook,0x8b110,"554889e54157415641554154534883ec48",
            JStarsGuest::Address(&TagLifecycleEvent));
        add(tag_cpu_events_hook,0x9f60,"554889e54157415641554154534883ec58",
            JStarsGuest::Address(&CpuTagAiEvents));
        add(tag_cpu_perception_hook,0x7e40,"554889e541574156415541545350",
            JStarsGuest::Address(&CpuTagPerception));
        add(tag_cpu_plan_hook,0x3ab0,"554889e553504889fbe892240100",
            JStarsGuest::Address(&CpuTagAiPlan));
        add(tag_body_push_hook,0x4e1f0,"554889e5415741564154534881eca0000000",
            JStarsGuest::Address(&TagBodyPush));
        add(tag_marker_hook,0x8c640,"554889e5415741564154534189cc4989d6",JStarsGuest::Address(&TagOverheadMarker));
        add(tag_player_panel_hook,0x8c5d0,"554889e54157415653504189d74989f6",JStarsGuest::Address(&TagPlayerPanel));
        add(tag_cooldown_hud_hook,0xbe1d0,"554889e54157415641554154534881e4e0ffffff",JStarsGuest::Address(&TagCooldownHudUpdate));
        add(tag_stream_voice_hook,0x94100,"89c889d189f2488b7750488b36f60602",JStarsGuest::Address(&TagStreamVoice));
        add(tag_action_voice_hook,0x75880,"554889e541574156415541545350",JStarsGuest::Address(&TagActionVoice));
        add(tag_voice_stop_hook,0x94160,"554889e54156534889fb488b8320010000",JStarsGuest::Address(&TagStopVoice));
        const auto target_accessor=[&](size_t rva,const char* bytes,uintptr_t callback){
            auto before=JStarsMods::Hex(bytes);
            std::vector<unsigned char> after(before.size(),0x90);
            const unsigned char jump[]={0xff,0x25,0,0,0,0};
            std::memcpy(after.data(),jump,sizeof(jump));
            std::memcpy(after.data()+sizeof(jump),&callback,sizeof(callback));
            patches.push_back({"tag:target-accessor",rva,std::move(before),std::move(after)});
        };
        target_accessor(0x6a1b0,"488b8ff8010000b8ffffffff4885c9740b488b49104885c974028b01c3",
                       reinterpret_cast<uintptr_t>(&TagTarget<false>));
        target_accessor(0x6a1d0,"488b8ff8010000b8ffffffff4885c97411488b49104885c974088379100074028b01c3",
                       reinterpret_cast<uintptr_t>(&TagTarget<true>));
        target_accessor(0x52ab10,"8b4728c3909090909090909090909090",
                       JStarsGuest::Address(&TagLockFlag));
    }
    add(render_hook,0x1fbbc0,"554889e54157415641554154534883ec48",JStarsGuest::Address(&RenderHook));
    add(clock_ctor_hook,0xb0ab0,"554889e54156534889fbbe0f000000",JStarsGuest::Address(&ClockCtor));
    add(cpu_input_hook,0x84e20,"554889e54157415641554154534883ec18",JStarsGuest::Address(&TrainingCpuInput));
    add(battle_tick_hook,0x37250,"554889e541574156415541545350",JStarsGuest::Address(&TrainingBattleTick));
    if(JStarsOnline::friendly_formats || JStarsOnline::roster_trace_enabled){
        if(JStarsOnline::friendly_formats){
            add(online_channel_tick_hook,0x2b3590,"554889e54157415653504989ffe8ce8a0000",JStarsGuest::Address(&TraceOnlineChannelTick));
            add(online_friendly_enter_hook,0x1a39c0,"554889e54157415653504989ffe80e8b0000",JStarsGuest::Address(&EnterOnlineFriendly));
            add(online_ranked_enter_hook,0x1b36a0,"554889e5415741564154534989fc",JStarsGuest::Address(&EnterOnlineRanked));
            const char* prefix="554889e5415741564155415453504889fb";
            add(online_channel_create_hook,0x1a4120,prefix,JStarsGuest::Address(&OnlineChannelCreate));
            add(online_channel_search_hook,0x1a4620,prefix,JStarsGuest::Address(&OnlineChannelSearch));
            add(online_roster_builder_hook,0x1d96d0,"554889e54157415641554154534881e4e0ffffff",JStarsGuest::Address(&BuildOnlineDuelRoster));
        }
        add(online_battle_config_hook,0x90920,"554889e54157415641554154534883ec58",JStarsGuest::Address(&TraceOnlineBattleConfig));
        add(online_team_copy_hook,0x17550,"4863c6488d0440488b4a1048894cc740",JStarsGuest::Address(&TraceOnlineTeamCopy));
    }
    if(!enabled){
        if(observe_native_phase||around_native_battle_driver)PrepareBattlePhaseHooks(add);
        if(JStarsGalleryReplay::enabled){
            PreparePauseHooks(add);
            PrepareHudHooks(add);
        }else add(pause_confirm_hook,0x2f7f70,"554889e54157415653504889fb486383c0030000",
            JStarsGuest::Address(&PauseConfirm));
        std::ranges::sort(patches,{},&JStarsMods::Patch::rva);
        return;
    }
    if(free_camera_feature){
    add(training_view_select_hook,0x2872b0,"554889e54157415641554154534883ec48",
        JStarsGuest::Address(&SelectTrainingView));
    {
        // The native bind routine only resolves the viewport and writes its
        // camera ID. Reuse its lookup in the replacement.
        auto before=JStarsMods::Hex("4c8b4f084d85c97468458b592041ffcb");
        std::vector<unsigned char> after(before.size(),0x90);
        const unsigned char jump[]{0xff,0x25,0,0,0,0};
        const auto target=JStarsGuest::Address(&BindTrainingView);
        std::memcpy(after.data(),jump,sizeof(jump));
        std::memcpy(after.data()+sizeof(jump),&target,sizeof(target));
        patches.push_back({"training:free-camera-view-bind",0x287530,std::move(before),std::move(after)});
    }
    }
    add(clock_hook,0xb0d70,"554889e54157415641554154534883ec28",JStarsGuest::Address(&ClockUpdate));
    add(rule_hook,0xa0830,"554889e54157415641554154534883ec18",JStarsGuest::Address(&RuleDispatch));
    add(verdict_hook,0xa0a40,"554889e54157415641554154534883ec48",JStarsGuest::Address(&Verdict));
    PreparePauseHooks(add);
    add(quick_select_handoff_hook,0x106870,"554889e54157415641554154534881e4e0ffffff",JStarsGuest::Address(&QuickSelectHandoff));
    PrepareResourceHooks(add);
    PrepareHealthHook(add);
    PrepareBattlePhaseHooks(add);
    add(attack_segment_hook,0x26f8d0,"4c8b542410488b442408c7875008000003000000",
        reinterpret_cast<uintptr_t>(&TrainingAttackShape<AttackShapeKind::Segment,attack_segment_hook>));
    add(attack_capsule_hook,0x26f970,"4c8b542410488b442408c7875008000003000000",
        reinterpret_cast<uintptr_t>(&TrainingAttackShape<AttackShapeKind::Capsule,attack_capsule_hook>));
    add(attack_box_hook,0x26fb80,"4c8b542410488b442408c7875008000003000000",
        reinterpret_cast<uintptr_t>(&TrainingAttackShape<AttackShapeKind::Box,attack_box_hook>));
    if(InstallHudBattleHook(hud_probe_mode) || JStarsGalleryReplay::enabled)PrepareHudHooks(add);
    std::printf("JSTARS_HUD_PROBE configured=%s battle_hud_hook=%d\n",
        HudProbeModeName(hud_probe_mode),int(InstallHudBattleHook(hud_probe_mode)));
    std::fflush(stdout);
    std::sort(patches.begin(),patches.end(),[](const auto& a,const auto& b){return a.rva<b.rva;});
    for(size_t i=1;i<patches.size();++i)JStarsMods::Require(patches[i-1].rva+patches[i-1].before.size()<=patches[i].rva,"Training patch conflict");
    Log("hooks-prepared",base,int(patches.size()));
}
}
