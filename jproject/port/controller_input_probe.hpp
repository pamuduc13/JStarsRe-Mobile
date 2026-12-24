// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#include <unistd.h>
#endif

namespace JStarsControllerProbe {

inline std::string Guid(SDL_JoystickID id) {
    char result[33]{};
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), result, sizeof(result));
    return result;
}

inline std::string DeviceKey(SDL_JoystickID id, bool raw) {
    const auto guid = Guid(id);
    const auto* path = SDL_GetJoystickPathForID(id);
    std::string identity = path ? path : "";
    if (identity.empty()) {
        // Some virtual/mapped controllers have no device path. Preserve their
        // ordinal within an identical model rather than collapsing their IDs.
        int count = 0, ordinal = 0;
        std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetJoysticks(&count), SDL_free);
        if (ids) for (int i = 0; i < count; ++i) {
            const auto other = ids.get()[i];
            const auto* other_path = SDL_GetJoystickPathForID(other);
            if (other < id && (!other_path || !*other_path) && Guid(other) == guid) ++ordinal;
        }
        identity = "#" + std::to_string(ordinal);
    }
    uint64_t key = UINT64_C(14695981039346656037);
    for (const unsigned char byte : identity) {
        key ^= byte;
        key *= UINT64_C(1099511628211);
    }
    char digest[17]{};
    std::snprintf(digest, sizeof(digest), "%016llx", static_cast<unsigned long long>(key));
    return std::string(raw ? "raw:" : "gamepad:") + guid + ":" + digest;
}

inline float AxisValue(Sint16 value) {
    return value < 0 ? value / 32768.f : value / 32767.f;
}

inline void Sample(nlohmann::json& inputs, std::string token, float value) {
    inputs.push_back({{"input", std::move(token)}, {"value", value}});
}

inline void AxisSamples(nlohmann::json& inputs, const std::string& token, float value) {
    Sample(inputs, token + "+", std::max(0.f, value));
    Sample(inputs, token + "-", std::max(0.f, -value));
}

inline const char* Backend(SDL_GamepadType type) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_XBOX360:
    case SDL_GAMEPAD_TYPE_XBOXONE: return "Xbox / SDL";
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return "PlayStation / SDL";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "Nintendo / SDL";
    default: return "SDL Gamepad";
    }
}

class Device {
public:
    explicit Device(SDL_JoystickID id) {
        if (SDL_IsGamepad(id)) gamepad = SDL_OpenGamepad(id);
        joystick = gamepad ? SDL_GetGamepadJoystick(gamepad) : SDL_OpenJoystick(id);
        if (!joystick) return;
        raw_key = DeviceKey(id, true);
        const auto* label = SDL_GetJoystickName(joystick);
        name = label ? label : "Controller";
        raw_buttons.resize(std::max(0, SDL_GetNumJoystickButtons(joystick)));
        raw_axes.resize(std::max(0, SDL_GetNumJoystickAxes(joystick)));
        raw_hats.resize(std::max(0, SDL_GetNumJoystickHats(joystick)));
        if (gamepad) {
            gamepad_key = DeviceKey(id, false);
            const auto* mapped = SDL_GetGamepadName(gamepad);
            gamepad_name = mapped ? mapped : name;
            gamepad_backend = Backend(SDL_GetGamepadType(gamepad));
            for (size_t i = 0; i < mapped_buttons.size(); ++i)
                has_button[i] = SDL_GamepadHasButton(gamepad, SDL_GamepadButton(i));
            for (size_t i = 0; i < mapped_axes.size(); ++i)
                has_axis[i] = SDL_GamepadHasAxis(gamepad, SDL_GamepadAxis(i));
        }
    }

    ~Device() {
        if (gamepad) SDL_CloseGamepad(gamepad);
        else if (joystick) SDL_CloseJoystick(joystick);
    }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    bool Valid() const { return joystick != nullptr; }

    bool Update() {
        bool changed = !std::exchange(sampled, true);
        const auto update = [&changed](auto& previous, auto value) {
            changed |= std::exchange(previous, value) != value;
        };
        for (size_t i = 0; i < raw_buttons.size(); ++i)
            update(raw_buttons[i], SDL_GetJoystickButton(joystick, int(i)));
        for (size_t i = 0; i < raw_axes.size(); ++i)
            update(raw_axes[i], SDL_GetJoystickAxis(joystick, int(i)));
        for (size_t i = 0; i < raw_hats.size(); ++i)
            update(raw_hats[i], SDL_GetJoystickHat(joystick, int(i)));
        if (gamepad) {
            for (size_t i = 0; i < mapped_buttons.size(); ++i)
                if (has_button[i]) update(mapped_buttons[i], SDL_GetGamepadButton(gamepad, SDL_GamepadButton(i)));
            for (size_t i = 0; i < mapped_axes.size(); ++i)
                if (has_axis[i]) update(mapped_axes[i], SDL_GetGamepadAxis(gamepad, SDL_GamepadAxis(i)));
        }
        return changed;
    }

