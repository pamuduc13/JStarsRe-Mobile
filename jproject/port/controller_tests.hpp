// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "controller_bridge.hpp"
#include "controller_profiles.hpp"
#include "common/singleton.h"
#include "core/user_settings.h"
#include "core/emulator_settings.h"
#include "core/loader/symbols_resolver.h"
#include "core/libraries/kernel/time.h"
#include "input/input_handler.h"
#include <chrono>
inline int JStarsControllerTests(){
    using namespace JStarsInput;using namespace Libraries::Pad;
    int checks=0;auto check=[&](bool b){if(!b)throw std::runtime_error("controller fixture check "+std::to_string(checks+1));++checks;};
    synthetic_fixture=true;
    Common::Log::Setup("controller-tests.log");EmulatorSettings.Load();UserSettings.Load();
    Core::Loader::SymbolsResolver symbols;Libraries::Kernel::RegisterTime(&symbols);
    check(SDL_Init(SDL_INIT_GAMEPAD));
    std::vector<SDL_JoystickID> virtuals;
    auto attach=[&](unsigned short product){SDL_VirtualJoystickDesc d{};SDL_INIT_INTERFACE(&d);d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=6;d.nbuttons=15;d.vendor_id=0x1234;d.product_id=product;d.name="JStars synthetic controller";d.button_mask=0x7fff;d.axis_mask=0x3f;auto id=SDL_AttachVirtualJoystick(&d);check(id!=0);return id;};
    for(int i=0;i<5;++i)virtuals.push_back(attach(100+i));
    auto& c=*Common::Singleton<Input::GameControllers>::Instance();
    c.TryOpenSDLControllers();Input::ControllerOutput::LinkJoystickAxes();Input::ParseInputConfig("default");
    auto fifth=virtuals.back();auto joy=SDL_OpenJoystick(fifth);check(joy!=nullptr);
    int presses=0;
    auto pump=[&]{SDL_UpdateJoysticks();SDL_Event e{};while(SDL_PollEvent(&e)){
        if(e.type==SDL_EVENT_GAMEPAD_ADDED||e.type==SDL_EVENT_GAMEPAD_REMOVED)c.TryOpenSDLControllers();
        if(Claim(e))c.TryOpenSDLControllers();
        if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN||e.type==SDL_EVENT_GAMEPAD_BUTTON_UP||e.type==SDL_EVENT_GAMEPAD_AXIS_MOTION){
            if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN&&e.gbutton.which==fifth)++presses;
            if(c.GetGamepadIndexFromJoystickId(e.gdevice.which)<4){auto input=Input::InputBinding::GetInputEventFromSDLEvent(e);if(Input::UpdatePressedKeys(input))Input::ActivateOutputsFromInputs();}
        }
    }};
    pump();check(SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_SOUTH,true));pump();
    check(selected==fifth);check(c.GetGamepadIndexFromJoystickId(fifth)==0);check(presses==1);check(confirmed);
    check(scePadInit()==0);auto handle=scePadOpen(1000,0,0,nullptr);check(handle>0);
    OrbisPadData data{};check(scePadReadState(handle,&data)==0);check((static_cast<unsigned>(data.buttons)&static_cast<unsigned>(OrbisPadButtonDataOffset::Cross))!=0);
    check(SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_SOUTH,false));pump();
    check(scePadReadState(handle,&data)==0);check((static_cast<unsigned>(data.buttons)&static_cast<unsigned>(OrbisPadButtonDataOffset::Cross))==0);
    check(SDL_SetJoystickVirtualAxis(joy,SDL_GAMEPAD_AXIS_LEFTX,24000));pump();SDL_Delay(40);c[0]->PollState();
    check(scePadReadState(handle,&data)==0);check(data.leftStick.x>180);
    loaded=false;preferred_guid.clear();preferred_path.clear();confirmed=false;c.TryOpenSDLControllers();check(selected==fifth&&confirmed);
    SDL_CloseJoystick(joy);check(SDL_DetachVirtualJoystick(fifth));pump();
    auto reconnect=attach(104);c.TryOpenSDLControllers();check(selected==reconnect);check(confirmed);check(c.GetGamepadIndexFromJoystickId(reconnect)==0);
    check(scePadReadState(handle,&data)==0);check(data.connected);check(data.leftStick.x==128); // same guest pad handle, cleared old input
    SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.key=SDLK_N;key.key.down=true;
    Input::UpdatePressedKeys(Input::InputBinding::GetInputEventFromSDLEvent(key));Input::ActivateOutputsFromInputs();
    check(scePadReadState(handle,&data)==0);check((static_cast<unsigned>(data.buttons)&static_cast<unsigned>(OrbisPadButtonDataOffset::Cross))!=0);
    std::cout<<"CONTROLLER_CHECKS_PASSED="<<checks<<std::endl;
    // Test process exits; SDL owns virtual-device cleanup. No player profile used.
    return 0;
}

