// Building blocks for the mod's own panels (UMG widgets made at run time), used by owners_ui.cpp, hero_menu.cpp and menu_lock.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <initializer_list>
#include <string>
#include <vector>

#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>

#include "../hooks/ue.hpp"

namespace e33::widgets {

using namespace RC;
using namespace RC::Unreal;

struct Rgba { float r, g, b, a; };
// Couleur sRGB 0xRRGGBB -> FLinearColor (UMG travaille en linéaire).
inline Rgba col(uint32_t hex, float a = 1.f)
{
    auto lin = [](uint32_t c) { return std::pow(static_cast<float>(c) / 255.f, 2.2f); };
    return {lin((hex >> 16) & 0xFF), lin((hex >> 8) & 0xFF), lin(hex & 0xFF), a};
}
inline const Rgba kInk = col(0xf1ece2), kDim = col(0xa29d93), kGold = col(0xe2cba0), kPanel = col(0x141312, 0.9f),
           kKeyBg = col(0x1c1b19), kKeyRim = col(0xcbb68c), kLine = col(0xece6da, 0.14f), kHighlight = col(0xe2cba0, 0.16f);
// Hôte : or ; puis azur, rose, vert (maquette).
inline Rgba player_col(uint8_t id)
{
    static const uint32_t pal[] = {0xe4c27e, 0x86c5e8, 0xe89a9a, 0x9fd39a};
    return col(pal[std::min<size_t>(id, 3)]);
}

// Énumérations UMG
enum : int { HFill = 0, HLeft = 1, HCenter = 2, HRight = 3 };
enum : int { VFill = 0, VTop = 1, VCenter = 2, VBottom = 3 };
constexpr int kHitTestInvisible = 3;   // ESlateVisibility
constexpr int kJustifyCenter = 1;      // ETextJustify

// --- Construction de widgets ------------------------------------------------------------------

inline UObject* make(const wchar_t* cls_path, UObject* outer, const wchar_t* tag)
{
    auto* cls = static_cast<UClass*>(ue::find_object(cls_path));
    if (!cls || !outer) return nullptr;
    static int seq = 0;
    const std::wstring name = std::wstring(L"E33Coop_") + tag + L"_" + std::to_wstring(++seq);   // unique dans l'outer
    FStaticConstructObjectParameters p{cls, outer};
    p.Name = FName(name.c_str(), FNAME_Add);
    return UObjectGlobals::StaticConstructObject(p);
}

inline void call_floats(UObject* o, const wchar_t* fn, const wchar_t* param, std::initializer_list<float> v)
{
    ue::Call c(o, fn);
    void* d = c.param_ptr(param);
    if (!d || c.param_size(param) < v.size() * sizeof(float)) return;
    std::memcpy(d, v.begin(), v.size() * sizeof(float));
    c.invoke();
}
inline void call_color(UObject* o, const wchar_t* fn, const wchar_t* param, const Rgba& c) { call_floats(o, fn, param, {c.r, c.g, c.b, c.a}); }
inline void call_int(UObject* o, const wchar_t* fn, const wchar_t* param, int64_t v)
{
    ue::Call c(o, fn);
    if (c) c.set_int(param, v).invoke();
}
// FVector2D : doubles en UE5 (16 o), floats sinon.
inline void call_vec2(UObject* o, const wchar_t* fn, const wchar_t* param, double x, double y)
{
    ue::Call c(o, fn);
    void* d = c.param_ptr(param);
    if (!d) return;
    if (c.param_size(param) == 16) { auto* v = static_cast<double*>(d); v[0] = x; v[1] = y; }
    else if (c.param_size(param) == 8) { auto* v = static_cast<float*>(d); v[0] = static_cast<float>(x); v[1] = static_cast<float>(y); }
    else return;
    c.invoke();
}
// Ajout d'un enfant (SetContent, AddChildToOverlay…) : renvoie le slot.
inline UObject* add_child(UObject* parent, const wchar_t* fn, UObject* child)
{
    ue::Call c(parent, fn);
    if (!c || !child) return nullptr;
    c.set_object(L"Content", child).invoke();
    return c.out_object(L"ReturnValue");
}
inline void align(UObject* w_or_slot, int h, int v)
{
    call_int(w_or_slot, L"SetHorizontalAlignment", L"InHorizontalAlignment", h);
    call_int(w_or_slot, L"SetVerticalAlignment", L"InVerticalAlignment", v);
}
inline void pad(UObject* w_or_slot, float l, float t, float r, float b) { call_floats(w_or_slot, L"SetPadding", L"InPadding", {l, t, r, b}); }
inline void remove_widget(UObject* w)
{
    ue::Call c(w, L"RemoveFromParent");
    if (c) c.invoke();
}

// FText d'une chaîne (KismetTextLibrary::Conv_StringToText), copié brut dans le paramètre (comme overlay.cpp).
inline void set_text(UObject* tb, const std::string& s)
{
    UObject* ktl = ue::find_object(L"/Script/Engine.Default__KismetTextLibrary");
    ue::Call conv(ktl, L"Conv_StringToText");
    if (!conv) return;
    const std::wstring w = ue::from_utf8(s);
    conv.set_string(L"InString", w.c_str());
    if (!conv.invoke()) return;
    const void* ft = conv.param_ptr(L"ReturnValue");
    ue::Call c(tb, L"SetText");
    if (c && ft && c.param_size(L"InText") == conv.param_size(L"ReturnValue")) c.set_raw(L"InText", ft).invoke();
}

// Police d'un texte du jeu (src), taille changée. Copie brute dans le tampon de SetFont : le jeu en fait sa propre
// copie, et le tampon n'est jamais détruit (compteurs de références inchangés). src nul : police par défaut du TextBlock.
inline void set_font(UObject* tb, UObject* src, float size)
{
    ue::Call c(tb, L"SetFont");
    auto* sp = CastField<FStructProperty>(c.param_property(L"InFontInfo"));
    void* dst = c.param_ptr(L"InFontInfo");
    UObject* from = src ? src : tb;
    FProperty* fp = ue::prop(from, L"Font");
    if (!sp || !dst || !fp || fp->GetSize() != sp->GetSize()) return;
    std::memcpy(dst, fp->ContainerPtrToValuePtr<void>(from), static_cast<size_t>(sp->GetSize()));
    if (FProperty* sz = ue::struct_member(sp->GetStruct(), L"Size"); sz && sz->GetSize() == 4)
        *static_cast<float*>(sz->ContainerPtrToValuePtr<void>(dst)) = size;
    c.invoke();
}

inline UObject* text(UObject* outer, const std::string& s, const Rgba& color, float size, UObject* font_src)
{
    UObject* tb = make(L"/Script/UMG.TextBlock", outer, L"Text");
    if (!tb) return nullptr;
    set_font(tb, font_src, size);
    set_text(tb, s);
    call_color(tb, L"SetColorAndOpacity", L"InColorAndOpacity", color);   // FSlateColor : couleur puis règle 0 (couleur donnée)
    call_vec2(tb, L"SetShadowOffset", L"InShadowOffset", 1, 1);
    call_color(tb, L"SetShadowColorAndOpacity", L"InShadowColorAndOpacity", {0, 0, 0, 0.85f});
    return tb;
}

inline UObject* border(UObject* outer, const Rgba& c, float p, int h, int v, const wchar_t* tag = L"Border")
{
    UObject* b = make(L"/Script/UMG.Border", outer, tag);
    if (!b) return nullptr;
    call_color(b, L"SetBrushColor", L"InBrushColor", c);   // pinceau par défaut : rectangle blanc, teinté
    pad(b, p, p, p, p);
    align(b, h, v);
    return b;
}

inline UObject* sizebox(UObject* outer, float w, float h, const wchar_t* tag = L"Size")
{
    UObject* sb = make(L"/Script/UMG.SizeBox", outer, tag);
    if (!sb) return nullptr;
    if (w > 0) call_floats(sb, L"SetWidthOverride", L"InWidthOverride", {w});
    if (h > 0) call_floats(sb, L"SetHeightOverride", L"InHeightOverride", {h});
    return sb;
}

// Losange : boîte tournée de 45°, liseré couleur du joueur, fond sombre, initiale redressée.
inline UObject* diamond(UObject* outer, float side, const Rgba& c, const std::string& initial, UObject* font_src, const wchar_t* tag)
{
    UObject* sb = sizebox(outer, side, side, tag);
    if (!sb) return nullptr;
    call_floats(sb, L"SetRenderTransformAngle", L"Angle", {45.f});
    if (initial.empty()) {   // petit losange plein (panneau)
        UObject* fill = border(outer, c, 0, HFill, VFill);
        if (!fill) return nullptr;
        add_child(sb, L"SetContent", fill);
        return sb;
    }
    UObject* rim = border(outer, c, 2, HFill, VFill);
    UObject* fill = border(outer, kPanel, 0, HCenter, VCenter);
    UObject* tb = text(outer, initial, c, side * 0.5f, font_src);
    if (!rim || !fill || !tb) return nullptr;
    call_floats(tb, L"SetRenderTransformAngle", L"Angle", {-45.f});
    call_int(tb, L"SetJustification", L"InJustification", kJustifyCenter);
    add_child(fill, L"SetContent", tb);
    add_child(rim, L"SetContent", fill);
    add_child(sb, L"SetContent", rim);
    return sb;
}

// Widgets du mod parmi les enfants d'un panneau (nom « E33Coop_<tag>_… »).
inline std::vector<UObject*> ours(UObject* panel, const std::string& prefix)
{
    std::vector<UObject*> out;
    for (UObject* slot : ue::get_object_array(panel, L"Slots")) {
        UObject* w = ue::get_object(slot, L"Content");
        if (w && ue::short_name(w).rfind(prefix, 0) == 0) out.push_back(w);
    }
    return out;
}

inline UObject* tree_of(UObject* user_widget)
{
    UObject* t = ue::get_object(user_widget, L"WidgetTree");
    return t ? t : user_widget;
}

inline std::string initial(const std::string& name)
{
    const std::wstring w = ue::from_utf8(name);
    if (w.empty()) return "?";
    return ue::to_utf8(std::wstring(1, static_cast<wchar_t>(std::towupper(w[0]))));
}

inline void add_vb(UObject* vb, UObject* w, float t, float b)
{
    if (UObject* slot = add_child(vb, L"AddChildToVerticalBox", w)) pad(slot, 0, t, 0, b);
}

// Cellule qui remplit la largeur restante d'une HorizontalBox (FSlateChildSize { float Value; uint8 SizeRule }).
inline void fill_slot(UObject* s)
{
    ue::Call c(s, L"SetSize");
    if (auto* d = static_cast<uint8_t*>(c.param_ptr(L"InSize")); d && c.param_size(L"InSize") >= 5) {
        const float one = 1.f;
        std::memcpy(d, &one, 4);
        d[4] = 1;
        c.invoke();
    }
}

// Ligne « libellé ……… marque valeur », surlignée si choisie (F9) : fond doré léger et chevron.
inline void add_row(UObject* outer, UObject* vb, UObject* font, const std::string& label, const std::string& value, const Rgba& label_col,
             const Rgba& value_col, bool diamond_mark, bool selected, float size)
{
    UObject* hb = make(L"/Script/UMG.HorizontalBox", outer, L"Row");
    UObject* hero = text(outer, (selected ? "› " : "") + label, selected ? kGold : label_col, size, font);
    UObject* mark = diamond_mark ? diamond(outer, 10, value_col, "", nullptr, L"Mark") : nullptr;
    UObject* name = text(outer, value, value_col, size - 3, font);
    if (!hb || !hero || !name) return;
    if (UObject* s = add_child(hb, L"AddChildToHorizontalBox", hero)) { fill_slot(s); align(s, HLeft, VCenter); }
    if (mark) if (UObject* s = add_child(hb, L"AddChildToHorizontalBox", mark)) { align(s, HRight, VCenter); pad(s, 0, 0, 10, 0); }
    if (UObject* s = add_child(hb, L"AddChildToHorizontalBox", name)) align(s, HRight, VCenter);
    UObject* row = hb;
    if (selected) {
        if (UObject* hl = border(outer, kHighlight, 0, HFill, VFill, L"Sel")) {
            pad(hl, 8, 2, 8, 2);
            add_child(hl, L"SetContent", hb);
            row = hl;
        }
    }
    add_vb(vb, row, 4, 4);
    UObject* line = sizebox(outer, 0, 1);
    UObject* fill = border(outer, kLine, 0, HFill, VFill);
    if (line && fill) { add_child(line, L"SetContent", fill); add_vb(vb, line, 0, 0); }
}

inline UObject* call_obj(UObject* o, const wchar_t* fn)
{
    ue::Call c(o, fn);
    if (!c || !c.invoke()) return nullptr;
    return c.out_object(L"ReturnValue");
}
inline bool call_bool(UObject* o, const wchar_t* fn)
{
    ue::Call c(o, fn);
    return c && c.invoke() && c.out_bool(L"ReturnValue");
}
inline UObject* create_widget(UObject* cls, UObject* pc)
{
    ue::Call c(ue::find_object(L"/Script/UMG.Default__WidgetBlueprintLibrary"), L"Create");
    if (!c || !cls) return nullptr;
    c.set_object(L"WorldContextObject", pc).set_object(L"WidgetType", cls).set_object(L"OwningPlayer", pc);
    if (!c.invoke()) return nullptr;
    return c.out_object(L"ReturnValue");
}

inline bool visible(UObject* w)
{
    ue::Call c(w, L"IsVisible");
    return c && c.invoke() && c.out_bool(L"ReturnValue");
}

// --- Where a widget is on the screen ---

struct Vec { double x = 0, y = 0; };

// A widget's place on screen as the engine keeps it (FGeometry, copied as it is). Empty: not drawn yet.
inline std::vector<uint8_t> geometry(UObject* w)
{
    ue::Call c(w, L"GetCachedGeometry");
    if (!c || !c.invoke()) return {};
    const auto* p = static_cast<const uint8_t*>(c.param_ptr(L"ReturnValue"));
    return p ? std::vector<uint8_t>(p, p + c.param_size(L"ReturnValue")) : std::vector<uint8_t>{};
}

inline bool geometry_call(const wchar_t* fn, const std::vector<uint8_t>& geo, const wchar_t* param, Vec in, Vec& out)
{
    ue::Call c(ue::find_object(L"/Script/UMG.Default__SlateBlueprintLibrary"), fn);
    if (!c || geo.empty() || c.param_size(L"Geometry") != geo.size() || c.param_size(L"ReturnValue") != sizeof(Vec)) return false;
    c.set_raw(L"Geometry", geo.data());
    if (param) {
        void* d = c.param_ptr(param);
        if (!d || c.param_size(param) != sizeof(Vec)) return false;
        std::memcpy(d, &in, sizeof in);
    }
    if (!c.invoke()) return false;
    std::memcpy(&out, c.param_ptr(L"ReturnValue"), sizeof out);
    return true;
}

// Top left corner and size of "w" in the canvas's own units.
inline bool place_in(UObject* canvas, UObject* w, Vec& at, Vec& size)
{
    const auto gc = geometry(canvas), gw = geometry(w);
    Vec local, a, b, a2, b2;
    if (!geometry_call(L"GetLocalSize", gw, nullptr, {}, local) || local.x < 1 || local.y < 1) return false;
    if (!geometry_call(L"LocalToAbsolute", gw, L"LocalCoordinate", {0, 0}, a) || !geometry_call(L"LocalToAbsolute", gw, L"LocalCoordinate", local, b)) return false;
    if (!geometry_call(L"AbsoluteToLocal", gc, L"AbsoluteCoordinate", a, a2) || !geometry_call(L"AbsoluteToLocal", gc, L"AbsoluteCoordinate", b, b2)) return false;
    at = a2;
    size = {b2.x - a2.x, b2.y - a2.y};
    return size.x > 1 && size.y > 1;
}

} // namespace e33::widgets
