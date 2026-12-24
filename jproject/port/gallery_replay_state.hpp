// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "gallery_replay_format.hpp"
#include "gallery_replay_input.hpp"
#include <atomic>
#include <bit>
#include <bitset>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string_view>

namespace JStarsGalleryReplay {

enum class Status { Idle, Recording, Loaded, Playing, CompletedPlayback, InvalidRecording, InvalidPlayback };

// The same logical frame holds the native actor commands and the gameplay
// decisions the title's controller recording cannot represent.
class Timeline {
    mutable std::mutex mutex_;
    std::atomic<Status> status_{Status::Idle};
    Identity expected_{};
    uint32_t features_{};
    uint32_t seed_{};
    Record record_;
    Frame active_;
    bool has_frame_{}, sampling_{};
    std::bitset<MaxSignals> signals_read_;
    std::atomic<bool> online_origin_{};
    uint32_t actors_read_{};
    std::array<std::optional<ActorInput>,MaxActorId+1> bindings_{};

    void Reject(const char* reason) noexcept {
        const auto state=status_.load(std::memory_order_relaxed);
        if(state==Status::Recording || state==Status::Loaded || state==Status::Playing){
            status_.store(state==Status::Recording?Status::InvalidRecording:Status::InvalidPlayback,
                std::memory_order_release);
            std::fprintf(stderr,"JSTARS_GALLERY_REPLAY %s tick=%u reason=%s\n",
                state==Status::Recording?"recording-unavailable":"playback-stopped",active_.tick,reason);
        }
    }

    void StartFrame(uint32_t tick){
        active_={};
        active_.tick=tick;
        has_frame_=true;
        sampling_=true;
        signals_read_.reset();
        actors_read_=0;
    }

    bool FinishFrame() {
        if(!has_frame_)return true;
        if(status_==Status::Recording){
            if(record_.frames.size()==MaxFrames){
                Reject("capture reached replay frame limit");
                return false;
            }
            if(!record_.Append(std::move(active_)))return false;
        }else{
            const auto* expected=record_.Find(active_.tick);
            if(!expected || signals_read_.count()!=expected->signals.size() ||
                std::popcount(actors_read_)!=expected->input_count)return false;
        }
        has_frame_=false;
        return true;
    }

    const Frame* PlaybackFrame() const noexcept {
        return status_==Status::Playing && has_frame_ && sampling_?record_.Find(active_.tick):nullptr;
    }

