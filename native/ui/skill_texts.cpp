#include "skill_texts.hpp"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/Property/FStrProperty.hpp>

#include "../common/jsonlog.hpp"
#include "../common/skill_text.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../sync/balance.hpp"
#include "../sync/coop.hpp"
#include "ui.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::ui::skill_texts {

namespace {

using Bytes = std::vector<uint8_t>;

struct Entry { const char* key; const wchar_t* asset; };
constexpr Entry kSkills[] = {
    {"skill_lumiere_assault", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_Combo1.DA_Skill_Gustave_Combo1"},
    {"skill_overcharge", L"/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_UnleashCharge.DA_Skill_Gustave_UnleashCharge"},
    {"skill_immolation", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_Immolation.DA_Skill_Lune_Immolation"},
    {"skill_ice_lance", L"/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_IceGust.DA_Skill_Lune_IceGust"},
};
constexpr const wchar_t* kFields[] = {L"Description", L"ShortDescription"};

// One text of one skill: the game's own FText and ours, as raw bytes. Neither is ever released: each keeps the one reference it was made
// with, so writing the bytes back and forth is safe. (A few hundred bytes for each time the game loads the skill anew.)
struct Slot { Bytes game, ours; std::string shown; };
std::map<std::string, Slot> g_slots;

UObject* text_library() { return ue::find_object(L"/Script/Engine.Default__KismetTextLibrary"); }

std::string read(const Bytes& t)
{
    ue::Call c(text_library(), L"Conv_TextToString");
    if (!c || c.param_size(L"InText") != t.size()) return {};
    c.set_raw(L"InText", t.data());
    if (!c.invoke()) return {};
    const auto* s = static_cast<const FString*>(c.param_ptr(L"ReturnValue"));
    const wchar_t* w = s ? **s : nullptr;
    return w ? ue::to_utf8(w) : std::string();
}

Bytes make(const std::string& s)
{
    ue::Call c(text_library(), L"Conv_StringToText");
    if (!c) return {};
    const std::wstring w = ue::from_utf8(s);
    c.set_string(L"InString", w.c_str());
    if (!c.invoke()) return {};
    const auto* p = static_cast<const uint8_t*>(c.param_ptr(L"ReturnValue"));
    return p ? Bytes(p, p + c.param_size(L"ReturnValue")) : Bytes{};
}

void apply(UObject* skill, const Entry& e, const wchar_t* field, bool on)
{
    FProperty* prop = ue::prop(skill, field);
    if (!prop) return;
    const size_t n = static_cast<size_t>(prop->GetSize());
    auto* at = prop->ContainerPtrToValuePtr<uint8_t>(skill);
    const std::string name = std::string(e.key) + "." + ue::to_utf8(field);
    Slot& s = g_slots[name];
    const bool ours_in = s.ours.size() == n && std::memcmp(at, s.ours.data(), n) == 0;
    if (!ours_in) s.game.assign(at, at + n);   // first time, or the game loaded the skill again
    if (!on) {
        if (ours_in) {
            std::memcpy(at, s.game.data(), n);
            log().write("skill_text", JsonObj().add("text", name).add("on", false));
        }
        return;
    }
    const std::string game = read(s.game);   // in the game's language of the moment
    if (game.empty()) return;
    const std::string want = skill_text::with_effect(game, ui::text(std::string(e.key) + "_word"), ui::text(std::string(e.key) + "_join"), ui::text(std::string(e.key) + "_line"));
    if (ours_in && s.shown == want) return;
    const Bytes made = make(want);
    if (made.size() != n) return;
    s.ours = made;
    s.shown = want;
    std::memcpy(at, made.data(), n);
    log().write("skill_text", JsonObj().add("text", name).add("on", true).add("game", game).add("now", read(Bytes(at, at + n))));
}

} // namespace

void tick(double dt)
{
    static double now = 0, next = 0;
    now += dt;
    if (now < next) return;
    next = now + 0.5;
    const bool on = coop::active() && balance::skills_planned();
    if (!on && g_slots.empty()) return;
    for (const Entry& e : kSkills)
        if (UObject* skill = ue::find_object(e.asset))
            for (const wchar_t* field : kFields) apply(skill, e, field, on);
}

} // namespace e33::ui::skill_texts
