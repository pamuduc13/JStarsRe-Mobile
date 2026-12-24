// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <SDL3/SDL.h>
#include <iostream>
#include <fstream>
#include <map>
#include <atomic>
#include <algorithm>
#include "common/path_util.h"
#include "common/logging/log.h"
#include <nlohmann/json.hpp>
namespace JStarsInput {
inline std::string preferred_guid,preferred_path;
inline bool loaded=false,confirmed=false,preferred_present=false;
inline SDL_JoystickID selected=0;
inline std::map<SDL_JoystickID,SDL_Gamepad*> waiting;
inline std::filesystem::path selection_file;
inline bool synthetic_fixture=false; // Only set by --test-controllers, which never enters a game.
inline std::string Guid(SDL_JoystickID id){char guid[33]{};SDL_GUIDToString(SDL_GetGamepadGUIDForID(id),guid,33);return guid;}
inline std::string Path(SDL_JoystickID id){auto p=SDL_GetGamepadPathForID(id);return p?p:"";}
inline void Load(){
    if(loaded)return;loaded=true;
    if(selection_file.empty())selection_file=Common::FS::GetUserPath(Common::FS::PathType::UserDir)/"controller-selection.json";
    try{std::ifstream f(selection_file);if(f){auto j=nlohmann::json::parse(f);if(j.at("schema")!=1)throw std::runtime_error("schema");preferred_guid=j.at("guid");preferred_path=j.at("path");confirmed=j.value("confirmed",false);}}
    catch(const std::exception& e){LOG_WARNING(Input,"JSTARS_CONTROLLER selection ignored: {}",e.what());preferred_guid.clear();preferred_path.clear();confirmed=false;}
}
inline bool Save(SDL_JoystickID id,bool active){
    preferred_guid=Guid(id);preferred_path=Path(id);confirmed=active;
    std::ofstream f(selection_file);f<<nlohmann::json({{"schema",1},{"guid",preferred_guid},{"path",preferred_path},{"confirmed",confirmed}}).dump(2);f.flush();
    if(!f)LOG_ERROR(Input,"JSTARS_CONTROLLER selection could not be persisted");
    return bool(f);
}
inline SDL_JoystickID Select(SDL_JoystickID* ids,int count){
    Load();SDL_JoystickID match=0,unique=0;int matches=0;
    for(int i=0;i<count;++i)if(Guid(ids[i])==preferred_guid){unique=ids[i];++matches;if(Path(ids[i])==preferred_path)match=ids[i];}
    if(!match&&matches==1)match=unique; // reconnect on another port; never confuse identical devices
    preferred_present=match!=0;
    selected=match?match:(count?ids[0]:0);
    if(selected){auto it=std::find(ids,ids+count,selected);std::rotate(ids,it,it+1);if(preferred_guid.empty())Save(selected,false);}
    for(auto it=waiting.begin();it!=waiting.end();)if(std::find(ids,ids+count,it->first)==ids+count){SDL_CloseGamepad(it->second);it=waiting.erase(it);}else ++it;
    return selected;
}
// Unassigned devices must remain open to receive the first selection button.
// Transferring a handle to the upstream slot removes it here without reopening.
inline SDL_Gamepad* Open(SDL_JoystickID id){auto it=waiting.find(id);if(it!=waiting.end())return it->second;auto p=SDL_OpenGamepad(id);if(p)waiting[id]=p;return p;}
inline void Assigned(SDL_JoystickID id){waiting.erase(id);}
inline bool Claim(const SDL_Event& event){
    if(event.type!=SDL_EVENT_GAMEPAD_BUTTON_DOWN||(confirmed&&preferred_present))return false;
    auto id=event.gbutton.which;if(!SDL_IsGamepad(id))return false;
    const bool saved=Save(id,true);auto changed=selected!=id;selected=id;preferred_present=true;
    LOG_INFO(Input,"JSTARS_CONTROLLER active selection id={} name={} persisted={}",id,SDL_GetGamepadNameForID(id),saved);
    return changed;
}
inline void Delivery(unsigned buttons,int x,int y){
    static std::atomic<unsigned> count{0};if((buttons||x<100||x>155||y<100||y>155)&&count.fetch_add(1)<16)
        LOG_INFO(Lib_Pad,"JSTARS_PAD_DELIVERY buttons={} left=({}, {})",buttons,x,y);
}
inline int Probe(){
    if(!SDL_Init(SDL_INIT_GAMEPAD))throw std::runtime_error(SDL_GetError());
    int count=0;auto ids=SDL_GetGamepads(&count);nlohmann::json devices=nlohmann::json::array();
    for(int i=0;i<count;++i){auto id=ids[i];char guid[33]{};SDL_GUIDToString(SDL_GetGamepadGUIDForID(id),guid,33);
        auto pad=SDL_OpenGamepad(id);
        devices.push_back({{"id",id},{"name",SDL_GetGamepadNameForID(id)?SDL_GetGamepadNameForID(id):""},{"guid",guid},
            {"path",SDL_GetGamepadPathForID(id)?SDL_GetGamepadPathForID(id):""},{"player_index",SDL_GetGamepadPlayerIndexForID(id)},{"opened",pad!=nullptr},
            {"type",SDL_GetGamepadTypeForID(id)}});
        if(pad)SDL_CloseGamepad(pad);
    }SDL_free(ids);SDL_Quit();std::cout<<devices.dump(2)<<std::endl;return 0;
}
}
