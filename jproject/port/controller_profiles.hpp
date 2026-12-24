// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#include <windows.h>
#endif
#include "controller_input_probe.hpp"
#include "input/controller.h"
#include "core/emulator_settings.h"
#include "core/user_settings.h"

namespace Input { void JStarsResetSlot(unsigned char slot); }

namespace JStarsControllerProfiles {
enum class Source { Button, Axis, RawButton, RawAxis, Hat, Key, Mouse };
struct InputKey {
    Source source;
    int index;
    int direction = 1;
};

using Button = Libraries::Pad::OrbisPadButtonDataOffset;
struct Control {
    std::string_view name;
    Button button = Button::None;
    SDL_Scancode keyboard = SDL_SCANCODE_UNKNOWN;
    int gamepad = -1;
};
constexpr std::array controls{
    Control{"square",Button::Square,SDL_SCANCODE_V,SDL_GAMEPAD_BUTTON_WEST},
    Control{"cross",Button::Cross,SDL_SCANCODE_N,SDL_GAMEPAD_BUTTON_SOUTH},
    Control{"circle",Button::Circle,SDL_SCANCODE_B,SDL_GAMEPAD_BUTTON_EAST},
    Control{"triangle",Button::Triangle,SDL_SCANCODE_C,SDL_GAMEPAD_BUTTON_NORTH},
    Control{"l1",Button::L1,SDL_SCANCODE_Q,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    Control{"r1",Button::R1,SDL_SCANCODE_U,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    Control{"l2",Button::L2,SDL_SCANCODE_E}, Control{"r2",Button::R2,SDL_SCANCODE_O},
    Control{"l3",Button::L3,SDL_SCANCODE_X,SDL_GAMEPAD_BUTTON_LEFT_STICK},
    Control{"r3",Button::R3,SDL_SCANCODE_M,SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    Control{"options",Button::Options,SDL_SCANCODE_RETURN,SDL_GAMEPAD_BUTTON_START},
    Control{"share",Button::None,SDL_SCANCODE_UNKNOWN,SDL_GAMEPAD_BUTTON_BACK},
    Control{"touchpad",Button::TouchPad,SDL_SCANCODE_SPACE,SDL_GAMEPAD_BUTTON_TOUCHPAD},
    Control{"dpad_up",Button::Up,SDL_SCANCODE_UP,SDL_GAMEPAD_BUTTON_DPAD_UP},
    Control{"dpad_down",Button::Down,SDL_SCANCODE_DOWN,SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    Control{"dpad_left",Button::Left,SDL_SCANCODE_LEFT,SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    Control{"dpad_right",Button::Right,SDL_SCANCODE_RIGHT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    Control{"left_up",Button::None,SDL_SCANCODE_W}, Control{"left_down",Button::None,SDL_SCANCODE_S},
    Control{"left_left",Button::None,SDL_SCANCODE_A}, Control{"left_right",Button::None,SDL_SCANCODE_D},
    Control{"right_up",Button::None,SDL_SCANCODE_I}, Control{"right_down",Button::None,SDL_SCANCODE_K},
    Control{"right_left",Button::None,SDL_SCANCODE_J}, Control{"right_right",Button::None,SDL_SCANCODE_L},
};

constexpr size_t Share = 11;
constexpr size_t StickStart = 17;
constexpr size_t LeftTrigger = 6, RightTrigger = 7;

struct Chord {
    InputKey key;
    std::array<bool, StickStart> buttons{};
};
struct Profile {
    std::string device;
    std::array<std::vector<InputKey>, controls.size()> inputs;
    std::vector<Chord> chords;
    float left_deadzone = .04f, right_deadzone = .04f;
    float left_trigger = .5f, right_trigger = .5f;
    bool vibration = true;
};
struct Slot {
    std::optional<Profile> profile;
    SDL_JoystickID id{};
    SDL_Joystick* raw{};
    int raw_buttons{}, raw_axes{}, raw_hats{};
    bool connected{};
    std::array<bool, StickStart> buttons{};
    std::array<float, 6> motion{};
    bool reshape_motion{};
    std::array<int, 6> axes{128,128,128,128,0,0};
};
inline std::array<Slot, 4> slots;
inline bool active{};
inline std::optional<bool> background;
inline std::mutex slots_gate;
inline std::filesystem::path profile_path;
inline std::optional<std::filesystem::file_time_type> profile_write_time;
inline constexpr int ProfileRefreshMs = 500;
inline std::atomic<unsigned> disabled_vibration_slots{};

inline bool Owns(size_t slot) { return active && slot < slots.size() && slots[slot].profile.has_value(); }
inline bool Vibration(int user) {
    if (!active) return true;
    const auto index = Input::GameControllers::GetControllerIndexFromUserID(user);
    return !index || *index >= slots.size() ||
           !(disabled_vibration_slots.load(std::memory_order_relaxed) & (1u << *index));
}

inline unsigned UpdateVibration() {
    unsigned mask{};
    for (size_t i=0;i<slots.size();++i)
        if (slots[i].profile && !slots[i].profile->vibration) mask |= 1u << i;
    return mask & ~disabled_vibration_slots.exchange(mask,std::memory_order_relaxed);
}

inline std::optional<int> Number(std::string_view value) {
    int number{};
    const auto result = std::from_chars(value.data(), value.data()+value.size(), number);
    if (result.ec != std::errc{} || result.ptr != value.data()+value.size() || number < 0 || number > 1024)
        return {};
    return number;
}

inline std::optional<InputKey> ParseKey(std::string_view token) {
    const auto colon = token.find(':');
    if (colon == token.npos) return {};
    const auto type = token.substr(0, colon);
    token.remove_prefix(colon+1);
    int direction = 1;
    Source source;
    if (type == "axis" || type == "raw_axis") {
        if (token.empty() || (token.back() != '+' && token.back() != '-')) return {};
        direction = token.back() == '+' ? 1 : -1;
        token.remove_suffix(1);
        source = type == "axis" ? Source::Axis : Source::RawAxis;
    } else if (type == "hat") {
        const auto offset = token.find(':');
        if (offset == token.npos) return {};
        const auto mask = Number(token.substr(offset+1));
        if (!mask || *mask == 0 || *mask > 15) return {};
        direction = *mask;
        token = token.substr(0, offset);
        source = Source::Hat;
    } else if (type == "button") source = Source::Button;
    else if (type == "raw_button") source = Source::RawButton;
    else if (type == "key") source = Source::Key;
    else if (type == "mouse") source = Source::Mouse;
    else return {};
    const auto number = Number(token);
    return number ? std::optional{InputKey{source,*number,direction}} : std::nullopt;
}

inline std::vector<InputKey> ParseBindings(std::string_view tokens) {
    std::vector<InputKey> keys;
    while (!tokens.empty()) {
        const auto comma = tokens.find(',');
        if (auto key = ParseKey(tokens.substr(0,comma))) keys.push_back(*key);
        if (comma == tokens.npos) break;
        tokens.remove_prefix(comma+1);
    }
    return keys;
}

inline Profile ReadProfile(const nlohmann::json& data) {
    Profile p;
    p.device = data.value("device", std::string("auto"));
    p.left_deadzone = std::clamp(data.value("left_deadzone", .04f), 0.f, .95f);
    p.right_deadzone = std::clamp(data.value("right_deadzone", .04f), 0.f, .95f);
    p.left_trigger = std::clamp(data.value("left_trigger", .5f), 0.f, 1.f);
    p.right_trigger = std::clamp(data.value("right_trigger", .5f), 0.f, 1.f);
    p.vibration = data.value("vibration",true);
    const auto bindings = data.value("bindings", nlohmann::json::object());
    for (size_t i = 0; i < controls.size(); ++i) {
        const auto found = bindings.find(controls[i].name);
        if (found != bindings.end() && found->is_string()) {
            p.inputs[i] = ParseBindings(found->get_ref<const std::string&>());
            continue;
        }
        const auto& control = controls[i];
        if (p.device == "keyboard" || p.device == "auto") {
            if (control.keyboard != SDL_SCANCODE_UNKNOWN)
                p.inputs[i].push_back({Source::Key,control.keyboard});
            constexpr std::array keypad{SDL_SCANCODE_KP_4,SDL_SCANCODE_KP_2,SDL_SCANCODE_KP_6,SDL_SCANCODE_KP_8};
            if (i < keypad.size()) p.inputs[i].push_back({Source::Key,keypad[i]});
        }
        if (p.device == "keyboard" || p.device.starts_with("raw:")) continue;
        if (control.gamepad >= 0) {
            p.inputs[i].push_back({Source::Button,control.gamepad});
        } else if (i == LeftTrigger || i == RightTrigger) {
            p.inputs[i].push_back({Source::Axis,i == LeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER});
        } else if (i >= StickStart) {
            constexpr std::array axes{SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_LEFTY,
                SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_RIGHTY,
                SDL_GAMEPAD_AXIS_RIGHTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTX};
            const auto direction = int(i-StickStart);
            p.inputs[i].push_back({Source::Axis,axes[direction],direction%2 ? 1 : -1});
        }
    }
    for (const auto& macro : data.value("macros",nlohmann::json::array())) {
        if (!macro.is_object()) continue;
        const auto key = ParseKey(macro.value("input",std::string{}));
        if (!key) continue;
        Chord chord{*key};
        for (const auto& button : macro.value("buttons",nlohmann::json::array())) {
            if (!button.is_string()) continue;
            for (size_t i = 0; i < StickStart; ++i)
                if (button.get_ref<const std::string&>() == controls[i].name) chord.buttons[i] = true;
        }
        p.chords.push_back(chord);
    }
    return p;
}

struct Configuration {
    std::array<std::optional<Profile>,4> profiles;
    bool background;
};

inline std::optional<Configuration> ReadConfiguration(const std::filesystem::path& path) {
    try {
        std::error_code error;
        const auto size = std::filesystem::file_size(path,error);
        if (error || size > 1024*1024) return {};
        std::ifstream stream(path,std::ios::binary);
        const auto data = nlohmann::json::parse(stream,nullptr,false);
        if (!data.is_object() || data.value("version",0) != 1) return {};
        const auto& players = data.at("players");
        const auto& profiles = data.at("profiles");
        if (!players.is_array() || players.size() != slots.size() || !profiles.is_array()) return {};
        Configuration config{{},data.value("background_input",false)};
        for (size_t i=0;i<slots.size();++i) {
            if (!players[i].is_string() || players[i] == "") continue;
            const auto match = std::ranges::find_if(profiles,[&](const auto& profile) {
                return profile.is_object() && profile.contains("id") && profile["id"] == players[i];
            });
            if (match != profiles.end()) config.profiles[i] = ReadProfile(*match);
        }
        return config;
    } catch (const nlohmann::json::exception&) {
        return {};
    }
}

inline void Load(const std::filesystem::path& path) {
    profile_path = path;
    profile_write_time.reset();
    if (path.empty()) return;
    std::error_code error;
    const auto write_time = std::filesystem::last_write_time(path,error);
    if (error) return;
    auto config = ReadConfiguration(path);
    if (!config) return;
    profile_write_time = write_time;
    background = config->background;
    for (size_t i=0;i<slots.size();++i) slots[i].profile=std::move(config->profiles[i]);
    active = std::ranges::any_of(slots,[](const auto& slot){return bool(slot.profile);});
    UpdateVibration();
}

// Refresh mappings on the SDL thread. Guest controller ownership and devices
// stay fixed for the session, including when a saved profile is deleted.
inline void Refresh(Input::GameControllers& controllers, Uint64 tick) {
    static Uint64 next_check{};
    if (profile_path.empty() || tick < next_check) return;
    next_check = tick + ProfileRefreshMs;

    std::error_code error;
    const auto write_time = std::filesystem::last_write_time(profile_path,error);
    if (error || write_time == profile_write_time) return;
    auto config = ReadConfiguration(profile_path);
    if (!config) return;
    profile_write_time = write_time;

    if (background != config->background) {
        background = config->background;
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,*background ? "1" : "0");
    }
    std::scoped_lock lock(slots_gate);
    for (size_t i=0;i<slots.size();++i) {
        auto& slot = slots[i];
        auto& updated = config->profiles[i];
        if (slot.profile && updated && slot.profile->device == updated->device) {
            *slot.profile = std::move(*updated);
            // Keep the last published controls so Poll can release old bindings.
            slot.reshape_motion = true;
        }
    }
    const unsigned newly_disabled = UpdateVibration();
    for (size_t i=0;i<slots.size();++i) {
        if (!(newly_disabled & (1u << i))) continue;
        if (auto* pad = controllers[i]->m_sdl_gamepad) SDL_RumbleGamepad(pad,0,0,0);
        else if (auto* raw = slots[i].raw) SDL_RumbleJoystick(raw,0,0,0);
    }
}

inline void Configure() {
#ifdef _WIN32
    const DWORD count = GetEnvironmentVariableW(L"JSTARS_CONTROLLER_PROFILES",nullptr,0);
    if (count < 2 || count > 32768) return;
    std::wstring path(count,L'\0');
    const DWORD length=GetEnvironmentVariableW(L"JSTARS_CONTROLLER_PROFILES",path.data(),count);
    if (length && length < count) {
        path.resize(length);
        Load(path);
    }
#else
    if (const auto* path=std::getenv("JSTARS_CONTROLLER_PROFILES")) Load(std::filesystem::u8path(path));
#endif
}

inline void Bind(Input::GameControllers& controllers) {
    using namespace Libraries::UserService;
    std::scoped_lock lock(slots_gate);
    int count{};
    auto* ids = SDL_GetJoysticks(&count);
    std::array<SDL_JoystickID,4> assigned{};
    const auto assign = [&](size_t index, bool explicit_device) {
        const auto& profile = slots[index].profile;
        const std::string_view key = profile ? std::string_view(profile->device) : "auto";
        if (key == "keyboard" || key == "none" || ((key != "auto") != explicit_device)) return;
        for (int i=0;i<count;++i) {
            const auto id = ids[i];
            if (std::ranges::find(assigned,id) != assigned.end()) continue;
            if (key == "auto" ? !SDL_IsGamepad(id) :
                JStarsControllerProbe::DeviceKey(id,key.starts_with("raw:")) != key) continue;
            assigned[index]=id;
            return;
        }
    };
    for (size_t i=0;i<slots.size();++i) assign(i,true);
    for (size_t i=0;i<slots.size();++i) assign(i,false);
    SDL_free(ids);
    for (size_t i=0;i<slots.size();++i) {
        auto& slot=slots[i];
        auto* controller=controllers[i];
        auto* user=UserManagement.GetUserByPlayerIndex(int(i)+1);
        const auto id=user ? assigned[i] : 0;
        const auto device=slot.profile ? std::string_view(slot.profile->device) : "auto";
        const bool keyboard=user && (device=="keyboard" || (i==0 && device=="auto" && !id));
        if (slot.id == id && slot.connected == (id || keyboard)) continue;
        auto* old_pad=controller->m_sdl_gamepad;
        controller->DisconnectController();
        controller->user_id=-1;
        Input::JStarsResetSlot(static_cast<unsigned char>(i+1));
        if (old_pad) SDL_CloseGamepad(old_pad);
        if (slot.raw) SDL_CloseJoystick(slot.raw);
        slot.raw=nullptr;
        slot.connected=false;
        slot.id=0;
        slot.motion.fill(0.f);
        slot.axes={128,128,128,128,0,0};
        slot.buttons.fill(false);
        SDL_Gamepad* pad{};
        if (id) {
            if (!device.starts_with("raw:")) pad=SDL_OpenGamepad(id);
            if (Owns(i)) slot.raw=SDL_OpenJoystick(id);
        }
        slot.raw_buttons=slot.raw ? SDL_GetNumJoystickButtons(slot.raw) : 0;
        slot.raw_axes=slot.raw ? SDL_GetNumJoystickAxes(slot.raw) : 0;
        slot.raw_hats=slot.raw ? SDL_GetNumJoystickHats(slot.raw) : 0;
        if (!pad && !slot.raw && !keyboard) continue;
        controller->user_id=user->user_id;
        controller->ConnectController(pad);
        UserManagement.LoginUser(user,int(i)+1);
        if (pad && EmulatorSettings.IsMotionControlsEnabled()) {
            SDL_SetGamepadSensorEnabled(pad,SDL_SENSOR_GYRO,true);
            SDL_SetGamepadSensorEnabled(pad,SDL_SENSOR_ACCEL,true);
        }
        slot.id=id;
        slot.connected=true;
    }
}

struct Sample {
    const Slot& slot;
    SDL_Gamepad* pad;
    SDL_Joystick* raw;
    const bool* keyboard;
    int keys;
    SDL_MouseButtonFlags mouse;
    std::array<std::optional<Sint16>, SDL_GAMEPAD_AXIS_COUNT> mapped_axes{};

    float Value(const InputKey& key) {
        const int i=key.index;
        const auto axis=[&](int value) {return std::clamp(key.direction*value/32767.f,0.f,1.f);};
        switch (key.source) {
        case Source::Button: return pad && i < SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(pad,SDL_GamepadButton(i));
        case Source::RawButton: return raw && i < slot.raw_buttons && SDL_GetJoystickButton(raw,i);
        case Source::Axis:
            if (!pad || i >= SDL_GAMEPAD_AXIS_COUNT) return 0.f;
            if (!mapped_axes[i]) mapped_axes[i]=SDL_GetGamepadAxis(pad,SDL_GamepadAxis(i));
            return axis(*mapped_axes[i]);
        case Source::RawAxis: return raw && i < slot.raw_axes ? axis(SDL_GetJoystickAxis(raw,i)) : 0.f;
        case Source::Hat: return raw && i < slot.raw_hats && (SDL_GetJoystickHat(raw,i)&key.direction);
        case Source::Key: return keyboard && i < keys && keyboard[i];
        case Source::Mouse: return i > 0 && i <= 8 && (mouse & SDL_BUTTON_MASK(i));
        }
        return 0.f;
    }
};

inline void ShapeStick(float& x, float& y, float deadzone) {
    const float radius=std::hypot(x,y);
    const float scale=radius <= deadzone ? 0.f : std::min(1.f,(radius-deadzone)/(1.f-deadzone))/radius;
    x*=scale;
    y*=scale;
}

inline void Poll(Input::GameControllers& controllers, bool focused, bool background_allowed, Uint32 share_event) {
    static Uint64 last_update{};
    static bool prior_focus{};
    static bool prior_pad_input{};
    const auto tick=SDL_GetTicks();
    const bool pad_input=focused || background_allowed;
    if (focused == prior_focus && pad_input == prior_pad_input && (!pad_input || tick-last_update < 4)) return;
    last_update=tick;
    prior_focus=focused;
    prior_pad_input=pad_input;
    std::scoped_lock lock(slots_gate);
    int keys{};
    const bool* keyboard=focused ? SDL_GetKeyboardState(&keys) : nullptr;
    const auto mouse=focused ? SDL_GetMouseState(nullptr,nullptr) : 0;
    for (size_t i=0;i<slots.size();++i) {
        auto& slot=slots[i];
        if (!slot.profile || !slot.connected) continue;
        const auto& profile=*slot.profile;
        auto* controller=controllers[i];
        Sample sample{slot, pad_input ? controller->m_sdl_gamepad : nullptr, pad_input ? slot.raw : nullptr,
                      slot.id && profile.device=="auto" ? nullptr : keyboard, keys, mouse};
        std::array<float,controls.size()> values{};
        for (size_t j=0;j<controls.size();++j)
            for (const auto& key:profile.inputs[j]) values[j]=std::max(values[j],sample.Value(key));
        for (const auto& chord:profile.chords) {
            if (sample.Value(chord.key) <= .5f) continue;
            for (size_t j=0;j<chord.buttons.size();++j) if (chord.buttons[j]) values[j]=1.f;
        }
        for (size_t j=0;j<StickStart;++j) {
            if (j==LeftTrigger || j==RightTrigger) continue;
            const bool pressed=values[j] >= .5f;
            if (std::exchange(slot.buttons[j],pressed)==pressed) continue;
            if (controls[j].button!=Button::None) controller->Button(controls[j].button,pressed);
            else if (j==Share && pressed) {
                SDL_Event event{};
                event.type=share_event;
                SDL_PushEvent(&event);
            }
        }
        std::array motion{values[20]-values[19],values[18]-values[17],values[24]-values[23],values[22]-values[21],
                          values[LeftTrigger],values[RightTrigger]};
        if (!std::exchange(slot.reshape_motion,false) && slot.motion==motion) continue;
        slot.motion=motion;
        ShapeStick(motion[0],motion[1],profile.left_deadzone);
        ShapeStick(motion[2],motion[3],profile.right_deadzone);
        const std::array axes{int(std::lround(128.f+127.f*motion[0])),int(std::lround(128.f+127.f*motion[1])),
            int(std::lround(128.f+127.f*motion[2])),int(std::lround(128.f+127.f*motion[3])),
            values[LeftTrigger] >= profile.left_trigger ? int(std::lround(255.f*values[LeftTrigger])) : 0,
            values[RightTrigger] >= profile.right_trigger ? int(std::lround(255.f*values[RightTrigger])) : 0};
        for (size_t j=0;j<axes.size();++j)
            if (std::exchange(slot.axes[j],axes[j])!=axes[j]) controller->Axis(Input::Axis(j),axes[j],false);
    }
}
}