inline int JStarsControllerProfileTests(){
    namespace Profiles=JStarsControllerProfiles;
    using Libraries::Pad::OrbisPadButtonDataOffset;
    using nlohmann::json;
    unsigned checks=0;
    const auto verify=[&](bool value,const char* message){
        if(!value)throw std::runtime_error(message);
        ++checks;
    };
    JStarsInput::synthetic_fixture=true;
    Common::Log::Setup("controller-profile-tests.log");
    EmulatorSettings.Load();UserSettings.Load();
    Core::Loader::SymbolsResolver symbols;Libraries::Kernel::RegisterTime(&symbols);
    verify(SDL_Init(SDL_INIT_GAMEPAD),"initialize SDL for controller profiles");
    auto& controllers=*Common::Singleton<Input::GameControllers>::Instance();
    const auto background_path=std::filesystem::current_path()/
        ("controller-background-fixture-"+std::to_string(SDL_GetTicksNS())+".json");
    Profiles::Load(background_path);
    verify(Profiles::profile_path==background_path && !Profiles::active && !Profiles::background,
        "watch a profile path before the first settings file is created");
    json background_only{{"version",1},{"background_input",true},{"players",{"","","",""}},
        {"profiles",json::array()}};
    std::ofstream(background_path)<<background_only;
    Profiles::Refresh(controllers,500);
    verify(!Profiles::active && Profiles::background==true &&
        SDL_GetHintBoolean(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,false),
        "enable background input on game defaults after the first save");
    background_only["background_input"]=false;
    std::ofstream(background_path)<<background_only;
    std::filesystem::last_write_time(background_path,*Profiles::profile_write_time+std::chrono::seconds(1));
    Profiles::Refresh(controllers,1000);
    verify(!Profiles::active && Profiles::background==false &&
        !SDL_GetHintBoolean(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,true),
        "disable background input on game defaults without changing player routing");

    struct RumbleState { Uint16 low{},high{}; unsigned updates{}; };
    static RumbleState mapped_rumble,raw_rumble;
    const auto attach=[&](Uint16 product,bool mapped,RumbleState* rumble=nullptr){
        SDL_VirtualJoystickDesc descriptor{};SDL_INIT_INTERFACE(&descriptor);
        descriptor.type=mapped?SDL_JOYSTICK_TYPE_GAMEPAD:SDL_JOYSTICK_TYPE_FLIGHT_STICK;
        descriptor.naxes=6;descriptor.nbuttons=24;descriptor.nhats=1;
        descriptor.vendor_id=0x1234;descriptor.product_id=product;
        descriptor.name="J-Project controller test device";
        descriptor.button_mask=mapped?0x7fff:0;descriptor.axis_mask=mapped?0x3f:0;
        if (rumble) {
            descriptor.userdata=rumble;
            descriptor.Rumble=[](void* data,Uint16 low,Uint16 high) {
                auto& state=*static_cast<RumbleState*>(data);
                state.low=low;
                state.high=high;
                ++state.updates;
                return true;
            };
        }
        const auto id=SDL_AttachVirtualJoystick(&descriptor);
        verify(id!=0,"attach virtual input device");
        return id;
    };
    const auto pad=attach(201,true,&mapped_rumble), second=attach(202,true), third=attach(203,true),
        raw=attach(204,false,&raw_rumble);
    auto profile=[&](auto id,bool raw_input){return json{{"device",JStarsControllerProbe::DeviceKey(id,raw_input)}};};
    auto player=profile(pad,false);
    player["left_trigger"]=0.65;
    player["left_deadzone"]=0.2;
    player["bindings"]={{"square","button:0"},{"cross","none"}};
    player["macros"]=json::array({{{"input","raw_button:19"},{"buttons",json::array({"r1","circle"})}}});
    auto raw_player=profile(raw,true);
    raw_player["bindings"]={{"triangle","raw_button:7"},{"dpad_up","hat:0:1"}};
    auto configs=json::array({player,profile(second,false),profile(third,false),raw_player});
    for(size_t i=0;i<configs.size();++i)configs[i]["id"]="p"+std::to_string(i+1);
    const auto profile_path=std::filesystem::current_path()/"controller-profiles-fixture.json";
    json saved{
        {"version",1},{"background_input",true},{"players",{"p1","p2","p3","p4"}},
        {"profiles",std::move(configs)}
    };
    std::ofstream(profile_path)<<saved;
    Profiles::Load(profile_path);
    verify(Profiles::active && Profiles::background==true,"load a four-player profile file");
    controllers.TryOpenSDLControllers();
    for(size_t i=0;i<4;++i)verify(controllers[i]->ReadState().connected,"connect all four ordered profiles");
    verify(SDL_GetGamepadID(controllers[0]->m_sdl_gamepad)==pad,"bind configured Gamepad P1");
    verify(SDL_GetJoystickID(Profiles::slots[3].raw)==raw,"bind raw joystick in P4");
    auto* mapped=Profiles::slots[0].raw;
    auto* generic=Profiles::slots[3].raw;
    verify(controllers[0]->SetVibration(100,200) && mapped_rumble.low && mapped_rumble.high,
        "send the original rumble to a mapped gamepad when enabled");
    verify(controllers[3]->SetVibration(100,200) && raw_rumble.low && raw_rumble.high,
        "send rumble to an enabled raw joystick that supports it");
    const auto poll=[&](bool focused=true,bool background=false){
        SDL_UpdateJoysticks();SDL_Delay(5);
        Profiles::Poll(controllers,focused,background,SDL_EVENT_SCREENSHOT_WITH_OVERLAYS);
    };
    const auto pressed=[&](size_t slot,OrbisPadButtonDataOffset button){
        return (unsigned(controllers[slot]->ReadState().buttonsState)&unsigned(button))!=0;
    };
    verify(SDL_SetJoystickVirtualButton(mapped,0,true) && SDL_SetJoystickVirtualButton(mapped,19,true),"set virtual main and extra buttons");
    verify(SDL_SetJoystickVirtualButton(generic,7,true) && SDL_SetJoystickVirtualHat(generic,0,SDL_HAT_UP),"set generic button and D-pad");
    verify(SDL_SetJoystickVirtualAxis(mapped,0,4000) && SDL_SetJoystickVirtualAxis(mapped,4,0),"set values below stick and trigger thresholds");
    poll();
    verify(pressed(0,OrbisPadButtonDataOffset::Square) && !pressed(0,OrbisPadButtonDataOffset::Cross),"remap a physical input and explicitly unbind its former control");
    verify(pressed(0,OrbisPadButtonDataOffset::R1) && pressed(0,OrbisPadButtonDataOffset::Circle),"map an extra button to a two-button chord");
    verify(pressed(3,OrbisPadButtonDataOffset::Triangle) && pressed(3,OrbisPadButtonDataOffset::Up),"use raw button and hat independently in P4");
    verify(controllers[0]->ReadState().axes[0]==128 && !pressed(0,OrbisPadButtonDataOffset::L2),"respect both thresholds");
    verify(SDL_SetJoystickVirtualAxis(mapped,0,28000) && SDL_SetJoystickVirtualAxis(mapped,4,26000),"move both analog axes through their gates");
    poll(false,true);
    verify(controllers[0]->ReadState().axes[0]>210 && pressed(0,OrbisPadButtonDataOffset::L2),"advance stick and trigger while background gamepad input is enabled");
    poll(false,false);
    verify(controllers[0]->ReadState().axes[0]==128 && !pressed(0,OrbisPadButtonDataOffset::Square) &&
        !pressed(0,OrbisPadButtonDataOffset::L2),"release all configured outputs when background input is disabled");
    poll();
    const auto update_file=[&](std::string_view content){
        std::ofstream(profile_path)<<content;
        std::filesystem::last_write_time(profile_path,*Profiles::profile_write_time+std::chrono::seconds(1));
    };
    update_file("{");
    Profiles::Refresh(controllers,1500);
    verify(Profiles::background==true && pressed(0,OrbisPadButtonDataOffset::Square),
        "retain the active configuration when reading invalid JSON");
    saved["background_input"]=false;
    saved["profiles"][0]["bindings"]={{"square","none"},{"cross","button:0"}};
    saved["profiles"][0]["left_deadzone"]=0.95;
    saved["profiles"][0]["left_trigger"]=0.99;
    saved["profiles"][0]["vibration"]=false;
    saved["profiles"][3]["device"]="none";
    update_file(saved.dump());
    Profiles::Refresh(controllers,2000);
    poll();
    verify(!pressed(0,OrbisPadButtonDataOffset::Square) && pressed(0,OrbisPadButtonDataOffset::Cross),
        "replace a held button mapping without leaving the former control pressed");
    verify(controllers[0]->ReadState().axes[0]==128 && !pressed(0,OrbisPadButtonDataOffset::L2),
        "apply deadzone and trigger changes to unchanged physical input");
    verify(!Profiles::Vibration(controllers[0]->user_id) && Profiles::background==false,
        "refresh vibration and background input preferences");
    verify(!mapped_rumble.low && !mapped_rumble.high && raw_rumble.low && raw_rumble.high,
        "stop an active rumble immediately only on the slot that disabled vibration");
    const auto stopped=mapped_rumble.updates;
    verify(controllers[0]->SetVibration(100,200) && mapped_rumble.updates==stopped,
        "ignore new guest rumble while disabled");
    verify(SDL_RumbleGamepad(controllers[0]->m_sdl_gamepad,600,600,1000) &&
        controllers[0]->SetVibration(0,0) && !mapped_rumble.low && !mapped_rumble.high,
        "honor a guest stop request even while vibration is disabled");
    verify(SDL_GetGamepadID(controllers[0]->m_sdl_gamepad)==pad &&
        pressed(3,OrbisPadButtonDataOffset::Triangle),
        "keep existing controller devices routed when a saved device changes");
    saved["profiles"][0]["vibration"]=true;
    saved["profiles"][3]["device"]=raw_player["device"];
    saved["profiles"][3]["vibration"]=false;
    update_file(saved.dump());
    Profiles::Refresh(controllers,2500);
    verify(controllers[0]->SetVibration(100,200) && mapped_rumble.low && mapped_rumble.high,
        "resume guest rumble when vibration is enabled again");
    verify(!raw_rumble.low && !raw_rumble.high,
        "stop the raw device too when its profile disables vibration");
    verify(SDL_DetachVirtualJoystick(raw),"disconnect generic device");
    controllers.TryOpenSDLControllers();
    verify(!controllers[3]->ReadState().connected && !pressed(3,OrbisPadButtonDataOffset::Triangle),"release and disconnect a raw profile on unplug");
    std::cout<<"CONTROLLER_PROFILE_CHECKS_PASSED="<<checks<<std::endl;
    return 0;
}
