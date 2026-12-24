// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "gallery_replay_native.hpp"
#include "graphics_settings.hpp"
#include "hud_aspect.hpp"
#include "training_hooks.hpp"
#include <cmath>
#include <span>

namespace JStarsGraphics {
inline JStarsTraining::EntryHook footer_hook;
inline JStarsTraining::EntryHook assist_text_hook;
inline JStarsTraining::EntryHook intro_cutin_hook;
inline JStarsTraining::EntryHook victory_cutin_hook;
inline std::atomic<unsigned> assist_clip_reports{};

inline WindowSize FontTarget() {
    using Dimension = int (__attribute__((sysv_abi)) *)();
    const auto base = module_base.load(std::memory_order_acquire);
    if (base) {
        const auto width = JStarsGuest::Cast<Dimension>(base+0x34cf20)();
        const auto height = JStarsGuest::Cast<Dimension>(base+0x34cf30)();
        if (width > 0 && height > 0) return {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
    }
    return guest_resolution.value_or(WindowSize{1280,720});
}

namespace WideMenu {

inline constexpr size_t DrawSite = 0x263510;
inline constexpr size_t BackgroundManager = 0x7e7060;
inline constexpr size_t BackgroundContainerType = 0x7d06f0;
inline thread_local bool centered{};
inline thread_local bool drawing_backdrop{};
inline uintptr_t original_container_draw{};

inline bool Enabled() noexcept {
    return aspect_ratio == AspectRatio::Ratio21x9 || aspect_ratio == AspectRatio::Ratio32x9;
}

class Viewport {
    using State = void (__attribute__((sysv_abi)) *)(void*);
    uintptr_t base_{};
    void* renderer_{};
    const bool previous_ = centered;
public:
    explicit Viewport(uintptr_t base, bool full = false) noexcept {
        if (centered == !full) return;
        const auto target = FontTarget();
        if (!target.height || uint64_t{target.width} * 9 <= uint64_t{target.height} * 16) return;
        using HudAspectDetail::Field;
        auto* renderer = Field<void*>(reinterpret_cast<const void*>(base), 0x81a8f8);
        const auto* arena = renderer ? Field<const void*>(renderer, 0xa8) : nullptr;
        if (!arena || !Field<uintptr_t>(arena, 0x30)) return;
        base_ = base;
        renderer_ = renderer;
        // This is the same physical viewport used around native split views.
        // Preserve Flash's 1280x720 canvas and font target so authored controls
        // keep the same shape they had under the output viewport correction.
        const auto rect = full ? HudViewport{0.f, 0.f, float(target.width), float(target.height)}
                               : StockHudViewport(target, .5f, .5f);
        JStarsGuest::Cast<State>(base + 0x33eea0)(renderer_);
        using SetViewport = void (__attribute__((sysv_abi)) *)(const HudViewport*);
        JStarsGuest::Cast<SetViewport>(base + 0x52b430)(&rect);
        centered = !full;
    }
    Viewport(const Viewport&) = delete;
    Viewport& operator=(const Viewport&) = delete;
    ~Viewport() {
        if (!renderer_) return;
        JStarsGuest::Cast<State>(base_ + 0x33ef50)(renderer_);
        centered = previous_;
    }
};

inline const void* Backdrop(uintptr_t base) noexcept {
    using HudAspectDetail::Field;
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(base), BackgroundManager);
    if (!manager || !Field<int>(manager, 0x50)) return nullptr;
    const auto* widgets = Field<const void*>(manager, 0x48);
    return widgets && Field<uintptr_t>(widgets, 0) == base + BackgroundContainerType &&
           Field<int>(widgets, 0x2c) ? widgets : nullptr;
}

inline bool CanCompose() noexcept {
    if (!Enabled() || !FrontendCanvas::Active() || JStarsDualView::SessionActive()) return false;
    const auto target = FontTarget();
    return target.height && uint64_t{target.width} * 9 > uint64_t{target.height} * 16;
}

inline bool HasBackdrop(uintptr_t base) noexcept {
    return Backdrop(base) != nullptr;
}

inline void __attribute__((sysv_abi)) Draw(const void* container) {
    using HudAspectDetail::Field;
    using DrawWidget = void (__attribute__((sysv_abi)) *)(void*);
    if (!Field<int>(container, 0x2c)) return;
    const auto base = module_base.load(std::memory_order_acquire);
    const bool compose = CanCompose();
    if (!compose) {
        JStarsGuest::Cast<DrawWidget>(original_container_draw)(const_cast<void*>(container));
        return;
    }
    const bool background = container == Backdrop(base);
    const bool previous = drawing_backdrop;
    if (background) drawing_backdrop = true;
    // The original 263510 traverses the admitted widgets in list order.
    // The common background container can be used by any progress scene.
    for (auto* node = Field<const void*>(container, 0x38); node; node = Field<const void*>(node, 0)) {
        auto* widget = Field<void*>(node, 8);
        if (!Field<int>(widget, 0x2c)) continue;
        const auto* table = Field<const void*>(widget, 0);
        const auto draw = Field<DrawWidget>(table, 0x28);
        if (drawing_backdrop) {
            const Viewport viewport(base, true);
            FrontendCanvas::MarkWideMenu();
            draw(widget);
        } else if (FrontendCanvas::WideMenu() || HasBackdrop(base)) {
            const Viewport viewport(base);
            draw(widget);
        } else {
            draw(widget);
        }
    }
    drawing_backdrop = previous;
}

inline void Prepare(uintptr_t base, size_t size) {
    if (!Enabled()) return;
    using namespace JStarsGalleryReplayNative::Detail;
    const auto original = JStarsMods::Hex("554889e55350837f2c00742e488b5f38eb1166666666662e0f1f840000000000488b1b4885db7412488b7b08837f2c0074ee488b07ff5028ebe64883c4085b5dc3");
    Verify(base, size, DrawSite, original);
    // The unmodified body contains only internal branches and indirect calls.
    // Battle frames take it directly, with no host-side widget traversal.
    original_container_draw = Executable(original);
    auto bridge = JStarsMods::Hex("48b8");
    const auto active = JStarsGuest::Address(&FrontendCanvas::active);
    Append(bridge, std::span(reinterpret_cast<const uint8_t*>(&active), sizeof(active)));
    Append(bridge, JStarsMods::Hex("803800740e"));
    Append(bridge, Jump(JStarsGuest::Address(&Draw)));
    Append(bridge, Jump(original_container_draw));
    const auto jump = Jump(Executable(bridge));
    JStarsGalleryReplayNative::Bytes replacement(original.size(), 0x90);
    std::copy(jump.begin(), jump.end(), replacement.begin());
    JStarsMods::plan.patches.push_back({"graphics:wide-menu-foreground", DrawSite, original,
                                      std::move(replacement)});
}

}

inline void __attribute__((sysv_abi)) UpdateAssistText(void* popup, int label,
                                                      float* scroll, int* delay, float step) {
    using Update=void(__attribute__((sysv_abi))*)(void*,int,float*,int*,float);
    JStarsGuest::Cast<Update>(assist_text_hook.Original())(popup,label,scroll,delay,step);
    int variant{};
    std::memcpy(&variant,static_cast<const std::byte*>(popup)+0x4c,sizeof(variant));
    // Variants 1/2 use the Assist setup layout. Slots 5 and 11 contain the
    // current/comparison Skill names (112a77 and 112eae). Fighter settings,
    // menu labels, captions and other Flash text do not enter this correction.
    if((variant!=1 && variant!=2) || (label!=5 && label!=11))return;
    const auto extent=FontTarget();
    if(extent.height==720)return;
    uintptr_t table{},getter{};
    std::memcpy(&table,popup,sizeof(table));
    if(!table)return;
    std::memcpy(&getter,reinterpret_cast<const void*>(table+0xa8),sizeof(getter));
    if(!getter)return;
    using Context=void*(__attribute__((sysv_abi))*)(void*);
    using Label=std::byte*(__attribute__((sysv_abi))*)(void*,int);
    auto* context=JStarsGuest::Cast<Context>(getter)(popup);
    if(!context)return;
    const auto base=module_base.load(std::memory_order_acquire);
    auto* run=JStarsGuest::Cast<Label>(base+0x1fa950)(context,label);
    if(!run)return;
    int clipped{};
    std::memcpy(&clipped,run+0x84,sizeof(clipped));
    if(!clipped)return;
    // 1122b9/1122c1 already put left/right into target pixels, but 1122c5
    // hardcodes bottom=720. At larger targets that cuts off the Skill line.
    // Retain native placement, horizontal marquee clip, font and scroll state.
    const float bottom=static_cast<float>(extent.height);
    std::memcpy(run+0x4c,&bottom,sizeof(bottom));
    const unsigned bit=1u<<(variant*2+(label==11));
    if(!(assist_clip_reports.fetch_or(bit,std::memory_order_relaxed)&bit))
        std::fprintf(stderr,"JSTARS_ASSIST_TEXT clip target=%ux%u variant=%d label=%d\n",
                     extent.width,extent.height,variant,label);
}

struct FooterTransform {
    float x, y, scale_x, scale_y;
};
static_assert(sizeof(FooterTransform)==16);

inline void RestoreAuthoredPerspective(void* viewport) noexcept {
    const float x = HudAspectDetail::Field<float>(viewport, 0x28);
    if (std::isfinite(x) && x > 0.f) {
        const float y = x * (9.f / 16.f);
        std::memcpy(static_cast<std::byte*>(viewport) + 0x2c, &y, sizeof(y));
    }
}

template<bool perspective = false, class Draw>
inline void DrawInAuthoredViewport(uintptr_t base, const Draw& draw) {
    using HudAspectDetail::Field;
    auto* renderer = Field<std::byte*>(reinterpret_cast<const void*>(base), 0x81a8f8);
    auto* viewport = renderer ? Field<std::byte*>(renderer, 0xc8) : nullptr;
    auto* arena = renderer ? Field<std::byte*>(renderer, 0xa8) : nullptr;
    if (!viewport || !arena || !Field<uintptr_t>(arena, 0x30)) {
        draw();
        return;
    }
    // Mirror the native Flash state push and command-arena copy at 1fbc08/1fbc4e.
    using Push = void* (__attribute__((sysv_abi)) *)(void*);
    using Pop = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Push>(base + 0x33eea0)(renderer);
    const auto cursor = Field<uintptr_t>(arena, 0x30);
    constexpr size_t viewport_bytes = 0x40;
    const auto next = (cursor + viewport_bytes + 15) & ~uintptr_t{15};
    auto* authored_viewport = reinterpret_cast<void*>(cursor);
    std::memcpy(authored_viewport, Field<const std::byte*>(renderer, 0xc8), viewport_bytes);
    constexpr FlashCanvas stock{};
    std::memcpy(authored_viewport, &stock, sizeof(stock));
    if constexpr (perspective)
        RestoreAuthoredPerspective(authored_viewport);
    std::memcpy(arena + 0x30, &next, sizeof(next));
    std::memcpy(arena + 0x38, &next, sizeof(next));
    std::memcpy(renderer + 0xc8, &authored_viewport, sizeof(authored_viewport));
    renderer[0x94] &= std::byte{0xf7};
    draw();
    JStarsGuest::Cast<Pop>(base + 0x33ef50)(renderer);
}

namespace WideMenu {

// Identify the authored backdrop movies by their LLFS section headers
// and the first 128 immutable file bytes. The resource pointer at context+8
// is set by 1fb560/1fb680; 1ff930 keeps the native LLFS bytes at resource+8.
enum class MenuMovie { Foreground, Background, BackgroundOverlay, Route };

inline MenuMovie ClassifyMovie(const void* context) noexcept {
    using HudAspectDetail::Field;
    const auto* resource = Field<const void*>(context, 8);
    const auto* data = resource ? Field<const unsigned char*>(resource, 8) : nullptr;
    if (!data || Field<uint64_t>(data, 0) != 0x0000000353464c4cull ||
        Field<uint64_t>(data, 8) != 0x0000000500000007ull) return MenuMovie::Foreground;
    const auto shape = Field<uint64_t>(data, 16);
    const auto count = Field<uint64_t>(data, 24);
    if (!((shape == 0x000002d000000001ull && count == 36) ||
          (shape == 0x0000011800000001ull && count == 14) ||
          (shape == 1 && count == 0) ||
          (shape == 0x000001b800000001ull && count == 22) ||
          (shape == 0x0000001400000001ull && count == 1) ||
          (shape == 0x00000ce400000001ull && count == 165))) return MenuMovie::Foreground;
    uint64_t fingerprint = 14695981039346656037ull;
    for (size_t i = 0; i < 128; ++i) fingerprint = (fingerprint ^ data[i]) * 1099511628211ull;
    switch (fingerprint) {
    case 0x728ded5aa5ec4dd5ull: // common_bg.sfl
    case 0x94c0889392c61e6eull: // arcade_bg.sfl
    case 0x705d6e3410347749ull: // vr_bg.sfl
        return MenuMovie::Background;
    case 0x5116073dc5734be0ull: // common_shadow.sfl
    case 0xe9a2bc7dda2ed3c6ull: // common_dot_anime / charasele_dot_anime
        return MenuMovie::BackgroundOverlay;
    case 0x645f9e6d76f6defcull: // vr_route.sfl (vr_route.fl3dpt)
        return MenuMovie::Route;
    default:
        return MenuMovie::Foreground;
    }
}

inline void __attribute__((sysv_abi)) DrawFlashRoot(void* context, void* batch, float depth) {
    using HudAspectDetail::Field;
    auto* root = Field<void*>(context, 0x20);
    using Native = void (__attribute__((sysv_abi)) *)(void*, void*, int, float);
    const auto draw = Field<Native>(Field<const void*>(root, 0), 0x40);
    const auto submit = [&] { draw(root, batch, 0, depth); };
    if (!CanCompose()) return submit();
    const auto base = module_base.load(std::memory_order_acquire);
    const auto movie = ClassifyMovie(context);
    const bool wide = FrontendCanvas::WideMenu() || HasBackdrop(base);
    if (drawing_backdrop || movie == MenuMovie::Background ||
        (wide && movie == MenuMovie::BackgroundOverlay)) {
        const Viewport viewport(base, true);
        if (drawing_backdrop || movie == MenuMovie::Background) FrontendCanvas::MarkWideMenu();
        return submit();
    }
    // A perspective timeline (vr_route.fl3dpt and other 3D Flash movies)
    // needs the authored aperture as well as its original physical viewport.
    const bool perspective = movie == MenuMovie::Route || Field<int>(context, 0x54) == 0;
    const auto foreground = [&] {
        if (perspective) DrawInAuthoredViewport<true>(base, submit);
        else submit();
    };
    if (wide) {
        const Viewport viewport(base);
        foreground();
    } else {
        foreground();
    }
}

inline void PrepareFlashRoot(uintptr_t base, size_t size) {
    if (!Enabled()) return;
    using namespace JStarsGalleryReplayNative::Detail;
    using JStarsGalleryReplayNative::Bytes;
    constexpr size_t site = 0x1fbd9e;
    const auto original = JStarsMods::Hex("498b7f20488b0731d24c89f6c5fa10459cff5040");
    Verify(base, size, site, original);
    auto bridge = JStarsMods::Hex("48b8");
    const auto active = JStarsGuest::Address(&FrontendCanvas::active);
    Append(bridge, std::span(reinterpret_cast<const uint8_t*>(&active), sizeof(active)));
    Append(bridge, JStarsMods::Hex("8038007522"));
    Append(bridge, original);
    Append(bridge, Jump(base + site + original.size()));
    Append(bridge, JStarsMods::Hex("4c89ff4c89f6c5fa10459cff1502000000eb08"));
    const auto callback = JStarsGuest::Address(&DrawFlashRoot);
    Append(bridge, std::span(reinterpret_cast<const uint8_t*>(&callback), sizeof(callback)));
    Append(bridge, Jump(base + site + original.size()));
    const auto jump = Jump(Executable(bridge));
    Bytes replacement(original.size(), 0x90);
    std::copy(jump.begin(), jump.end(), replacement.begin());
    JStarsMods::plan.patches.push_back({"graphics:wide-menu-flash-root", site, original, std::move(replacement)});
}
}

inline void __attribute__((sysv_abi)) DrawAuthoredMainMenuRows(const void* widget) {
    using HudAspectDetail::Field;
    if (!Field<int>(widget, 0x30)) return;
    const auto base = module_base.load(std::memory_order_acquire);
    const auto movie = Field<void*>(widget, 0x40);
    const auto depth = Field<float>(widget, 0x34);
    using Draw = void (__attribute__((sysv_abi)) *)(void*, float);
    // Unlike the flat background, these rows use main_menu.fl3dpt. Its native
    // perspective builder applies the physical target's aperture independently
    // of the Flash design extent. Restore the authored aperture for this movie.
    DrawInAuthoredViewport<true>(base, [&] { JStarsGuest::Cast<Draw>(base + 0x1fa9a0)(movie, depth); });
}

inline void PrepareAuthoredMainMenuRows(uintptr_t base, size_t size) {
    using JStarsGalleryReplayNative::Bytes;
    using namespace JStarsGalleryReplayNative::Detail;
    constexpr size_t draw_site = 0x1df950;
    const auto original = JStarsMods::Hex("837f30007411488b4740c5fa1047344889c7e939b00100c3");
    Verify(base, size, draw_site, original);
    const auto put_address = [](Bytes& bytes, uintptr_t address) {
        Append(bytes, std::span(reinterpret_cast<const uint8_t*>(&address), sizeof(address)));
    };
    // Widget 4 is the nine-row Main Menu selector (constructor 139dd0).
    // Other widget vtables and non-authored frames take the original path.
    auto bridge = JStarsMods::Hex("48b8");
    put_address(bridge, base + 0x7c1840);
    Append(bridge, JStarsMods::Hex("483907751d48b8"));
    put_address(bridge, JStarsGuest::Address(&FrontendCanvas::active));
    Append(bridge, JStarsMods::Hex("803800740e"));
    Append(bridge, Jump(JStarsGuest::Address(&DrawAuthoredMainMenuRows)));
    Append(bridge, JStarsMods::Hex("837f3000741a488b4740c5fa1047344889c7"));
    Append(bridge, Jump(base + 0x1fa9a0));
    bridge.push_back(0xc3);
    const auto jump = Jump(Executable(bridge));
    Bytes replacement(original.size(), 0x90);
    std::copy(jump.begin(), jump.end(), replacement.begin());
    JStarsMods::plan.patches.push_back({"graphics:authored-main-menu-rows", draw_site,
                                      original, std::move(replacement)});
}

inline void __attribute__((sysv_abi)) DrawFooter(void* object) {
    using Draw=void(__attribute__((sysv_abi))*)(void*);
    auto original=JStarsGuest::Cast<Draw>(footer_hook.Original());
    const auto address=reinterpret_cast<uintptr_t>(object);
    // 25fed0 constructs seven 0x90-byte text runs. 2605f0 positions them
    // in 1280x720 pixels. 204e90 copies position and glyph scale to the batch.
    constexpr size_t last_field=0x50+6*0x90+0x1c+sizeof(FooterTransform);
    MEMORY_BASIC_INFORMATION region{};
    if(!address ||
       !VirtualQuery(object,&region,sizeof(region)) || region.State!=MEM_COMMIT ||
       (region.Protect&PAGE_GUARD) || (region.Protect&0xff)!=PAGE_READWRITE ||
       address-reinterpret_cast<uintptr_t>(region.BaseAddress)>region.RegionSize ||
       last_field>region.RegionSize-(address-reinterpret_cast<uintptr_t>(region.BaseAddress))){
        original(object);
        return;
    }
    uintptr_t vtable{};
    std::memcpy(&vtable,object,sizeof(vtable));
    const auto base = module_base.load(std::memory_order_acquire);
    if(vtable!=base+0x7d01e0){
        original(object);
        return;
    }
    if (FrontendCanvas::Active()) {
        // Footer labels are queued after the backing Flash viewport is popped.
        if (WideMenu::CanCompose() && (FrontendCanvas::WideMenu() || WideMenu::HasBackdrop(base)) && !WideMenu::centered) {
            const WideMenu::Viewport viewport(base);
            DrawInAuthoredViewport(base, [&] { original(object); });
            return;
        }
        DrawInAuthoredViewport(base, [&] { original(object); });
        return;
    }
    auto* runs=static_cast<std::byte*>(object)+0x50+0x1c;
    std::array<FooterTransform,7> saved{};
    const auto extent=FontTarget();
    const auto canvas=EffectiveHudCanvas(extent);
    const bool fit=aspect_ratio && canvas.width==extent.width && canvas.height==extent.height;
    const float uniform=HudPixelScale(canvas);
    const float x_scale=fit?uniform:extent.width/1280.f;
    const float y_scale=fit?uniform:extent.height/720.f;
    const float x_offset=fit?(extent.width-1280.f*uniform)*.5f:0.f;
    const float y_offset=fit?(extent.height-720.f*uniform)*.5f:0.f;
    std::array<float,7> sizes{};
    for(size_t i=0;i<saved.size();++i){
        auto* transform=runs+i*0x90;
        auto& before=saved[i];
        std::memcpy(&before,transform,sizeof(before));
        if(!std::isfinite(before.x) || !std::isfinite(before.y) ||
           !std::isfinite(before.scale_x) || !std::isfinite(before.scale_y))continue;
        const FooterTransform scaled{x_offset+before.x*x_scale,y_offset+before.y*y_scale,
                                     before.scale_x*x_scale,before.scale_y*y_scale};
        std::memcpy(transform,&scaled,sizeof(scaled));
    }
    for (size_t i=0; i<sizes.size(); ++i) {
        auto* field=runs+i*0x90-0x14;
        std::memcpy(&sizes[i],field,sizeof(float));
        const float size=sizes[i]*y_scale;
        std::memcpy(field,&size,sizeof(size));
    }
    original(object);
    for(size_t i=0;i<saved.size();++i){
        std::memcpy(runs+i*0x90,&saved[i],sizeof(saved[i]));
        std::memcpy(runs+i*0x90-0x14,&sizes[i],sizeof(float));
    }
}


inline float SubtitleScale(WindowSize target) {
    if (aspect_ratio) return HudPixelScale(EffectiveHudCanvas(target));
    return target.height ? static_cast<float>(target.height) / 720.f : 1.f;
}

inline std::array<float,2> SubtitleAnchorOffset(WindowSize target) {
    if (!aspect_ratio || FrontendCanvas::Active() || JStarsDualView::SessionActive()) return {};
    const auto authored = StockHudViewport(target,.5f,.5f);
    // ca300 anchors this run at .25/.80 of the live canvas. Preserve that
    // alignment in the centered authored region at any output aspect.
    return {authored.left+.25f*(authored.right-authored.left-target.width),
            authored.top+.8f*(authored.bottom-authored.top-target.height)};
}

inline void __attribute__((sysv_abi)) DrawSpokenSubtitle(void* text_run, void* queue) {
    const auto base = module_base.load(std::memory_order_acquire);
    using Draw = void (__attribute__((sysv_abi)) *)(void*, void*);
    const auto draw = JStarsGuest::Cast<Draw>(base + 0x204e30);
    const auto target = FontTarget();
    const float scale = SubtitleScale(target);
    const auto offset = SubtitleAnchorOffset(target);
    if (scale == 1.f && offset[0] == 0.f && offset[1] == 0.f) {
        draw(text_run, queue);
        return;
    }
    auto* run = static_cast<std::byte*>(text_run);
    // The font queue copies the run's glyph size and spacing before building
    // geometry at the active render target. Adjust the original anchor and
    // rasterize at the same physical scale as the 16:9 authoring canvas.
    constexpr std::array<size_t, 5> fields{0x08, 0x24, 0x28, 0x1c, 0x20};
    std::array<float, fields.size()> before{};
    for (size_t i = 0; i < fields.size(); ++i) {
        std::memcpy(&before[i], run + fields[i], sizeof(float));
        const float pixels = i < 3 ? before[i] * scale : before[i] + offset[i-3];
        std::memcpy(run + fields[i], &pixels, sizeof(pixels));
    }
    draw(text_run, queue);
    for (size_t i = 0; i < fields.size(); ++i)
        std::memcpy(run + fields[i], &before[i], sizeof(float));
}

template<JStarsTraining::EntryHook& Hook, bool RightEdge>
inline void __attribute__((sysv_abi)) DrawCinematicOverlay(void* widget) {
    using Draw = void (__attribute__((sysv_abi)) *)(void*);
    const auto native = JStarsGuest::Cast<Draw>(Hook.Original());
    if (HudAspectDetail::Field<unsigned>(widget,0x28) < 2) return;
    const auto base = module_base.load(std::memory_order_acquire);
    const auto* battle = HudAspectDetail::Field<const void*>(reinterpret_cast<const void*>(base),0x7e4fe8);
    if (battle && HudAspectDetail::Field<int>(battle,0x18)) {
        native(widget);
        return;
    }
    const NativeHudViewport viewport(RightEdge?1.f:.5f,.5f);
    native(widget);
}

namespace IntroCorners {

inline constexpr uint32_t LabelToken(std::string_view name) noexcept {
    uint32_t token = 1;
    for (const unsigned char ch : name) token = (token + ch) * 0x89;
    return token;
}

// Every stock fighter and support intro places one of these root symbols
// during fl_logo. The shared gallery demoplay clip is a different asset.
inline constexpr std::array<uint32_t, 4> SeriesLabels{
    LabelToken("p_logo_tx"), LabelToken("p_logo_tx_"),
    LabelToken("p_tx_logo"), LabelToken("p_tx_logo_000")};

// The native root draw at 201a70 reads the playlist at root+100, then
// 1fccd0 submits each record's outgoing and current nodes in that order.
struct Layer {
    void* outgoing;
    void* current;
    uint64_t clip;
};
static_assert(sizeof(Layer) == 0x18 && offsetof(Layer, current) == 8);

struct Playlist {
    std::array<std::byte, 0x10> native_header;
    Layer* layers;
    uint16_t count;
};
static_assert(offsetof(Playlist, layers) == 0x10 && offsetof(Playlist, count) == 0x18);

template<class T> class DrawValue {
    T& field_;
    const T original_;
public:
    DrawValue(T& field, T value) noexcept : field_(field), original_(field) { field_ = value; }
    DrawValue(const DrawValue&) = delete;
    DrawValue& operator=(const DrawValue&) = delete;
    ~DrawValue() { field_ = original_; }
};

inline Layer* FindSeriesLayer(Playlist* playlist) noexcept {
    using HudAspectDetail::Field;
    if (!playlist || !playlist->layers) return nullptr;
    const auto layers = std::span(playlist->layers, playlist->count);
    const auto found = std::ranges::find_if(layers, [](const Layer& layer) {
        if (!layer.current || !Field<const void*>(layer.current, 0x120)) return false;
        const auto token = Field<uint32_t>(layer.current, 0x128);
        return std::ranges::find(SeriesLabels, token) != SeriesLabels.end();
    });
    if (found == layers.end() || (found->clip & 0xffffu)) return nullptr;
    return &*found;
}

inline bool UseCorners(uintptr_t base) noexcept {
    if (!hud_fit_aspect || !base || !HudAspectDetail::image ||
        hud_placement != HudPlacement::Native || JStarsDualView::SessionActive()) return false;
    const auto* config = HudAspectDetail::Field<const void*>(reinterpret_cast<const void*>(base), 0x7e4fe8);
    return config && !HudAspectDetail::Field<int>(config, 0x18);
}

inline void Draw(uintptr_t base, void* context) {
    using Flash = void (__attribute__((sysv_abi)) *)(void*, void*, float);
    const auto* renderer = HudAspectDetail::Field<const void*>(reinterpret_cast<const void*>(base), 0x81a8f8);
    auto* queue = HudAspectDetail::Field<void*>(renderer, 0xa0);
    JStarsGuest::Cast<Flash>(base + 0x1fbbc0)(context, queue, 0.f);
}

inline void __attribute__((sysv_abi)) DrawNameAndSeries(void* context) {
    using HudAspectDetail::Field;
    const auto base = module_base.load(std::memory_order_acquire);
    if (!UseCorners(base)) return Draw(base, context);
    const auto* root = Field<const void*>(context, 0x20);
    auto* playlist = root ? Field<Playlist*>(root, 0x100) : nullptr;
    auto* series = FindSeriesLayer(playlist);
    if (!series) return Draw(base, context);
    Layer corner{nullptr, series->current, 0};
    {
        const DrawValue hide(series->current, static_cast<void*>(nullptr));
        Draw(base, context);
    }
    {
        const NativeHudViewport viewport(0.f, 0.f);
        const DrawValue layers(playlist->layers, &corner);
        const DrawValue count(playlist->count, uint16_t{1});
        Draw(base, context);
    }
}

inline void __attribute__((sysv_abi)) DrawTeam(void* context) {
    const auto base = module_base.load(std::memory_order_acquire);
    if (!UseCorners(base)) return Draw(base, context);
    const NativeHudViewport viewport(1.f, 0.f);
    Draw(base, context);
}

inline void Prepare(uintptr_t base, size_t size) {
    using JStarsGalleryReplayNative::Bytes;
    using namespace JStarsGalleryReplayNative::Detail;
    auto name = JStarsMods::Hex("488bb0a0000000c5f857c0e8175a1300");
    auto team = JStarsMods::Hex("488bb0a0000000c5f857c05b415e5de9ea591300");
    Verify(base, size, 0xc6199, name);
    Verify(base, size, 0xc61c2, team);
    // Preserve the native owner checks, draw order and the team's tail
    // return. These two sites already hold their Flash context in RDI.
    auto draw_name = JStarsMods::Hex("48b80000000000000000ffd090909090");
    const auto name_callback = JStarsGuest::Address(&DrawNameAndSeries);
    std::memcpy(draw_name.data() + 2, &name_callback, sizeof(name_callback));
    auto draw_team = JStarsMods::Hex("5b415e5d");
    Append(draw_team, Jump(JStarsGuest::Address(&DrawTeam)));
    draw_team.resize(team.size(), 0x90);
    JStarsMods::plan.patches.push_back({"graphics:intro-series-corner", 0xc6199, std::move(name), std::move(draw_name)});
    JStarsMods::plan.patches.push_back({"graphics:intro-team-corner", 0xc61c2, std::move(team), std::move(draw_team)});
}

}

inline void PrepareMenuText(uintptr_t base, size_t size) {
    if (!guest_resolution && !aspect_ratio) return;
    if (aspect_ratio && *aspect_ratio != AspectRatio::Ratio16x9)
        PrepareAuthoredMainMenuRows(base, size);
    WideMenu::Prepare(base, size);
    WideMenu::PrepareFlashRoot(base, size);
    auto& patches = JStarsMods::plan.patches;
    // Replace the widget's tail jump and alignment NOP. The existing HUD
    // visibility hook still owns the entry to the subtitle widget.
    auto subtitle = JStarsMods::Hex("ff2500000000000000000000000090");
    const auto draw_subtitle = JStarsGuest::Address(&DrawSpokenSubtitle);
    std::memcpy(subtitle.data() + 6, &draw_subtitle, sizeof(draw_subtitle));
    patches.push_back({"graphics:spoken-subtitle-scale", 0xca421,
        JStarsMods::Hex("e90aaa1300662e0f1f840000000000"), std::move(subtitle)});
    auto assist=assist_text_hook.Prepare(base,size,0x112150,
        JStarsMods::Hex("554889e54157415641554154534883ec48"),
        JStarsGuest::Address(&UpdateAssistText));
    assist.owner="graphics:assist-skill-text-clip";
    patches.push_back(std::move(assist));
    // 346f80 receives the clip in target pixels. The viewport descriptor
    // holds current drawing units at +0/+4 and target pixels at +10/+14.
    // Clamp explicit rectangles in pixels before 36bab0/36baf0 convert them.
    patches.push_back({"graphics:font-clip-target-extent", 0x346f9d,
        JStarsMods::Hex("c5fa1020c5fa105804"), JStarsMods::Hex("0f126010c5f970dc01")});
    // The no-clip case instead uses the full extent in current drawing units.
    patches.push_back({"graphics:font-unclipped-layout-extent", 0x346fcf,
        JStarsMods::Hex("c7839400000000000000c7839800000000000000"),
        JStarsMods::Hex("48c7839400000000000000c5fa1020c5fa105804")});
    auto footer = footer_hook.Prepare(base,size,0x2602b0,
        JStarsMods::Hex("554889e5415741564154534889fb"),JStarsGuest::Address(&DrawFooter));
    footer.owner = "graphics:menu-button-footer";
    patches.push_back(std::move(footer));
    if (aspect_ratio && *aspect_ratio != AspectRatio::Ratio16x9) {
        // Keep the whole intro on its authored canvas by default. Fit can
        // use separate edge viewports for the series and team layers.
        IntroCorners::Prepare(base, size);
        auto intro = intro_cutin_hook.Prepare(base,size,0xc6160,
            JStarsMods::Hex("554889e54156534889fb837b2802"),
            reinterpret_cast<uintptr_t>(&DrawCinematicOverlay<intro_cutin_hook,false>));
        auto victory = victory_cutin_hook.Prepare(base,size,0xcd760,
            JStarsMods::Hex("554889e54156534883ec104889fb"),
            reinterpret_cast<uintptr_t>(&DrawCinematicOverlay<victory_cutin_hook,true>));
        intro.owner = victory.owner = "graphics:cutin-viewport";
        patches.push_back(std::move(intro));
        patches.push_back(std::move(victory));
    }
}
}