    void Snapshot(nlohmann::json& devices) const {
        nlohmann::json raw = nlohmann::json::array();
        for (size_t i = 0; i < raw_buttons.size(); ++i)
            Sample(raw, "raw_button:" + std::to_string(i), raw_buttons[i] ? 1.f : 0.f);
        std::array<float, 6> raw_preview{};
        for (size_t i = 0; i < raw_axes.size(); ++i) {
            const float value = AxisValue(raw_axes[i]);
            AxisSamples(raw, "raw_axis:" + std::to_string(i), value);
            if (i < raw_preview.size()) raw_preview[i] = i < 4 ? value : std::max(0.f, value);
        }
        for (size_t i = 0; i < raw_hats.size(); ++i)
            for (const int mask : {SDL_HAT_UP, SDL_HAT_RIGHT, SDL_HAT_DOWN, SDL_HAT_LEFT})
                Sample(raw, "hat:" + std::to_string(i) + ":" + std::to_string(mask), raw_hats[i] & mask ? 1.f : 0.f);
        if (gamepad) {
            nlohmann::json mapped = nlohmann::json::array();
            for (size_t i = 0; i < mapped_buttons.size(); ++i)
                if (has_button[i]) Sample(mapped, "button:" + std::to_string(i), mapped_buttons[i] ? 1.f : 0.f);
            std::array<float, 6> axes{};
            for (size_t i = 0; i < axes.size(); ++i) {
                if (!has_axis[i]) continue;
                const float value = AxisValue(mapped_axes[i]);
                axes[i] = i < 4 ? value : std::max(0.f, value);
                AxisSamples(mapped, "axis:" + std::to_string(i), axes[i]);
            }
            for (const auto& extra : raw) mapped.push_back(extra);
            devices.push_back({{"id", gamepad_key}, {"name", gamepad_name}, {"backend", gamepad_backend},
                               {"axes", axes}, {"inputs", std::move(mapped)}});
        }
        devices.push_back({{"id", raw_key}, {"name", name}, {"backend", "Raw Joystick / HID"},
                           {"axes", raw_preview}, {"inputs", std::move(raw)}});
    }

private:
    SDL_Gamepad* gamepad{};
    SDL_Joystick* joystick{};
    std::string name, gamepad_name, gamepad_backend, raw_key, gamepad_key;
    std::vector<Uint8> raw_buttons, raw_hats;
    std::vector<Sint16> raw_axes;
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> has_button{}, mapped_buttons{};
    std::array<bool, 6> has_axis{};
    std::array<Sint16, 6> mapped_axes{};
    bool sampled{};
};

inline bool InputPipeOpen() {
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (!input || input == INVALID_HANDLE_VALUE) return false;
    if (GetFileType(input) == FILE_TYPE_CHAR) return true;
    return PeekNamedPipe(input, nullptr, 0, nullptr, nullptr, nullptr) != 0;
#else
    pollfd input{STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 0) <= 0) return true;
    if (input.revents & (POLLHUP | POLLERR | POLLNVAL)) return false;
    char data{};
    return !(input.revents & POLLIN) || read(STDIN_FILENO, &data, 1) > 0;
#endif
}

inline int Run() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) {
        std::cout << nlohmann::json{{"error", "SDL could not initialize controller detection."}}.dump() << std::endl;
        return 1;
    }
    {
        std::map<SDL_JoystickID, Device> open;
        bool first = true;
        Uint64 last_scan{};
        do {
            SDL_Event event;
            const auto now = SDL_GetTicks();
            bool scan = first || now - last_scan >= 1000;
            bool changed = std::exchange(first, false);
            while (SDL_PollEvent(&event)) {
                switch (event.type) {
                case SDL_EVENT_JOYSTICK_ADDED:
                case SDL_EVENT_JOYSTICK_REMOVED: scan = true; break;
                case SDL_EVENT_GAMEPAD_ADDED:
                case SDL_EVENT_GAMEPAD_REMOVED:
                case SDL_EVENT_GAMEPAD_REMAPPED:
                    changed |= open.erase(event.gdevice.which) != 0;
                    scan = true;
                    break;
                }
            }
            if (scan) {
                last_scan = now;
                int count = 0;
                std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetJoysticks(&count), SDL_free);
                if (ids) {
                    changed |= std::erase_if(open, [&](const auto& item) {
                        return std::find(ids.get(), ids.get() + count, item.first) == ids.get() + count;
                    }) != 0;
                    for (int i = 0; i < count; ++i) {
                        auto found = open.try_emplace(ids.get()[i], ids.get()[i]).first;
                        if (!found->second.Valid()) open.erase(found);
                    }
                }
            }
            for (auto& [id, device] : open) changed |= device.Update();
            if (changed) {
                nlohmann::json devices = nlohmann::json::array();
                for (const auto& [id, device] : open) device.Snapshot(devices);
                std::cout << nlohmann::json{{"devices", std::move(devices)}}.dump(
                    -1, ' ', false, nlohmann::json::error_handler_t::replace) << std::endl;
            }
            if (!std::cout || !InputPipeOpen()) break;
            SDL_Delay(32);
        } while (true);
    }
    SDL_Quit();
    return 0;
}

}  // namespace JStarsControllerProbe