    static uint32_t Word(std::span<const uint8_t> source,size_t offset) noexcept {
        uint32_t result{};
        if(offset<=source.size() && source.size()-offset>=sizeof(result))
            std::memcpy(&result,source.data()+offset,sizeof(result));
        return result;
    }

public:
    void Configure(Identity expected,uint32_t features) noexcept {
        expected_=expected;
        features_=features;
    }
    Status Current() const noexcept {return status_.load(std::memory_order_acquire);}
    bool Playing() const noexcept {return Current()==Status::Playing;}
    bool ModernPlayback() const noexcept {
        const auto state=Current();
        return state==Status::Playing || state==Status::CompletedPlayback || state==Status::InvalidPlayback;
    }
    bool OnlineOrigin() const noexcept {return online_origin_.load(std::memory_order_relaxed);}
    bool Participates() const noexcept {const auto state=Current();return state==Status::Recording || state==Status::Playing;}
    void Reset() {
        std::lock_guard lock(mutex_);
        status_=Status::Idle;
        online_origin_=false;
        record_={};
        active_={};
        has_frame_=false;
        sampling_=false;
        bindings_={};
    }
    bool Load(std::span<const uint8_t> data) {
        auto record=Decode(data);
        if(!record || record->settings.identity!=expected_ ||
            record->settings.gameplay_features!=features_){
            std::fprintf(stderr,"JSTARS_GALLERY_REPLAY incompatible build, ruleset, frame rate or gameplay settings\n");
            return false;
        }
        std::lock_guard lock(mutex_);
        record_=std::move(*record);
        online_origin_=record_.settings.online;
        status_=Status::Loaded;
        return true;
    }
    void StartLive(Settings settings,uint32_t seed){
        std::lock_guard lock(mutex_);
        online_origin_=false;
        settings.identity=expected_;
        settings.gameplay_features=features_;
        record_={};
        record_.settings=settings;
        seed_=seed;
        active_={};
        has_frame_=false;
        sampling_=false;
        bindings_={};
        status_=Status::Recording;
        std::fprintf(stdout,"JSTARS_GALLERY_REPLAY recording-start map=%u mode=%u fps=%u tag_players=%u variant=%d\n",
            settings.map,settings.native_mode,settings.identity.hz,settings.tag_players,settings.destroyed);
        try{record_.frames.reserve(MaxFrames);}
        catch(...){Reject("capture storage allocation failed");}
    }
    void StartPlayback() {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Loaded)return;
        status_=Status::Playing;
        std::fprintf(stdout,"JSTARS_GALLERY_REPLAY playback-start fps=%u tag_players=%u online_origin=%d\n",
            record_.settings.identity.hz,record_.settings.tag_players,record_.settings.online);
    }
    std::optional<Settings> PlaybackSettings() const {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Loaded && status_!=Status::Playing)return {};
        return record_.settings;
    }
    void SetStage(uint16_t map,bool destroyed) {
        std::lock_guard lock(mutex_);
        if(status_==Status::Recording){
            if(record_.settings.map==map){
                record_.settings.destroyed=destroyed;
                std::fprintf(stdout,"JSTARS_GALLERY_REPLAY recording-stage map=%u variant=%d\n",map,destroyed);
            }
        }else if((status_==Status::Loaded || status_==Status::Playing) && record_.settings.map!=map){
            Reject("stage differs from the saved match");
        }
    }
    void Fail(const char* reason) noexcept {
        std::lock_guard lock(mutex_);
        Reject(reason);
    }
    void SuspendSampling() noexcept {
        std::lock_guard lock(mutex_);
        sampling_=false;
    }
    bool BeginTick(uint32_t tick,uint64_t state_hash) {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Recording && status_!=Status::Playing)return false;
        if(has_frame_ && active_.tick==tick){
            sampling_=true;
            return true;
        }
        if(!FinishFrame()){
            Reject("input or gameplay event sequence differs");
            return false;
        }
        if(status_==Status::Playing && !record_.frames.empty() &&
           record_.frames.back().tick<UINT32_MAX && tick==record_.frames.back().tick+1){
            status_=Status::CompletedPlayback;
            std::fprintf(stdout,"JSTARS_GALLERY_REPLAY playback-end frames=%zu\n",record_.frames.size());
            return false;
        }
        StartFrame(tick);
        if(status_==Status::Recording){
            active_.state_hash=state_hash;
            return true;
        }
        const auto* expected=PlaybackFrame();
        if(!expected || (expected->state_hash && expected->state_hash!=state_hash)){
            Reject(expected?"battle state differs from recording":"battle tick is missing from recording");
            return false;
        }
        return true;
    }
    void ObserveInput(ActorInput input,std::optional<uint64_t> native_tick=std::nullopt){
        std::lock_guard lock(mutex_);
        if(status_!=Status::Recording || !has_frame_ || !sampling_)return;
        if(native_tick && *native_tick!=active_.tick){
            Reject("native sample belongs to a different replay tick");
            return;
        }
        if(input.actor>=bindings_.size() || active_.FindActor(input.actor) ||
            active_.input_count>=active_.inputs.size()){
            Reject("unsupported native controller update sequence");
            return;
        }
        active_.inputs[active_.input_count++]=input;
        bindings_[input.actor]=input;
    }
    std::optional<ActorInput> ReadInput(int actor,std::optional<uint64_t> native_tick=std::nullopt) {
        std::lock_guard lock(mutex_);
        const auto* frame=PlaybackFrame();
        if(!frame)return {};
        if(native_tick && *native_tick!=active_.tick){
            Reject("native playback sample belongs to a different replay tick");
            return {};
        }
        const auto* command=actor>=0 && actor<=MaxActorId?frame->FindActor(static_cast<uint8_t>(actor)):nullptr;
        if(!command || (actors_read_&(1u<<actor))){
            Reject("unexpected native actor command read");
            return {};
        }
        actors_read_|=1u<<actor;
        bindings_[actor]=*command;
        return *command;
    }
    std::optional<ActorInput> RoleFor(int actor) const noexcept {
        std::lock_guard lock(mutex_);
        if(actor<0 || actor>=int(bindings_.size()) || status_!=Status::Playing)return {};
        if(const auto* frame=PlaybackFrame()){
            if(const auto* command=frame->FindActor(static_cast<uint8_t>(actor)))return *command;
        }
        return bindings_[actor];
    }
    std::optional<ActorInput> TagRoleFor(int actor) const noexcept {
        std::lock_guard lock(mutex_);
        if(actor<0 || actor>=int(bindings_.size()) || status_!=Status::Playing)return {};
        if(bindings_[actor])return bindings_[actor];
        if(const auto* frame=PlaybackFrame())
            if(const auto* command=frame->FindActor(static_cast<uint8_t>(actor)))return *command;
        return {};
    }
    void BindTagRole(int actor,int device,int source,int route) {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Playing || actor<0 || actor>=int(bindings_.size()))return;
        auto& value=bindings_[actor];
        if(!value)value=ActorInput{static_cast<uint8_t>(actor)};
        value->device=static_cast<int8_t>(device);
        value->source=static_cast<int8_t>(source);
        value->route=static_cast<int8_t>(route);
    }
    void CancelPlayerOnlyTagRecording() {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Recording || !record_.settings.player_only_tag)return;
        // Campaign admission rejected the scripted lineup before the first Tag
        // update. Record this round with its actual native team behavior.
        record_.settings.player_only_tag=false;
        record_.settings.tag_players=0;
        record_.settings.local_tag_cpu_mask=0;
    }
    void RecordCpuTeam(size_t team,bool cpu) {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Recording || team>=2)return;
        if(cpu)record_.settings.local_tag_cpu_mask|=uint8_t(1u<<team);
        else record_.settings.local_tag_cpu_mask&=uint8_t(~(1u<<team));
    }
    bool TagStep() const noexcept {
        std::lock_guard lock(mutex_);
        if(const auto* frame=PlaybackFrame())return frame->tag_step;
        return false;
    }
    void RecordTagStep(bool step) {
        std::lock_guard lock(mutex_);
        if(status_==Status::Recording && has_frame_)active_.tag_step=step;
    }
    void RecordTag(size_t team,uint8_t code) {
        std::lock_guard lock(mutex_);
        if(status_==Status::Recording && has_frame_ && team<active_.tag.size())
            active_.tag[team]=code;
    }
    uint8_t Tag(size_t team) const noexcept {
        std::lock_guard lock(mutex_);
        if(const auto* frame=PlaybackFrame();frame && team<frame->tag.size())return frame->tag[team];
        return 0;
    }
    void RecordSignal(int actor,JStarsGalleryReplayInput::Signal type,uint8_t detail,uint8_t value) noexcept {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Recording || !has_frame_ || !sampling_)return;
        if(actor<0 || actor>=int(bindings_.size()) || active_.signals.size()>=MaxSignals){
            Reject("gameplay signal limit");
            return;
        }
        try{active_.signals.push_back({uint8_t(actor),uint8_t(type),detail,value});}
        catch(...){Reject("gameplay signal allocation failed");}
    }
    uint8_t ReadSignal(int actor,JStarsGalleryReplayInput::Signal type,uint8_t detail) noexcept {
        std::lock_guard lock(mutex_);
        const auto* frame=PlaybackFrame();
        if(!frame)return 0;
        for(size_t n=0;n<frame->signals.size();++n){
            const auto& signal=frame->signals[n];
            if(!signals_read_[n] && signal.actor==actor && signal.kind==uint8_t(type) && signal.detail==detail){
                signals_read_.set(n);
                return signal.value;
            }
        }
        Reject("gameplay signal order differs");
        return 0;
    }
    void ClosePlayback() {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Playing)return;
        if(has_frame_ && !record_.frames.empty() && active_.tick==record_.frames.back().tick &&
           FinishFrame()){
            status_=Status::CompletedPlayback;
            std::fprintf(stdout,"JSTARS_GALLERY_REPLAY playback-end frames=%zu\n",record_.frames.size());
        }else{
            std::fprintf(stderr,"JSTARS_GALLERY_REPLAY playback-ended-early tick=%u\n",active_.tick);
        }
    }
    std::optional<std::vector<uint8_t>> Capture(std::span<const uint8_t> stock) {
        std::lock_guard lock(mutex_);
        if(status_!=Status::Recording && status_!=Status::InvalidRecording){
            std::fprintf(stderr,"JSTARS_GALLERY_REPLAY no eligible recording at save status=%u\n",unsigned(status_.load()));
            return {};
        }
        if(Word(stock,0)!=0x42544c52 || Word(stock,0x0c)!=record_.settings.native_mode ||
           Word(stock,0x14)!=record_.settings.map || Word(stock,0x24)!=seed_){
            std::fprintf(stderr,"JSTARS_GALLERY_REPLAY saved native match does not match recording map=%u/%u mode=%u/%u seed_match=%d\n",
                Word(stock,0x14),record_.settings.map,Word(stock,0x0c),record_.settings.native_mode,Word(stock,0x24)==seed_);
            return {};
        }
        if(status_==Status::InvalidRecording || !FinishFrame()){
            Reject("invalid final recording frame");
            return std::vector<uint8_t>{};
        }
        return Encode(record_);
    }
};

inline Timeline timeline;
inline bool enabled=false;
inline std::atomic<int> stage_map{-1};
inline std::atomic<bool> stage_destroyed{false};

inline void ObserveStage(int map,bool destroyed) {
    if(!enabled || map<0 || map>UINT16_MAX)return;
    stage_map.store(map,std::memory_order_relaxed);
    stage_destroyed.store(destroyed,std::memory_order_relaxed);
    timeline.SetStage(static_cast<uint16_t>(map),destroyed);
}
}
