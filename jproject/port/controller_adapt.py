"""Narrow selection/event adapters over the pinned upstream SDL controller path."""
from pathlib import Path
import hashlib,re
from latency_adapt import instrument
def adapt_controllers(src,out):
    evidence={}
    def write(name,relative,edits,prefix=''):
        original=(src/relative).read_text(encoding='utf-8-sig');text=original
        for before,after in edits:
            if text.count(before)!=1:raise RuntimeError('Controller anchor changed: '+name+' / '+before[:65])
            text=text.replace(before,after)
        text=re.sub(r'#include "([^"/]+)"',lambda m:'#include "'+(src/relative).parent.joinpath(m[1]).resolve().as_posix()+'"' if (src/relative).parent.joinpath(m[1]).exists() else m[0],text)
        text=''.join('#include "'+(Path(__file__).parent/header).as_posix()+'"\n' for header in
                     ('controller_bridge.hpp','controller_profiles.hpp'))+prefix+text
        text=instrument(relative,text)
        target=out/name
        if not target.exists() or target.read_text(encoding='utf-8')!=text:target.write_text(text,encoding='utf-8')
        evidence[name]={'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),'adapted_sha256':hashlib.sha256(text.encode()).hexdigest()}
    write('controller.cpp','src/input/controller.cpp',[
      ('void GameControllers::TryOpenSDLControllers() {','''void GameControllers::TryOpenSDLControllers() {
    if (JStarsControllerProfiles::active) {
        JStarsControllerProfiles::Bind(*this);
        return;
    }'''),
      ('bool GameController::SetVibration(u8 smallMotor, u8 largeMotor) {','''bool GameController::SetVibration(u8 smallMotor, u8 largeMotor) {
    // Send stops even when vibration is disabled. Serialize live stops and guest requests.
    using namespace JStarsControllerProfiles;
    std::unique_lock lock(slots_gate,std::defer_lock);
    if (active) {
        lock.lock();
        if ((smallMotor || largeMotor) && !Vibration(user_id)) return true;
        if (!m_sdl_gamepad) {
            const auto index = GameControllers::GetControllerIndexFromUserID(user_id);
            if (index && *index < slots.size() && slots[*index].raw) {
                return SDL_RumbleJoystick(slots[*index].raw,smallMotor * 257u,largeMotor * 257u,-1);
            }
        }
    }'''),
      ('    std::unordered_set<SDL_JoystickID> assigned_ids;', '''    const auto selected = JStarsInput::Select(new_joysticks, controller_count);
    // Keep GameController objects stable: scePad handles point to these objects.
    if (selected && (!controllers[0]->m_sdl_gamepad || SDL_GetGamepadID(controllers[0]->m_sdl_gamepad)!=selected)) {
        for (int i=0;i<4;++i) {
            auto pad=controllers[i]->m_sdl_gamepad;
            if (i==0 || (pad && SDL_GetGamepadID(pad)==selected)) {
                if(pad)SDL_CloseGamepad(pad);
                controllers[i]->DisconnectController();
                JStarsResetSlot(i+1);
            }
        }
    }
    std::unordered_set<SDL_JoystickID> assigned_ids;'''),
      ('                controllers[i]->user_id = -1;','                JStarsResetSlot(i+1);\n                controllers[i]->user_id = -1;'),
      ('        SDL_Gamepad* pad = SDL_OpenGamepad(id);','        SDL_Gamepad* pad = JStarsInput::Open(id);'),
      ('                c->ConnectController(pad);','''                c->ConnectController(pad);
                JStarsInput::Assigned(id);
                LOG_INFO(Input,"JSTARS_CONTROLLER_ASSIGN slot={} user={} id={} name={}",i+1,u->user_id,id,SDL_GetGamepadName(pad));'''),
      ('    SDL_free(new_joysticks);','''    if (!controllers[0]->m_sdl_gamepad) {
        if (auto u=UserManagement.GetUserByPlayerIndex(1)) {
            controllers[0]->user_id=u->user_id;
            controllers[0]->ConnectController(nullptr);
            UserManagement.LoginUser(u,1);
        }
    }
    SDL_free(new_joysticks);'''),
      ('    ASSERT(g != nullptr);','    if (!g) return static_cast<u8>(-1);')
    ],'namespace Input { void JStarsResetSlot(unsigned char slot); }\n')
    write('input_handler.cpp','src/input/input_handler.cpp',[
      ('void ControllerOutput::FinalizeUpdate(u8 gamepad_index) {','''void ControllerOutput::FinalizeUpdate(u8 gamepad_index) {
    if (JStarsControllerProfiles::Owns(gamepad_index) &&
        (axis != SDL_GAMEPAD_AXIS_INVALID || static_cast<unsigned>(button) <= SDL_GAMEPAD_BUTTON_TOUCHPAD_RIGHT)) return;'''),
      ('void ActivateOutputsFromInputs() {','''void JStarsResetSlot(unsigned char slot) {
    pressed_keys.remove_if([&](const auto& p){return p.first.input.type!=InputType::KeyboardMouse && p.first.input.gamepad_id==slot;});
    toggled_keys.remove_if([&](const auto& p){return p.type!=InputType::KeyboardMouse && p.gamepad_id==slot;});
}

void ActivateOutputsFromInputs() {''')])
    write('sdl_window.cpp','src/sdl_window.cpp',[
      ('    SDL_InitSubSystem(SDL_INIT_GAMEPAD);',
       '    JStarsDualView::RegisterPrimaryWindow();\n    SDL_InitSubSystem(SDL_INIT_GAMEPAD);'),
      ('WindowSDL::~WindowSDL() = default;', '''WindowSDL::~WindowSDL() {
    JStarsDualView::UnregisterPrimaryWindow();
}'''),
      ('    case SDL_EVENT_WINDOW_RESIZED:\n    case SDL_EVENT_WINDOW_MAXIMIZED:', '''    case SDL_EVENT_WINDOW_MAXIMIZED:
        if (JStarsDualView::SessionActive()) SDL_RestoreWindow(window);
        OnResize();
        break;
    case SDL_EVENT_WINDOW_RESIZED:'''),
      ('    case SDL_EVENT_TOGGLE_FULLSCREEN: {', '''    case SDL_EVENT_TOGGLE_FULLSCREEN: {
        if (JStarsDualView::SessionActive()) break;'''),
      ('    if (EmulatorSettings.IsBackgroundControllerInput()) {',
       '''    if (JStarsControllerProfiles::background.has_value()) {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, *JStarsControllerProfiles::background ? "1" : "0");
    } else if (JStarsDualView::enabled || EmulatorSettings.IsBackgroundControllerInput()) {'''),
      ('    if (!SDL_WaitEvent(&event)) {','''    if (!JStarsControllerProfiles::profile_path.empty()) {
        JStarsControllerProfiles::Refresh(controllers, SDL_GetTicks());
        const bool background = JStarsControllerProfiles::background.value_or(
            JStarsDualView::enabled || EmulatorSettings.IsBackgroundControllerInput());
        const bool poll_input = JStarsControllerProfiles::active &&
            (background || SDL_GetKeyboardFocus()!=nullptr);
        const bool ready = SDL_WaitEventTimeout(&event, poll_input ? 4 : JStarsControllerProfiles::ProfileRefreshMs);
        if (JStarsControllerProfiles::active)
            JStarsControllerProfiles::Poll(controllers, SDL_GetKeyboardFocus()!=nullptr,
                background, SDL_EVENT_SCREENSHOT_WITH_OVERLAYS);
        if (!ready) return;
    } else if (!SDL_WaitEvent(&event)) {'''),
      ('    case SDL_EVENT_GAMEPAD_ADDED:', '''    case SDL_EVENT_JOYSTICK_ADDED:
    case SDL_EVENT_JOYSTICK_REMOVED:
        if (JStarsControllerProfiles::active) controllers.TryOpenSDLControllers();
        break;
    case SDL_EVENT_GAMEPAD_ADDED:'''),
      ('    SDL_AddTimer(33, Input::MousePolling, (void*)controllers[0]);',
       '    if (!JStarsControllerProfiles::Owns(0)) SDL_AddTimer(33, Input::MousePolling, (void*)controllers[0]);'),
      ('void WindowSDL::OnKeyboardMouseInput(const SDL_Event* event) {','''void WindowSDL::OnKeyboardMouseInput(const SDL_Event* event) {
    // Short automation taps can arrive together between two guest pad reads.
    static const bool playtest_keyboard = std::getenv("JSTARS_PLAYTEST_KEYBOARD") != nullptr;
    static std::array<Uint64, SDL_SCANCODE_COUNT> pressed_at{};
    if (playtest_keyboard &&
        (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP)) {
        const auto code = static_cast<size_t>(event->key.scancode);
        const bool down = event->type == SDL_EVENT_KEY_DOWN;
        JStarsLatency::Record("sdl_playtest_key", code, down, event->key.repeat);
        if (code < pressed_at.size()) {
            auto& pressed = pressed_at[code];
            if (down && !event->key.repeat) {
                pressed = SDL_GetTicks();
            } else if (!down && pressed) {
                const auto elapsed = SDL_GetTicks() - pressed;
                if (elapsed < 40) SDL_Delay(static_cast<Uint32>(40 - elapsed));
                pressed = 0;
            }
        }
    }'''),
      ('''    if (Libraries::Mouse::PushSDLEvent(event) || Libraries::Keyboard::PushSDLEvent(event)) {''', '''    using namespace JStarsTraining::Live;
    if (JStarsDualView::HandlePrimaryWindowEvent(window, event.type)) {
        OnResize();
        return;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) free_camera_keys = 0;
    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
        const bool down = event.type == SDL_EVENT_KEY_DOWN;
        if (event.key.scancode == SDL_SCANCODE_KP_0 && down &&
            (event.key.mod & SDL_KMOD_CTRL) && free_camera_available) {
            if (!event.key.repeat) {
                free_camera_keys = 0;
                free_camera_popup_keys = 0;
                const bool enable = !free_camera_enabled.load();
                free_camera_reset = enable;
                free_camera_enabled = enable;
                if (enable)
                    JStarsCameraControls::Show({free_camera_speed, free_camera_enabled, free_camera_tracking,
                        free_camera_reset, free_camera_popup_keys, free_camera_focus, free_camera_jump,
                        free_camera_targets});
                else
                    JStarsCameraControls::Hide();
            }
            return;
        }
        if (event.key.scancode == SDL_SCANCODE_KP_5 && down &&
            (event.key.mod & SDL_KMOD_CTRL) && free_camera_enabled) {
            if (!event.key.repeat) {
                free_camera_keys = 0;
                free_camera_popup_keys = 0;
                free_camera_reset = true;
            }
            return;
        }
        constexpr std::array camera_keys{SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_2,
            SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_3,
            SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN};
        for (unsigned i = 0; i < camera_keys.size(); ++i) {
            if (event.key.scancode != camera_keys[i]) continue;
            if (!down) free_camera_keys.fetch_and(~(1u << i));
            if (down && free_camera_enabled) {
                free_camera_keys.fetch_or(1u << i);
                return;
            }
            break;
        }
    }
    if (Libraries::Mouse::PushSDLEvent(event) || Libraries::Keyboard::PushSDLEvent(event)) {'''),
      ('    if (ImGui::Core::ProcessEvent(&event)) {','''    if (JStarsRadialBlur::available && event.type == SDL_EVENT_KEY_DOWN &&
        event.key.key == SDLK_F10 && (event.key.mod & SDL_KMOD_CTRL)) {
        if (!event.key.repeat) {
            const bool visible = !JStarsRadialBlur::visible.load(std::memory_order_relaxed);
            JStarsRadialBlur::visible.store(visible, std::memory_order_relaxed);
            LOG_INFO(Config, "JSTARS_RADIAL_BLUR {}", visible ? "on" : "off");
        }
        return;
    }
    if (!JStarsControllerProfiles::active && JStarsInput::Claim(event)) controllers.TryOpenSDLControllers();
    if (ImGui::Core::ProcessEvent(&event)) {'''),
      ('void WindowSDL::OnGamepadEvent(const SDL_Event* event) {','''void WindowSDL::OnGamepadEvent(const SDL_Event* event) {
    if (controllers.GetGamepadIndexFromJoystickId(event->gdevice.which)>=4) return;
    if (JStarsControllerProfiles::active &&
        JStarsControllerProfiles::Owns(controllers.GetGamepadIndexFromJoystickId(event->gdevice.which)) &&
        (event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN || event->type==SDL_EVENT_GAMEPAD_BUTTON_UP ||
         event->type==SDL_EVENT_GAMEPAD_AXIS_MOTION)) return;
    static unsigned delivered=0;
    if (event->type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && delivered++<16)
        LOG_INFO(Input,"JSTARS_SDL_BUTTON id={} button={}",event->gbutton.which,event->gbutton.button);''')],
      '#include <array>\n#include <cstdlib>\n#include "'+(Path(__file__).parent/'training_camera_controls.hpp').as_posix()+'"\n#include "'+(Path(__file__).parent/'training_runtime.hpp').as_posix()+'"\n#include "'+(Path(__file__).parent/'latency_trace.hpp').as_posix()+'"\n#include "'+(Path(__file__).parent/'radial_blur.hpp').as_posix()+'"\n#include "'+(Path(__file__).parent/'local_dual_primary_window.hpp').as_posix()+'"\n')
    write('pad.cpp','src/core/libraries/pad/pad.cpp',[
      ('Common::ElfInfo::Instance().FirmwareVer() > Common::ElfInfo::FW_350','(!JStarsInput::synthetic_fixture && Common::ElfInfo::Instance().FirmwareVer() > Common::ElfInfo::FW_350)'),
      ('        pData[i].buttons = states[i].buttonsState;','''        pData[i].buttons = states[i].buttonsState;
        JStarsInput::Delivery(static_cast<unsigned>(pData[i].buttons),states[i].axes[0],states[i].axes[1]);''')])
    return evidence
