// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_camera_pose.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <memory>
#include <new>

namespace JStarsCameraControls {
struct Popup {
    std::atomic<bool> running{};
    std::atomic<HWND> window{};
};

struct Binding {
    std::atomic<float>& speed;
    std::atomic<bool>& enabled;
    std::atomic<JStarsFreeCamera::Tracking>& tracking;
    std::atomic<bool>& reset;
    std::atomic<unsigned>& keys;
    std::atomic<int>& focus;
    std::atomic<int>& jump;
    std::atomic<uint32_t>& targets;
};

inline Popup popup;
inline constexpr wchar_t WindowClass[] = L"JStarsTrainingCameraControls";
inline constexpr int SpeedBar=1,SpeedLabel=2,Orbit=3,Target=4,Follow=6,Reset=7,FirstJump=10,FirstArrow=20;
inline constexpr UINT_PTR PollControls=1;
inline constexpr std::array<unsigned,10> ArrowKeys{0,1,2,3,8,9,6,7,4,5};

struct State {
    Popup& popup;
    Binding binding;
    unsigned pressed{},pulse{};
    ULONGLONG pulse_until{};
    uint32_t targets{~0u};
};

inline void SetSpeed(HWND window, std::atomic<float>& speed, int percent) {
    percent = std::clamp(percent, 10, 400);
    SetScrollPos(GetDlgItem(window, SpeedBar), SB_CTL, percent, TRUE);
    speed.store(percent / 100.f);
    wchar_t label[64]{};
    swprintf_s(label, L"Camera speed  %.2fx", static_cast<double>(speed.load()));
    SetDlgItemTextW(window, SpeedLabel, label);
}

inline HWND AddControl(HWND parent,const wchar_t* type,const wchar_t* label,DWORD style,
                       int x,int y,int width,int height,int id=0) {
    const auto handle=CreateWindowExW(0,type,label,WS_CHILD|WS_VISIBLE|style,x,y,width,height,parent,
        reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
    if(handle)SendMessageW(handle,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
    return handle;
}

inline bool CreateControls(HWND window,State& state) {
    if(!AddControl(window,L"STATIC",L"",0,14,14,390,23,SpeedLabel))return false;
    const auto bar=AddControl(window,L"SCROLLBAR",L"",WS_TABSTOP|SBS_HORZ,14,40,392,23,SpeedBar);
    if(!bar)return false;
    SetScrollRange(bar,SB_CTL,10,400,FALSE);
    // The native scrollbar draws its own thumb and retains the original range.
    SetSpeed(window,state.binding.speed,static_cast<int>(state.binding.speed.load()*100.f+.5f));
    constexpr std::array<const wchar_t*,2> labels{L"Position",L"Rotation"};
    constexpr std::array<const wchar_t*,4> names{L"Up",L"Down",L"Left",L"Right"};
    constexpr std::array<POINT,4> layout{{{60,20},{60,78},{26,49},{94,49}}};
    constexpr int group_width=149,group_height=110,group_top=76;
    for(int group=0;group<2;++group){
        const int left=group==0?14:257;
        if(!AddControl(window,L"BUTTON",labels[group],BS_GROUPBOX,left,group_top,group_width,group_height))
            return false;
        for(int direction=0;direction<4;++direction){
            const auto pos=layout[direction];
            if(!AddControl(window,L"BUTTON",names[direction],WS_TABSTOP|BS_OWNERDRAW,left+pos.x,
                group_top+pos.y,30,25,FirstArrow+group*4+direction))return false;
        }
    }
    if(!AddControl(window,L"BUTTON",L"Height",BS_GROUPBOX,171,group_top,78,group_height) ||
       !AddControl(window,L"BUTTON",L"Raise camera",WS_TABSTOP|BS_OWNERDRAW,
                   195,group_top+20,30,25,FirstArrow+8) ||
       !AddControl(window,L"BUTTON",L"Lower camera",WS_TABSTOP|BS_OWNERDRAW,
                   195,group_top+78,30,25,FirstArrow+9))return false;
    const auto orbit=AddControl(window,L"BUTTON",L"Orbital Camera",WS_TABSTOP|BS_AUTOCHECKBOX,14,197,130,22,Orbit);
    const auto follow=AddControl(window,L"BUTTON",L"Follow",WS_TABSTOP|BS_AUTOCHECKBOX,149,197,85,22,Follow);
    if(!orbit || !follow || !AddControl(window,L"STATIC",L"Target",0,235,201,42,21))return false;
    const auto target=AddControl(window,L"COMBOBOX",L"",WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST,
        279,197,127,158,Target);
    if(!target || SendMessageW(target,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"None"))<0 ||
       !AddControl(window,L"BUTTON",L"Reset",WS_TABSTOP,328,225,78,24,Reset))return false;
    const auto tracking=state.binding.tracking.load(std::memory_order_relaxed);
    SendMessageW(orbit,BM_SETCHECK,tracking==JStarsFreeCamera::Tracking::Orbital?BST_CHECKED:BST_UNCHECKED,0);
    SendMessageW(follow,BM_SETCHECK,tracking==JStarsFreeCamera::Tracking::Follow?BST_CHECKED:BST_UNCHECKED,0);
    for(int slot=0;slot<5;++slot){
        wchar_t name[16]{};
        swprintf_s(name,L"Character %d",slot+1);
        if(SendMessageW(target,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name))<0 ||
           !AddControl(window,L"BUTTON",name,WS_TABSTOP,14+(slot%3)*104,270+(slot/3)*29,98,25,FirstJump+slot))
            return false;
    }
    SendMessageW(target,CB_SETCURSEL,std::clamp(state.binding.focus.load()+1,0,5),0);
    return AddControl(window,L"STATIC",L"Move to character",0,14,250,125,18)!=nullptr;
}

inline void DrawArrow(const DRAWITEMSTRUCT& item) {
    RECT bounds=item.rcItem;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    DrawFrameControl(item.hDC,&bounds,DFC_BUTTON,DFCS_BUTTONPUSH|
        (pressed?DFCS_PUSHED:0)|(disabled?DFCS_INACTIVE:0));
    constexpr std::array<POINT,4> directions{{{0,-1},{0,1},{-1,0},{1,0}}};
    const auto direction=directions[(item.CtlID-FirstArrow)%directions.size()];
    const LONG x=(bounds.left+bounds.right)/2+int(pressed),y=(bounds.top+bounds.bottom)/2+int(pressed);
    POINT arrow[]{
        {x+direction.x*5,y+direction.y*5},
        {x-direction.x*4+direction.y*5,y-direction.y*4-direction.x*5},
        {x-direction.x*4-direction.y*5,y-direction.y*4+direction.x*5}
    };
    const auto brush=SelectObject(item.hDC,GetSysColorBrush(disabled?COLOR_GRAYTEXT:COLOR_BTNTEXT));
    const auto pen=SelectObject(item.hDC,GetStockObject(NULL_PEN));
    Polygon(item.hDC,arrow,3);
    SelectObject(item.hDC,pen);
    SelectObject(item.hDC,brush);
    if(item.itemState&ODS_FOCUS){
        InflateRect(&bounds,-3,-3);
        DrawFocusRect(item.hDC,&bounds);
    }
}

inline void StopMovement(State& state) {
    state.pressed=0;
    state.pulse=0;
    state.binding.keys.store(0,std::memory_order_relaxed);
}

inline void UpdateControls(HWND window,State& state) {
    const bool enabled=state.binding.enabled.load(std::memory_order_relaxed);
    if(!enabled){
        StopMovement(state);
        ShowWindow(window,SW_HIDE);
        return;
    }
    const auto tracking=state.binding.tracking.load(std::memory_order_relaxed);
    const auto orbit=tracking==JStarsFreeCamera::Tracking::Orbital?BST_CHECKED:BST_UNCHECKED;
    const auto follow=tracking==JStarsFreeCamera::Tracking::Follow?BST_CHECKED:BST_UNCHECKED;
    const auto focus=std::clamp(state.binding.focus.load(std::memory_order_relaxed)+1,0,5);
    if(SendDlgItemMessageW(window,Orbit,BM_GETCHECK,0,0)!=orbit)
        SendDlgItemMessageW(window,Orbit,BM_SETCHECK,orbit,0);
    if(SendDlgItemMessageW(window,Follow,BM_GETCHECK,0,0)!=follow)
        SendDlgItemMessageW(window,Follow,BM_SETCHECK,follow,0);
    if(!SendDlgItemMessageW(window,Target,CB_GETDROPPEDSTATE,0,0) &&
       SendDlgItemMessageW(window,Target,CB_GETCURSEL,0,0)!=focus)
        SendDlgItemMessageW(window,Target,CB_SETCURSEL,focus,0);
    const uint32_t targets=state.binding.targets.load(std::memory_order_relaxed);
    if(state.targets!=targets){
        for(int slot=0;slot<5;++slot)
            EnableWindow(GetDlgItem(window,FirstJump+slot),(targets&(1u<<slot))!=0);
        state.targets=targets;
    }
    if(GetActiveWindow()!=window){
        StopMovement(state);
        return;
    }
    if(GetTickCount64()>=state.pulse_until)state.pulse=0;
    state.pressed=0;
    for(size_t i=0;i<ArrowKeys.size();++i)
        if(SendDlgItemMessageW(window,FirstArrow+int(i),BM_GETSTATE,0,0)&BST_PUSHED)
            state.pressed|=1u<<ArrowKeys[i];
    state.binding.keys.store(state.pressed|state.pulse,std::memory_order_relaxed);
}

inline LRESULT CALLBACK WindowProc(HWND window,UINT message,WPARAM wparam,LPARAM lparam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (message == WM_CREATE) {
        return state && CreateControls(window,*state)?0:-1;
    }
    if(message==WM_DRAWITEM && wparam>=FirstArrow && wparam<FirstArrow+ArrowKeys.size()){
        DrawArrow(*reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));
        return TRUE;
    }
    if(message==WM_TIMER && state && wparam==PollControls){
        UpdateControls(window,*state);
        return 0;
    }
    if(message==WM_SHOWWINDOW && state){
        if(wparam)SetTimer(window,PollControls,16,nullptr);
        else{
            KillTimer(window,PollControls);
            StopMovement(*state);
        }
    }
    if(message==WM_ACTIVATE && state && LOWORD(wparam)==WA_INACTIVE)StopMovement(*state);
    if(message==WM_COMMAND && state){
        const int id=LOWORD(wparam);
        const int event=HIWORD(wparam);
        if((id==Orbit || id==Follow) && event==BN_CLICKED){
            const bool checked=SendDlgItemMessageW(window,id,BM_GETCHECK,0,0)==BST_CHECKED;
            using JStarsFreeCamera::Tracking;
            if(checked){
                state->binding.tracking.store(id==Orbit?Tracking::Orbital:Tracking::Follow,std::memory_order_relaxed);
                SendDlgItemMessageW(window,id==Orbit?Follow:Orbit,BM_SETCHECK,BST_UNCHECKED,0);
            }else{
                state->binding.tracking.store(Tracking::Manual,std::memory_order_relaxed);
            }
            return 0;
        }
        if(id==Reset && event==BN_CLICKED){
            StopMovement(*state);
            state->binding.jump.store(-1,std::memory_order_relaxed);
            state->binding.reset.store(true,std::memory_order_relaxed);
            return 0;
        }
        if(id==Target && event==CBN_SELCHANGE){
            const auto selected=SendDlgItemMessageW(window,Target,CB_GETCURSEL,0,0);
            if(selected>=0 && selected<=5) state->binding.focus.store(int(selected)-1,std::memory_order_relaxed);
            return 0;
        }
        if(id>=FirstJump && id<FirstJump+5 && event==BN_CLICKED){
            const auto slot=id-FirstJump;
            if(state->binding.enabled.load() && (state->binding.targets.load()&(1u<<slot)))
                state->binding.jump.store(slot,std::memory_order_relaxed);
            return 0;
        }
        if(id>=FirstArrow && id<FirstArrow+int(ArrowKeys.size()) && event==BN_CLICKED){
            const auto key=1u<<ArrowKeys[id-FirstArrow];
            if(state->binding.enabled.load() && !(state->pressed&key)){
                state->pulse|=key;
                state->pulse_until=GetTickCount64()+40;
                state->binding.keys.fetch_or(key,std::memory_order_relaxed);
            }
            return 0;
        }
    }
    if (message == WM_HSCROLL && state && reinterpret_cast<HWND>(lparam) == GetDlgItem(window, SpeedBar)) {
        int position = GetScrollPos(GetDlgItem(window, SpeedBar), SB_CTL);
        switch (LOWORD(wparam)) {
        case SB_LINELEFT:  position -= 10; break;
        case SB_LINERIGHT: position += 10; break;
        case SB_PAGELEFT:  position -= 50; break;
        case SB_PAGERIGHT: position += 50; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: position = HIWORD(wparam); break;
        case SB_LEFT:  position = 10; break;
        case SB_RIGHT: position = 400; break;
        default: return 0;
        }
        SetSpeed(window,state->binding.speed,position);
        return 0;
    }
    if (message == WM_DESTROY && state) {
        KillTimer(window,PollControls);
        StopMovement(*state);
        state->popup.window.store(nullptr);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

inline DWORD WINAPI Run(void* parameter) {
    std::unique_ptr<State> state(static_cast<State*>(parameter));
    WNDCLASSW klass{};
    klass.lpfnWndProc = WindowProc;
    klass.hInstance = GetModuleHandleW(nullptr);
    klass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    klass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    klass.lpszClassName = WindowClass;
    RegisterClassW(&klass);
    constexpr DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU;
    constexpr DWORD extended_style=WS_EX_TOOLWINDOW|WS_EX_CONTROLPARENT;
    RECT size{0,0,420,338};
    AdjustWindowRectEx(&size,style,FALSE,extended_style);
    const auto window=CreateWindowExW(extended_style,WindowClass,L"Free Camera",
        style,CW_USEDEFAULT,CW_USEDEFAULT,size.right-size.left,size.bottom-size.top,
        nullptr,nullptr,klass.hInstance,state.get());
    if (window) {
        state->popup.window.store(window);
        ShowWindow(window, SW_SHOWNOACTIVATE);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if(!IsDialogMessageW(window,&message)){
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
    state->popup.running.store(false);
    return 0;
}

inline void Show(Binding binding) {
    if (const auto window = popup.window.load()) {
        ShowWindowAsync(window, SW_SHOWNOACTIVATE);
        return;
    }
    if (popup.running.exchange(true)) return;
    auto* state=new(std::nothrow) State{popup,binding};
    if(state){
        if(const auto thread=CreateThread(nullptr,0,Run,state,0,nullptr)){
            CloseHandle(thread);
            return;
        }
        delete state;
    }
    popup.running.store(false);
}

inline void Hide() {
    if(const auto window=popup.window.load())ShowWindowAsync(window,SW_HIDE);
}
} // namespace JStarsCameraControls
