// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mods.hpp"
#include "training_pause.hpp"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

namespace JStarsTraining {
// Versioned companion save in the active user profile. Never extend the native
// title's fixed-size save structure. Replace atomically, keeping the prior save
// if serialization, flushing, validation or replacement fails.
struct TrainingPreferences {
    Rules rules;
    ResourceSettings resources;
    HudSettings hud;
    TrainingTools tools;
    DummyBehavior behavior=DummyBehavior::Stand;
    unsigned controlled=0;
    std::array<HealthSetting,2> health{};
    DummyTape tape;
    std::array<bool,2> tag_partners{true,true};
    std::array<DummyBehavior,2> secondary_behaviors{};
    unsigned record_target=0;
    JStarsMods::Json Encode()const{
        using JStarsMods::Json;
        Json frames=Json::array();
        for(const auto& f:tape.Frames())frames.push_back({f.buttons,f.axes,f.tag});
        return {{"version",1},{"rules",{rules.infinite_match_time,rules.suppress_match_completion}},
            {"resources",{resources.mask,unsigned(resources.stamina)}},
            {"hud",hud.visible},{"hud_preset",unsigned(hud.preset)},
            {"tools",{unsigned(tools.speed),tools.action_states?1:0,tools.hitboxes?1:0}},
            {"cpu",unsigned(behavior)},{"controlled",controlled},
            {"health",{unsigned(health[0].mode),unsigned(health[1].mode)}},
            {"tape_rate",tape.Rate()},{"tape_loop",tape.Loop()},{"tape",frames},
            {"tag_partners",tag_partners},
            {"cpu_activities",{unsigned(behavior),unsigned(secondary_behaviors[0]),unsigned(secondary_behaviors[1])}},
            {"cpu_record_target",record_target}};
    }
    static TrainingPreferences Decode(const JStarsMods::Json& data){
        JStarsMods::Require(data.at("version")==1,"Training save version");
        TrainingPreferences p;
        if(data.contains("tag_partners")){
            const auto& roles=data.at("tag_partners");
            JStarsMods::Require(roles.is_array() && roles.size()==2 && roles.at(0).is_boolean() && roles.at(1).is_boolean(),"Training Tag class settings");
            p.tag_partners=roles.get<std::array<bool,2>>();
        }
        p.rules={data.at("rules").at(0).get<bool>(),data.at("rules").at(1).get<bool>()};
        p.resources.mask=data.at("resources").at(0).get<unsigned>();
        const auto stamina=data.at("resources").at(1).get<unsigned>();
        const auto preset=data.at("hud_preset").get<unsigned>();
        const auto speed=data.at("tools").at(0).get<unsigned>();
        const auto behavior=data.at("cpu").get<unsigned>();
        p.controlled=data.at("controlled").get<unsigned>();
        JStarsMods::Require(stamina<StaminaNames.size() && preset<=unsigned(HudPreset::Custom) &&
            speed<SpeedLabels.size() && behavior<DummyLabels.size() && p.controlled<8 &&
            p.resources.mask<(1u<<unsigned(ResourceOption::Count)),"Training save settings range");
        p.resources.stamina=StaminaMode(stamina);p.hud.preset=HudPreset(preset);
        p.hud.visible=data.at("hud").get<decltype(p.hud.visible)>();
        p.tools={TrainingSpeed(speed),data.at("tools").at(1).get<int>()!=0,data.at("tools").at(2).get<int>()!=0};
        p.behavior=DummyBehavior(behavior);
        if(data.contains("cpu_activities")){
            const auto& activities=data.at("cpu_activities");
            JStarsMods::Require(activities.is_array() && activities.size()==3,"Training CPU activities");
            for(size_t i=0;i<3;++i){
                JStarsMods::Require(activities[i].is_number_unsigned() || activities[i].is_number_integer(),"Training CPU activity type");
                const auto value=activities[i].get<int>();
                JStarsMods::Require(value>=0 && size_t(value)<DummyNames.size(),"Training CPU activity range");
                if(i==0)p.behavior=DummyBehavior(value);else p.secondary_behaviors[i-1]=DummyBehavior(value);
            }
        }else{
            // Prior menu bits were opponent 1, ally, opponent 2.
            p.controlled=(p.controlled&1u)|((p.controlled&2u)<<1)|((p.controlled&4u)>>1);
        }
        if(data.contains("cpu_record_target")){
            const auto& target=data.at("cpu_record_target");
            JStarsMods::Require(target.is_number_integer() && target.get<int>()>=0 && target.get<int>()<3,"Training CPU recording target");
            p.record_target=target.get<unsigned>();
        }
        for(size_t i=0;i<2;++i){
            const auto mode=data.at("health").at(i).get<unsigned>();
            JStarsMods::Require(mode<HealthValues.size(),"Training health range");
            p.health[i]={HealthMode(mode),mode!=0};
        }
        std::vector<DummyInput> frames;
        JStarsMods::Require(data.at("tape").size()<=1200,"Training recording length");
        for(const auto& row:data.at("tape")){
            DummyInput f{row.at(0).get<uint32_t>(),row.at(1).get<std::array<float,4>>(),row.at(2).get<int>()};
            JStarsMods::Require(f.tag>=-1 && f.tag<4 && std::ranges::all_of(f.axes,[](float x){return std::isfinite(x)&&std::abs(x)<=1.f;}),"Training recorded input range");
            frames.push_back(f);
        }
        JStarsMods::Require(p.tape.Restore(frames,data.at("tape_rate").get<unsigned>(),data.at("tape_loop").get<bool>()),"Training tape rate");
        return p;
    }
};
struct TrainingSave {
    std::filesystem::path path;
    std::string last;
    std::optional<TrainingPreferences> Load(){
        try{
            if(path.empty() || !std::filesystem::exists(path))return {};
            JStarsMods::Require(std::filesystem::file_size(path)<=256*1024,"Training save size");
            std::ifstream stream(path,std::ios::binary);
            auto json=JStarsMods::Json::parse(stream);
            auto result=TrainingPreferences::Decode(json);last=json.dump();return result;
        }catch(const std::exception& e){std::fprintf(stderr,"JSTARS_TRAINING save-load-failed %s\n",e.what());return {};}
    }
    bool Store(const TrainingPreferences& settings){
        if(path.empty())return false;
        std::filesystem::path temporary;
        try{
            auto data=settings.Encode().dump();
            if(data==last)return true;
            std::filesystem::create_directories(path.parent_path());
            auto pending=path;
            pending+=L".tmp."+std::to_wstring(GetCurrentProcessId());
            const auto file=CreateFileW(pending.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(file==INVALID_HANDLE_VALUE)
                throw std::system_error(GetLastError(),std::system_category(),"Training save open");
            temporary.swap(pending);
            DWORD written=0;
            const bool wrote=WriteFile(file,data.data(),DWORD(data.size()),&written,nullptr)!=0;
            DWORD error=wrote?ERROR_SUCCESS:GetLastError();
            if(wrote && written!=data.size())error=ERROR_WRITE_FAULT;
            if(error==ERROR_SUCCESS && !FlushFileBuffers(file))error=GetLastError();
            if(!CloseHandle(file) && error==ERROR_SUCCESS)error=GetLastError();
            if(error!=ERROR_SUCCESS)throw std::system_error(error,std::system_category(),"Training save write");
            if(!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                throw std::system_error(GetLastError(),std::system_category(),"Training save replace");
            last=std::move(data);
            return true;
        }catch(const std::exception& e){
            if(!temporary.empty())DeleteFileW(temporary.c_str());
            std::fprintf(stderr,"JSTARS_TRAINING save-write-failed %s\n",e.what());
            return false;
        }
    }
};

// Guest callbacks publish immutable snapshots. Only the host worker encodes,
// flushes and replaces the file. Keep the newest waiting snapshot if inputs
// arrive faster than storage can commit them.
class TrainingPreferenceWriter {
public:
    std::optional<TrainingPreferences> Open(const std::filesystem::path& path){
        Close();
        save_={path};
        auto preferences=save_.Load();
        try{
            worker_=std::jthread([this](std::stop_token stop){WritePending(stop);});
            std::lock_guard lock(mutex_);
            accepting_=true;
        }catch(const std::system_error& e){
            std::fprintf(stderr,"JSTARS_TRAINING save-worker-failed %s\n",e.what());
        }
        return preferences;
    }
    bool Configured()const{return accepting_.load(std::memory_order_relaxed);}
    void Submit(std::unique_ptr<const TrainingPreferences> settings){
        {
            std::lock_guard lock(mutex_);
            if(!accepting_.load(std::memory_order_relaxed))return;
            pending_=std::move(settings);
        }
        wake_.notify_one();
    }
    void Close(){
        if(!worker_.joinable())return;
        {
            std::lock_guard lock(mutex_);
            accepting_=false;
        }
        worker_.request_stop();
        worker_.join();
    }

private:
    void WritePending(std::stop_token stop){
        for(;;){
            std::unique_ptr<const TrainingPreferences> settings;
            {
                std::unique_lock lock(mutex_);
                if(!wake_.wait(lock,stop,[this]{return bool(pending_);}))return;
                settings=std::move(pending_);
            }
            save_.Store(*settings);
        }
    }

    TrainingSave save_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::unique_ptr<const TrainingPreferences> pending_;
    std::atomic<bool> accepting_{false};
    std::jthread worker_;
};
}
