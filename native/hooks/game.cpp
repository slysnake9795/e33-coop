#include "game.hpp"

#include <map>
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define NOGDI
#include <Windows.h>

#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/Property/FEnumProperty.hpp>
#include <Unreal/Property/FMapProperty.hpp>
#include <Unreal/Core/Containers/Map.hpp>
#include <Unreal/UAssetRegistry.hpp>
#include <Unreal/UAssetRegistryHelpers.hpp>

#include "../common/prof.hpp"
#include "log.hpp"
#include "reflect.hpp"
#include "ue.hpp"

using namespace RC;
using namespace RC::Unreal;

namespace e33::game {

namespace {

UObject* g_gi = nullptr;
std::wstring g_last_encounter;
std::vector<std::wstring> g_last_party;

} // namespace

UObject* load_asset(const wchar_t* object_path)
{
    if (UObject* o = ue::find_object(object_path)) return o;
    auto* registry = static_cast<UAssetRegistry*>(UAssetRegistryHelpers::GetAssetRegistry().ObjectPointer);
    if (!registry) return nullptr;
    FAssetData data = registry->GetAssetByObjectPath(FName(object_path, FNAME_Add));
    if (!data.PackageName().GetComparisonIndex()) return nullptr;
    return UAssetRegistryHelpers::GetAsset(data);
}

namespace {

bool set_member_object(UStruct* st, void* base, const wchar_t* name, UObject* v)
{
    FProperty* p = ue::struct_member(st, name);
    if (!p) return false;
    *static_cast<UObject**>(p->ContainerPtrToValuePtr<void>(base)) = v;
    return true;
}

bool set_member_byte(UStruct* st, void* base, const wchar_t* name, uint8_t v)
{
    FProperty* p = ue::struct_member(st, name);
    if (!p) return false;
    *static_cast<uint8_t*>(p->ContainerPtrToValuePtr<void>(base)) = v;
    return true;
}

bool set_member_bool(UStruct* st, void* base, const wchar_t* name, bool v)
{
    auto* bp = CastField<FBoolProperty>(ue::struct_member(st, name));
    if (!bp) return false;
    bp->SetPropertyValueInContainer(base, v);
    return true;
}

bool set_member_fname(UStruct* st, void* base, const wchar_t* name, const wchar_t* v)
{
    FProperty* p = ue::struct_member(st, name);
    if (!p) return false;
    *static_cast<FName*>(p->ContainerPtrToValuePtr<void>(base)) = FName(v, FNAME_Add);
    return true;
}

// The names in a TArray<FS_jRPG_PartySlot>.
std::vector<std::string> slot_names(FArrayProperty* ap, void* base)
{
    std::vector<std::string> out;
    auto* inner = ap ? CastField<FStructProperty>(ap->GetInner()) : nullptr;
    FProperty* name = inner ? ue::struct_member(inner->GetStruct(), STR("CharacterHardcodedName")) : nullptr;
    if (!name) return out;
    auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(base));
    auto* data = static_cast<uint8_t*>(arr->GetData());
    for (int32 i = 0; i < arr->Num(); ++i)
        out.push_back(ue::to_utf8(static_cast<FName*>(name->ContainerPtrToValuePtr<void>(data + static_cast<size_t>(i) * inner->GetSize()))->ToString()));
    return out;
}

// Remplit un TArray<FS_jRPG_PartySlot> (membre OverrideParty des paramètres de combat).
bool set_party(UStruct* st, void* base, const std::vector<std::wstring>& party)
{
    auto* ap = CastField<FArrayProperty>(ue::struct_member(st, STR("OverrideParty")));
    if (!ap) return false;
    auto* inner = CastField<FStructProperty>(ap->GetInner());
    if (!inner) return false;
    UStruct* slot_struct = inner->GetStruct();
    const int32 elem = inner->GetSize();
    auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(base));
    if (party.empty()) return true;
    if (arr->Num() != 0) return false;   // objet neuf : le tableau doit être vide
    arr->AddZeroed(static_cast<int32>(party.size()), elem, static_cast<uint32>(alignof(uint64_t)));
    auto* data = static_cast<uint8_t*>(arr->GetData());
    for (size_t i = 0; i < party.size(); ++i) {
        void* slot = data + i * static_cast<size_t>(elem);
        if (!set_member_fname(slot_struct, slot, STR("CharacterHardcodedName"), party[i].c_str())) return false;
        set_member_byte(slot_struct, slot, STR("Formation"), 0);
    }
    return true;
}

// Position monde d'un acteur (K2_GetActorLocation ; FVector = 3 doubles en UE 5.4).
std::optional<std::array<double, 3>> actor_location(UObject* actor)
{
    ue::Call c(actor, STR("K2_GetActorLocation"));
    if (!c || !c.invoke()) return std::nullopt;
    const auto* v = static_cast<const double*>(c.param_ptr(STR("ReturnValue")));
    if (!v) return std::nullopt;
    return std::array<double, 3>{v[0], v[1], v[2]};
}

double hp_ratio(UObject* ch)
{
    UObject* st = stats(ch);
    const double hp = ue::get_double(st, STR("CurrentHP"));
    ue::Call c(st, STR("GetMaxHP"));
    double max = 0;
    if (c && c.invoke()) max = c.out_double(STR("MaxHP"), c.out_double(STR("ReturnValue"), 0));
    return max > 0 ? hp / max : hp;
}

std::vector<UObject*> by_spot(std::vector<UObject*> v)
{
    std::sort(v.begin(), v.end(), [](UObject* a, UObject* b) { return spot(a) < spot(b); });
    return v;
}

} // namespace

UObject* gi()
{
    if (!g_gi) g_gi = ue::first_of(STR("BP_jRPG_GI_Custom_C"));
    return g_gi;
}

UObject* controller()
{
    ue::Call c(gi(), STR("GetControllerWorld"));
    if (!c || !c.invoke()) return nullptr;
    return c.out_object(STR("ReturnValue"));
}

UObject* battle_manager() { return ue::get_object(controller(), STR("AC_jRPG_BattleManager")); }
UObject* save_manager() { return ue::get_object(gi(), STR("SaveManager")); }

UObject* main_menu() { return ue::first_of(STR("WBP_MM_MainMenu_C")); }
UObject* world_pawn() { return ue::first_of(STR("BP_jRPG_Character_World_C")); }

// Another number for each controller of the player, so for each level: what was found in the level before may be gone.
static int level_number()
{
    static UObject* last = nullptr;
    static uint64_t frame = UINT64_MAX;
    static int n = 0;
    if (frame == prof::frame()) return n;
    frame = prof::frame();
    if (UObject* c = controller(); c != last) { last = c; ++n; }
    return n;
}

UObject* input_subsystem()
{
    static UObject* sub = nullptr;
    static int level = -1;
    if (!sub || level != level_number()) {
        level = level_number();
        sub = ue::first_of(STR("EnhancedInputLocalPlayerSubsystem"));
    }
    return sub;
}

UObject* loaded_asset(const wchar_t* path)
{
    struct Known { UObject* o = nullptr; int level = -1; std::chrono::steady_clock::time_point next{}; };
    static std::map<std::wstring, Known> all;
    Known& k = all[path];
    const auto now = std::chrono::steady_clock::now();
    if (k.level == level_number() && (k.o || now < k.next)) return k.o;
    k.level = level_number();
    k.next = now + std::chrono::milliseconds(250);
    return k.o = ue::find_object(path);
}

bool map_change_in_progress()
{
    ue::Call c(gi(), STR("IsMapChangeInProgress"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("InProgress"));
}

bool in_battle()
{
    ue::Call c(controller(), STR("IsInBattle"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("ReturnValue"));
}

// Un héros mort quitte PlayerCharacters pour DeadPlayerCharacters (vu le 2026-10-19) : les deux listes.
std::vector<UObject*> players()
{
    UObject* bm = battle_manager();
    auto out = ue::get_object_array(bm, STR("PlayerCharacters"));
    for (UObject* d : ue::get_object_array(bm, STR("DeadPlayerCharacters")))
        if (d && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
    return out;
}
// Instances vivantes d'une classe ou de ses dérivées. Parcourt tous les objets : quelques fois par combat, jamais à chaque image.
std::vector<UObject*> instances_of(const wchar_t* base_class)
{
    std::vector<UObject*> out;
    ue::find_all_of(base_class, out);   // classes dérivées comprises
    return out;
}

std::vector<UObject*> enemies() { return ue::get_object_array(battle_manager(), STR("Enemies")); }
UObject* current_character() { return ue::get_object(battle_manager(), STR("CurrentCharacter")); }
UObject* stats(UObject* ch) { return ue::get_object(ch, STR("AC_jRPG_CharacterStats")); }
bool is_player(UObject* ch) { return ue::get_bool(ch, STR("IsPlayerControlledCharacter")); }

bool is_dead(UObject* ch)
{
    ue::Call c(ch, STR("GetIsDead"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("Dead"));
}

// Dead? n'est pas posé par toutes les morts (SetDead des stats : vu le 2026-10-19) ; 0 PV = mort pour le jeu.
double max_ap(UObject* ch)
{
    ue::Call c(stats(ch), STR("GetMaxAP"));
    if (!c || !c.invoke()) return 0;
    for (const wchar_t* out : {STR("MaxAP"), STR("ReturnValue")}) {   // décimal ou entier selon la fonction
        const auto size = c.param_size(out);
        if (size == 8) return c.out_double(out, 0);
        if (size == 4) return static_cast<double>(c.out_int(out, 0));
    }
    return 0;
}

double max_hp(UObject* ch)
{
    ue::Call c(stats(ch), STR("GetMaxHP"));
    return c && c.invoke() ? c.out_double(STR("MaxHP"), c.out_double(STR("ReturnValue"), 0)) : 0;
}
bool is_dead_fast(UObject* ch) { return ue::get_bool(ch, STR("Dead?")) || ue::get_double(stats(ch), STR("CurrentHP"), 1.0) <= 0.0; }
int spot(UObject* ch) { return ch ? static_cast<int>(ue::get_int(ch, STR("BattleSpotIndex"), -1)) : -1; }

UObject* find_unit(bool hero, int s)
{
    for (UObject* c : hero ? players() : enemies())
        if (spot(c) == s) return c;
    return nullptr;
}

std::string char_class(UObject* ch) { return ch ? ue::short_name(ch->GetClassPrivate()) : std::string("null"); }
std::string hardcoded_name(UObject* ch) { return ue::get_name_string(stats(ch), STR("CharacterHardcodedName")); }

bool load_save_slot(const std::wstring& slot, std::string& err)
{
    UObject* sm = save_manager();
    if (!sm) { err = "no save manager"; return false; }
    ue::set_bool(sm, STR("EnableAutoSave"), false);

    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call load(gps, STR("LoadGameFromSlot"));
    if (!load) { err = "LoadGameFromSlot not found"; return false; }
    load.set_string(STR("SlotName"), slot.c_str()).set_int(STR("UserIndex"), 0).invoke();
    UObject* sg = load.out_object(STR("ReturnValue"));
    if (!sg) { err = "save not found: " + ue::to_utf8(slot); return false; }

    ue::Call apply(sm, STR("LoadGameFromSaveFile"));
    if (!apply) { err = "LoadGameFromSaveFile not found"; return false; }
    apply.set_object(STR("SaveGame"), sg).set_string(STR("SlotName"), slot.c_str()).invoke();
    log().write("save_load_requested", JsonObj().add("slot", ue::to_utf8(slot)).add("save_class", ue::short_name(sg->GetClassPrivate())));
    return true;
}

bool start_new_game(bool no_autosave, std::string& err)
{
    UObject* sm = save_manager();
    if (!sm) { err = "no save manager"; return false; }
    // Client (et tests) : la partie locale n'est qu'un support pour l'intro, l'instantané de l'hôte la remplace ensuite.
    // Aucune sauvegarde ne doit atterrir dans les emplacements du joueur.
    if (no_autosave) ue::set_bool(sm, STR("EnableAutoSave"), false);
    ue::Call c(sm, STR("StartNewGame"));
    if (!c) { err = "StartNewGame not found"; return false; }
    c.set_bool(STR("FromMainMenu"), true).set_fname(STR("OverrideStartLevelDataID"), STR("None")).invoke();
    log().write("new_game_requested", JsonObj().add("no_autosave", no_autosave));
    return true;
}

bool trigger_battle(const std::wstring& encounter, const std::vector<std::wstring>& party, std::string& err, const std::string& global_id)
{
    UObject* ctrl = controller();
    if (!ctrl) { err = "no controller"; return false; }
    UObject* executor = ue::get_object(ctrl, STR("BP_GameActionExecutorComponent"));
    if (!executor) { err = "no game action executor"; return false; }

    UObject* dt = load_asset(STR("/Game/jRPGTemplate/Datatables/DT_jRPG_Encounters.DT_jRPG_Encounters"));
    auto* cls = static_cast<UClass*>(load_asset(STR("/Game/Gameplay/GameActionsSystem/TriggerBattle/BP_GameAction_TriggerBattle.BP_GameAction_TriggerBattle_C")));
    load_asset(STR("/Game/Gameplay/GameActionsSystem/TriggerBattle/BP_GameActionInstance_TriggerBattle.BP_GameActionInstance_TriggerBattle_C"));
    if (!dt || !cls) { err = "encounter table or trigger class not loaded"; return false; }

    std::vector<UObject*> maps;
    ue::find_all_of(STR("BP_BattleMap_C"), maps);
    if (maps.empty()) { err = "no BP_BattleMap_C in level"; return false; }
    // Arène la plus proche du personnage du joueur. (Avant : la première par nom, qui pouvait être ailleurs
    // dans le niveau, hors du décor chargé : caméra dans la roche, écran noir pendant les attaques ennemies.)
    std::sort(maps.begin(), maps.end(), [](UObject* a, UObject* b) { return a->GetName() < b->GetName(); });
    double best_d2 = -1;
    if (UObject* pawn = ue::first_of(STR("BP_jRPG_Character_World_C")); pawn) {
        if (auto p = actor_location(pawn)) {
            std::stable_sort(maps.begin(), maps.end(), [&](UObject* a, UObject* b) {
                auto la = actor_location(a), lb = actor_location(b);
                auto d2 = [&](const std::optional<std::array<double, 3>>& l) {
                    if (!l) return 1e300;
                    const double dx = (*l)[0] - (*p)[0], dy = (*l)[1] - (*p)[1], dz = (*l)[2] - (*p)[2];
                    return dx * dx + dy * dy + dz * dz;
                };
                return d2(la) < d2(lb);
            });
            if (auto lm = actor_location(maps.front())) {
                const double dx = (*lm)[0] - (*p)[0], dy = (*lm)[1] - (*p)[1], dz = (*lm)[2] - (*p)[2];
                best_d2 = dx * dx + dy * dy + dz * dz;
            }
        }
    }

    static std::atomic<int> seq{0};
    const std::wstring obj_name = L"E33Coop_Trigger_" + std::to_wstring(++seq);
    FStaticConstructObjectParameters params{cls, executor};
    params.Name = FName(obj_name.c_str(), FNAME_Add);
    UObject* action = UObjectGlobals::StaticConstructObject(params);
    if (!action) { err = "StaticConstructObject failed"; return false; }

    auto* sp = CastField<FStructProperty>(ue::prop(action, STR("Battle Start Params")));
    if (!sp) { err = "Battle Start Params not found"; return false; }
    UStruct* st = sp->GetStruct();
    void* base = sp->ContainerPtrToValuePtr<void>(action);

    auto* row_prop = CastField<FStructProperty>(ue::struct_member(st, STR("EncounterRow")));
    if (!row_prop) { err = "EncounterRow not found"; return false; }
    void* row = row_prop->ContainerPtrToValuePtr<void>(base);
    bool ok = set_member_object(row_prop->GetStruct(), row, STR("DataTable"), dt) &&
              set_member_fname(row_prop->GetStruct(), row, STR("RowName"), encounter.c_str()) &&
              set_member_fname(st, base, STR("EnemyGlobalID"), global_id.empty() || global_id == "None" ? STR("E33CoopTest") : ue::from_utf8(global_id).c_str()) &&
              set_member_byte(st, base, STR("EngagementType"), 0) &&
              set_member_object(st, base, STR("BattleMapBP"), maps.front()) &&
              set_member_byte(st, base, STR("TransitionType"), 0) &&
              set_member_bool(st, base, STR("PlayCameraIntro"), false) &&
              set_member_bool(st, base, STR("BackToExplorationOnLost"), true);
    if (!ok) { err = "could not fill Battle Start Params"; return false; }
    if (!party.empty() && !set_party(st, base, party)) { err = "could not fill OverrideParty"; return false; }

    ue::Call exec(executor, STR("ExecuteGameAction"));
    if (!exec) { err = "ExecuteGameAction not found"; return false; }
    exec.set_object(STR("GameAction"), action).invoke();
    g_last_encounter = encounter;
    g_last_party = party;
    std::string party_s;
    for (auto& p : party) party_s += (party_s.empty() ? "" : ",") + ue::to_utf8(p);
    log().write("battle_trigger", JsonObj().add("encounter", ue::to_utf8(encounter)).add("party", party_s).add("map", ue::short_name(maps.front()))
                                     .add("maps", static_cast<int64_t>(maps.size())).add("distance", best_d2 >= 0 ? std::sqrt(best_d2) : -1.0));
    return true;
}

const std::wstring& last_encounter() { return g_last_encounter; }
const std::vector<std::wstring>& last_party() { return g_last_party; }

namespace { int g_mod_calls = 0; }
ModCall::ModCall() { ++g_mod_calls; }
ModCall::~ModCall() { --g_mod_calls; }
int mod_call_depth() { return g_mod_calls; }

bool perform_action(int action_type, const std::wstring& secondary, const std::vector<UObject*>& targets, int combo_auto_success, std::string& err)
{
    ModCall mod;
    UObject* bm = battle_manager();
    if (!bm) { err = "no battle manager"; return false; }
    // Passer le tour / fuir : chemins de l'interface (pas de RequestActionExecution).
    if (action_type == ActSkip || action_type == ActFlee) {
        ue::Call c(bm, action_type == ActSkip ? STR("OnSelectSkip") : STR("OnSelectFlee"));
        if (!c) { err = "OnSelectSkip/OnSelectFlee not found"; return false; }
        c.invoke();
        return true;
    }
    if (combo_auto_success >= 0) ue::set_int(bm, STR("DEBUG_ComboAutoSuccessCount"), combo_auto_success);
    ue::Call sel(bm, STR("SelectAction"));
    if (!sel) { err = "SelectAction not found"; return false; }
    sel.set_int(STR("ActionType"), action_type).invoke();
    if (!secondary.empty()) {
        ue::Call sec(bm, STR("SelectSecondaryAction"));
        if (!sec) { err = "SelectSecondaryAction not found"; return false; }
        sec.set_fname(STR("SelectedSecondaryAction"), secondary.c_str()).invoke();
    }
    ue::Call req(bm, STR("RequestActionExecution"));
    if (!req) { err = "RequestActionExecution not found"; return false; }
    req.set_object_array(STR("TargetedCharacters"), targets).invoke();
    return true;
}

bool force_battle_end(int result, bool direct_flow, std::string& how)
{
    ModCall mod;
    const wchar_t* name = direct_flow ? STR("StartBattleEndFlow") : STR("ForceBattleEnd");
    how = direct_flow ? "StartBattleEndFlow" : "ForceBattleEnd";
    ue::Call c(battle_manager(), name);
    if (!c) { how += ": not found"; return false; }
    // Nom du paramètre connu pour StartBattleEndFlow ; ForceBattleEnd : seul paramètre (EBattleEndResult), nom pas dumpé.
    if (c.param_size(STR("BattleEndResult")) > 0) {
        c.set_int(STR("BattleEndResult"), result);
        how += "(BattleEndResult)";
    } else {
        const std::string p = c.set_first_int(result);
        if (p.empty()) { how += ": no parameter"; return false; }
        how += "(" + p + ")";
    }
    return c.invoke();
}

bool kill_unit(UObject* ch)
{
    ModCall mod;
    UObject* st = stats(ch);
    if (!st) return false;
    ue::set_double(st, STR("CurrentHP"), 0);
    ue::Call c(st, STR("SetDead"));
    return c && c.invoke();
}

namespace {

struct FnParam { FProperty* prop; std::wstring name; char kind; bool out; };   // kind : o objet, s struct, b booléen, ? autre

std::vector<FnParam> fn_params(UObject* o, const std::string& name)
{
    std::vector<FnParam> out;
    UFunction* f = o ? o->GetFunctionByNameInChain(ue::from_utf8(name).c_str()) : nullptr;
    if (!f) return out;
    for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated)) {
        if (!p->HasAnyPropertyFlags(EPropertyFlags::CPF_Parm)) continue;   // variables locales du Blueprint
        const char kind = CastField<FObjectProperty>(p) ? 'o' : CastField<FStructProperty>(p) ? 's' : CastField<FBoolProperty>(p) ? 'b' : '?';
        out.push_back({p, p->GetName(), kind, p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm)});
    }
    return out;
}

std::map<int, std::string> g_hero_names;   // emplacement -> HardcodedName, tenu à jour à chaque tour

bool hero_listed(int s)
{
    for (UObject* h : players()) if (spot(h) == s) return true;
    return false;
}

}

std::string function_signature(UObject* o, const std::string& name)
{
    std::string out = name + "(";
    bool first = true;
    for (const auto& p : fn_params(o, name)) {
        out += std::string(first ? "" : ", ") + (p.out ? "out " : "") + (p.kind == 'o' ? "object " : p.kind == 's' ? "struct " : p.kind == 'b' ? "bool " : "? ")
             + ue::to_utf8(p.name) + ":" + std::to_string(p.prop->GetSize());
        first = false;
    }
    return out + ")";
}

namespace {

// The value of an enumeration whose label in the game holds this text, -1 if none. labels: all of them, for the log.
int enum_value(FProperty* p, const char* wanted, std::string& labels, int most = 6)
{
    UObject* en = nullptr;
    if (auto* ep = CastField<FEnumProperty>(p)) { auto&& e = ep->GetEnum(); en = *reinterpret_cast<UObject* const*>(&e); }
    else if (auto* bp = CastField<FByteProperty>(p)) { auto&& e = bp->GetEnum(); en = *reinterpret_cast<UObject* const*>(&e); }
    int found = -1;
    for (int v = 0; en && v < most; ++v) {
        ue::Call l(ue::find_object(STR("/Script/Engine.Default__KismetNodeHelperLibrary")), STR("GetEnumeratorUserFriendlyName"));
        if (!l || !l.set_object(STR("Enum"), en).set_int(STR("EnumeratorValue"), v).invoke()) break;
        const auto* s = static_cast<const FString*>(l.param_ptr(STR("ReturnValue")));
        const wchar_t* t = s ? **s : nullptr;
        const std::string label = t ? ue::to_utf8(t) : std::string();
        if (label.empty() && most > 6) break;
        labels += (labels.empty() ? "" : ", ") + label;
        if (found < 0 && label.find(wanted) != std::string::npos) found = v;
    }
    return found;
}

// A TMap<byte, int32> with one entry, as the engine lays it out in memory (UE 5.4): TSet<TPair> = sparse array of elements (data, bits that
// say which are used, free list) and a hash table that needs one bucket here. The game only reads it.
struct OneEntryMap {
    struct Element { uint8_t key; uint8_t pad[3]; int32_t value; int32_t next_in_bucket; int32_t bucket; };
    Element* data; int32_t num, max;
    uint32_t bits[4]; void* more_bits; int32_t bit_num, bit_max;
    int32_t first_free, free_count;
    int32_t first_bucket, pad; void* more_buckets;
    int32_t bucket_count, pad2;
};
static_assert(sizeof(OneEntryMap) == 80 && sizeof(OneEntryMap::Element) == 16);

} // namespace

// AddChargesInstant(TMap<card, number> ChargesDelta, Reason), read in the game on 2026-12-29.
bool add_card(UObject* c, const std::string& card, std::string& info)
{
    ModCall mod;
    UFunction* f = c ? c->GetFunctionByNameInChain(STR("AddChargesInstant")) : nullptr;
    auto* mp = f ? CastField<FMapProperty>(f->FindProperty(FName(STR("ChargesDelta"), FNAME_Find))) : nullptr;
    FProperty* rp = f ? f->FindProperty(FName(STR("Reason"), FNAME_Find)) : nullptr;
    if (!mp || !rp) { info = "AddChargesInstant not as expected"; return false; }
    std::string kinds, reasons;
    const int kind = enum_value(mp->GetKeyProp(), card.c_str(), kinds), reason = enum_value(rp, "Skill", reasons);
    const FScriptMapLayout& layout = mp->GetMapLayout();
    info = "cards: " + kinds + "; reasons: " + reasons + "; sizes " + std::to_string(mp->GetSize()) + " " + std::to_string(mp->GetKeyProp()->GetSize()) + " "
         + std::to_string(mp->GetValueProp()->GetSize()) + " " + std::to_string(layout.ValueOffset) + "; card " + std::to_string(kind) + ", reason " + std::to_string(reason);
    if (kind < 0 || reason < 0 || mp->GetSize() != sizeof(OneEntryMap) || mp->GetKeyProp()->GetSize() != 1 || !CastField<FIntProperty>(mp->GetValueProp()) || layout.ValueOffset != 4) return false;
    static OneEntryMap::Element element;
    static OneEntryMap map;
    element = {static_cast<uint8_t>(kind), {}, 1, -1, 0};
    map = {&element, 1, 1, {1, 0, 0, 0}, nullptr, 1, 128, -1, 0, 0, 0, nullptr, 1, 0};
    ue::Call call(c, STR("AddChargesInstant"));
    void* at = call ? call.param_ptr(STR("ChargesDelta")) : nullptr;
    if (!at) return false;
    std::memcpy(at, &map, sizeof map);
    return call.set_int(STR("Reason"), reason).invoke();
}

// The game's own Burn arrives the same way: no attack (multiplier 0), only the fixed number.
bool fixed_damage(UObject* st, UObject* source, double amount, std::string& info)
{
    ModCall mod;
    ue::Call c(st, STR("ReceiveDamage"));
    FProperty* from = c ? c.param_property(STR("DamageSourceCharacter")) : nullptr;
    FProperty* reason = c ? c.param_property(STR("DamageReason")) : nullptr;
    if (!from || !reason || from->GetSize() != 16 || !c.param_property(STR("Straight Damage (ignores calculation)"))) { info = "ReceiveDamage not as expected"; return false; }
    // The game takes whatever can name the character behind the damage: the fighter, or its stats.
    UObject* by = nullptr;
    for (UObject* o : {source, stats(source)}) if (!by && o && o->GetFunctionByNameInChain(STR("GetDamageSourceCharacter"))) by = o;
    int why = -1;
    std::string labels;
    for (const char* name : {"Burn", "Status", "Buff"}) if (why < 0) { labels.clear(); why = enum_value(reason, name, labels, 40); }
    info = "reasons: " + labels + "; reason " + std::to_string(why) + "; source " + (by ? ue::to_utf8(by->GetName()) : "none");
    UObject* both[2] = {by, by};   // an interface made in Blueprint: the object, twice
    return c.set_double(STR("FinalDamageMultiplier"), 0).set_raw(STR("DamageSourceCharacter"), both).set_int(STR("AttackType"), 1)
            .set_double(STR("Straight Damage (ignores calculation)"), amount).set_int(STR("DamageReason"), std::max(why, 0)).invoke();
}

std::string param_text(UnrealScriptFunctionCallableContext& ctx, UFunction* fn, const wchar_t* name)
{
    FProperty* p = fn ? fn->FindProperty(FName(name, FNAME_Find)) : nullptr;
    void* at = ue::param_address(ctx, fn, name);
    if (!p || !at) return "";
    reflect::Leaves l;
    reflect::flatten(p, at, "", l);
    std::string out;
    for (const auto& [k, v] : l) out += (out.empty() ? "" : ", ") + k + "=" + v;
    return out;
}

// BM.KickCharacterFromBattle : le héros quitte le combat sans mourir ; son état est gardé dans BM.KickedCharacters.
bool kick_hero(UObject* hero, std::string& how)
{
    ModCall mod;
    UObject* bm = battle_manager();
    if (!bm || !hero) { how = "no battle or hero"; return false; }
    const int s = spot(hero);
    std::vector<std::string> names = function_names(bm, {"kickcharacterfrombattle"}, 8);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return a.size() < b.size(); });   // la fonction publique avant _Internal
    how = "no kick function";
    for (const auto& n : names) {
        const auto params = fn_params(bm, n);
        const auto target = std::find_if(params.begin(), params.end(), [](const FnParam& p) { return p.kind == 'o'; });
        if (target == params.end()) { how = "no object parameter: " + function_signature(bm, n); continue; }
        ue::Call c(bm, ue::from_utf8(n).c_str());
        if (!c) continue;
        const bool wants_stats = target->name.find(L"Stat") != std::wstring::npos;
        c.set_object(target->name.c_str(), wants_stats ? stats(hero) : hero).invoke();
        how = function_signature(bm, n);
        if (!hero_listed(s)) return true;
        how = "still in the battle after " + how;
    }
    return false;
}

void note_hero(int s, const std::string& name) { if (s >= 0 && !name.empty()) g_hero_names[s] = name; }

bool reintegrate_hero(int s, const std::string& cls, std::string& how)
{
    ModCall mod;
    UObject* bm = battle_manager();
    std::vector<std::pair<void*, void*>> kicked;
    FProperty *kp = nullptr, *vp = nullptr;
    if (!bm || !reflect::map_pairs(bm, STR("KickedCharacters"), kicked, &kp, &vp)) { how = "no KickedCharacters"; return false; }
    if (kicked.empty()) { how = "KickedCharacters is empty"; return false; }
    // État gardé du bon héros : son HardcodedName, noté quand il était encore là ; un seul expulsé : c'est lui.
    const auto known = g_hero_names.find(s);
    void* handle = kicked.size() == 1 ? kicked[0].first : nullptr;
    for (auto& [k, v] : kicked) {
        reflect::Leaves l;
        reflect::flatten(vp, v, "", l);
        std::string text;
        bool mine = false;
        for (auto& [path, value] : l) {
            if (text.size() < 1500) text += path + "=" + value + " ";
            if (known != g_hero_names.end() && path.find("HardcodedName") != std::string::npos && value == known->second) mine = true;
        }
        if (mine) handle = k;
        log().write("coop_kicked_state", JsonObj().add("spot", s).add("cls", cls).add("match", mine).add("state", text));
    }
    if (!handle) { how = "kicked hero not recognized"; return false; }
    const auto params = fn_params(bm, "ReintegrateCharacterToBattle");
    const auto id = std::find_if(params.begin(), params.end(), [](const FnParam& p) { return p.kind == 's' && p.prop->GetSize() == 16; });
    how = function_signature(bm, "ReintegrateCharacterToBattle");
    if (id == params.end()) { how = "no handle parameter: " + how; return false; }
    ue::Call c(bm, STR("ReintegrateCharacterToBattle"));
    if (!c) return false;
    c.set_raw(id->name.c_str(), handle).invoke();
    if (hero_listed(s)) return true;
    how = "still absent after " + how;
    return false;
}

bool skill_info(UObject* hero, const std::wstring& skill, int& targeting, int& ap_cost)
{
    ue::Call c(stats(hero), STR("FindEquippedSkillByID"));
    if (!c) return false;
    c.set_fname(STR("SkillID"), skill.c_str()).invoke();
    UObject* asset = c.out_object(STR("Skill"));
    if (!asset) return false;
    targeting = static_cast<int>(ue::get_int(asset, STR("TargetingType"), -1));
    ap_cost = static_cast<int>(ue::get_int(asset, STR("APCost"), 0));
    return true;
}

int battle_item_count(const std::wstring& item)
{
    ue::Call c(battle_manager(), STR("FindBattleItemCount"));
    if (!c) return -1;
    c.set_fname(STR("ItemHardcodedName"), item.c_str()).invoke();
    return static_cast<int>(c.out_int(STR("Quantity"), -1));
}

std::vector<UObject*> auto_targets(UObject* actor, int action_type, const std::wstring& secondary)
{
    std::vector<UObject*> alive_e, alive_h, dead_h;
    for (UObject* e : by_spot(enemies())) if (!is_dead_fast(e)) alive_e.push_back(e);
    for (UObject* h : by_spot(players())) (is_dead_fast(h) ? dead_h : alive_h).push_back(h);
    auto first_enemy = [&]() { return alive_e.empty() ? std::vector<UObject*>{} : std::vector<UObject*>{alive_e.front()}; };
    auto weakest_hero = [&]() {
        UObject* best = nullptr;
        double br = 1e300;
        for (UObject* h : alive_h) { const double r = hp_ratio(h); if (r < br) { br = r; best = h; } }
        return best ? std::vector<UObject*>{best} : std::vector<UObject*>{};
    };
    if (action_type == ActItem) {
        if (secondary.find(L"Revive") != std::wstring::npos) return dead_h.empty() ? std::vector<UObject*>{} : std::vector<UObject*>{dead_h.front()};
        if (secondary.find(L"Energy") != std::wstring::npos) return actor ? std::vector<UObject*>{actor} : std::vector<UObject*>{};
        return weakest_hero();
    }
    if (action_type == ActSkill) {
        int targeting = -1, cost = 0;
        skill_info(actor, secondary, targeting, cost);
        switch (targeting) {
        case 0: return actor ? std::vector<UObject*>{actor} : std::vector<UObject*>{};
        case 10: return alive_e;
        case 4: return weakest_hero();
        default: return first_enemy();
        }
    }
    return first_enemy();
}

std::string battle_inventory_json()
{
    std::string heroes = "[";
    for (UObject* h : by_spot(players())) {
        ue::Call c(battle_manager(), STR("GetEquippedCharacterSkills"));
        std::string skills = "[";
        if (c) {
            c.set_object(STR("Character"), h).invoke();
            for (UObject* sk : c.out_object_array(STR("EquippedSkills"))) {
                if (skills.size() > 1) skills += ",";
                skills += JsonObj().add("id", ue::get_name_string(sk, STR("NameID"))).add("ap", ue::get_int(sk, STR("APCost")))
                              .add("targeting", ue::get_int(sk, STR("TargetingType"), -1)).str();
            }
        }
        if (heroes.size() > 1) heroes += ",";
        heroes += JsonObj().add("name", hardcoded_name(h)).add("spot", spot(h)).add("class", char_class(h)).raw("skills", skills + "]").str();
    }
    std::string items = "{";
    for (const wchar_t* it : {L"Consumable_Health_Level2", L"Consumable_Energy_Level2", L"Consumable_Revive_Level2"}) {
        if (items.size() > 1) items += ",";
        items += "\"" + ue::to_utf8(it) + "\":" + std::to_string(battle_item_count(it));
    }
    return JsonObj().raw("heroes", heroes + "]").raw("items", items + "}").str();
}

// Attaque de groupe : dès la première parade réussie, le jeu lance le contre de tout le groupe et marque chaque héros
// IsPerformingCounterAttack ; CanDoDefensiveMove refuse alors toute défense, alors que les autres héros vont être testés dans
// la même image. En solo, un seul appui a déjà lancé toutes les parades. Une défense lancée au moment du coup (héros d'un
// autre joueur) arrive trop tard : refusée, donc des dégâts malgré une parade réussie chez son joueur (vu le 2026-12-29,
// tour 7). La marque est levée le temps du lancement, puis remise : le contre continue.
struct DefendDuringCounter {
    UObject* hero;
    bool countering;
    explicit DefendDuringCounter(UObject* h) : hero(h), countering(ue::get_bool(h, STR("IsPerformingCounterAttack")))
    {
        if (countering) ue::set_bool(hero, STR("IsPerformingCounterAttack"), false);
    }
    ~DefendDuringCounter() { if (countering) ue::set_bool(hero, STR("IsPerformingCounterAttack"), true); }
    DefendDuringCounter(const DefendDuringCounter&) = delete;
    DefendDuringCounter& operator=(const DefendDuringCounter&) = delete;
};

bool start_parry(UObject* character)
{
    DefendDuringCounter during(character);
    ue::Call c(character, STR("TryStartParry"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("Success"));
}

bool start_jump(UObject* character)
{
    if (ue::get_bool(character, STR("IsJumping"))) return true;
    DefendDuringCounter during(character);
    ue::Call c(character, STR("TryStartJump"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("Success"));
}

bool start_dodge(UObject* character)
{
    DefendDuringCounter during(character);
    ue::Call c(character, STR("TryStartDodge"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("Success"));
}

bool start_gradient_parry(UObject* character)
{
    DefendDuringCounter during(character);
    ue::Call c(character, STR("TryStartGradientParry"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("Success"));
}

void clear_defense_lock(UObject* character)
{
    ue::Call c(character, STR("ClearDefensiveMoveLock"));
    if (c) c.set_string(STR("Reason"), STR("E33Coop")).invoke();
}

bool in_immunity(UObject* character)
{
    ue::Call c(character, STR("IsInImmunityPhase"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("ReturnValue"));
}

double parry_immune_duration(UObject* character)
{
    ue::Call c(character, STR("GetParryImmuneDuration"));
    if (!c || !c.invoke()) return 0.15;
    return c.out_double(STR("ReturnValue"), 0.15);
}

void cancel_defense(UObject* character)
{
    const double start = ue::get_double(character, STR("DefensiveMoveImmunityStartTime"));
    ue::set_double(character, STR("DefensiveMoveImmunityEndTime"), start - 1.0);
}

UObject* damage_source_character(UObject* damage_builder)
{
    if (!damage_builder) return nullptr;
    ue::Call src(damage_builder, STR("GetDamageSource"));
    if (!src || !src.invoke()) return nullptr;
    UObject* source = src.out_object(STR("DamageSource"));   // TScriptInterface : l'objet est le premier membre
    ue::Call chr(source, STR("GetDamageSourceCharacter"));
    if (!chr || !chr.invoke()) return nullptr;
    return chr.out_object(STR("CharacterStats"));
}

bool incoming_attack_jumpable(UObject* damage_builder)
{
    return ue::get_bool(damage_source_character(damage_builder), STR("IsCurrentAttackJumpable"));
}

namespace {

struct Aside { UObject* stats; UObject* wrapper; int at; };
std::vector<Aside> g_aside;

FScriptArray* active_buffs(UObject* st) { return ue::value_ptr<FScriptArray>(ue::get_object(st, STR("BattleBuffComponent")), STR("ActiveBattleBuffs")); }

}

bool set_aside(UObject* st, UObject* wrapper)
{
    FScriptArray* arr = active_buffs(st);
    if (!arr) return false;
    auto** data = static_cast<UObject**>(arr->GetData());
    const int n = arr->Num(), at = static_cast<int>(std::find(data, data + n, wrapper) - data);
    if (at == n) return false;
    std::memmove(data + at, data + at + 1, static_cast<size_t>(n - at - 1) * sizeof(UObject*));
    *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(arr) + sizeof(void*)) = n - 1;   // the number of entries comes right after the pointer
    g_aside.push_back({st, wrapper, at});
    return true;
}

bool put_back(UObject* st, UObject* wrapper)
{
    const auto it = std::find_if(g_aside.begin(), g_aside.end(), [&](const Aside& a) { return a.stats == st && a.wrapper == wrapper; });
    if (it == g_aside.end()) return false;
    const int want = it->at;
    g_aside.erase(it);
    FScriptArray* arr = active_buffs(st);
    if (!arr) return false;
    const int n = arr->Num(), at = std::min(want, n);
    arr->AddZeroed(1, static_cast<int32>(sizeof(UObject*)), static_cast<uint32>(alignof(UObject*)));   // may move the list
    auto** data = static_cast<UObject**>(arr->GetData());
    std::memmove(data + at + 1, data + at, static_cast<size_t>(n - at) * sizeof(UObject*));
    data[at] = wrapper;
    return true;
}

std::vector<Buff> buffs(UObject* st)
{
    std::vector<Buff> out;
    UObject* comp = ue::get_object(st, STR("BattleBuffComponent"));
    std::vector<UObject*> all = ue::get_object_array(comp, STR("ActiveBattleBuffs"));
    for (const Aside& a : g_aside) if (a.stats == st) all.push_back(a.wrapper);
    for (UObject* w : all) {
        UObject* inst = ue::get_object(w, STR("BattleBuffInstance"));
        if (!inst) continue;
        Buff b;
        b.wrapper = w;
        b.instance = inst;
        b.cls = char_class(inst);
        b.stacks = static_cast<int>(ue::get_int(inst, STR("StackCount")));
        b.turns = static_cast<int>(ue::get_int(inst, STR("TurnDuration")));
        b.permanent = ue::get_bool(inst, STR("IsPermanent"));
        b.type = static_cast<int>(ue::get_int(inst, STR("Type")));
        out.push_back(std::move(b));
    }
    return out;
}

// Foretell has type 3 too, but it is no helper: Sciel's hits (and the allies', hero_skills.cpp) use it up for damage. Left out of the comparison, a
// difference between the PCs was never seen nor corrected (logs of 2026-12-29: applied, but in no StateSync).
bool is_helper_buff(const Buff& b) { return (b.type == 3 && b.cls != "BP_BattleBuff_Foretell_C") || b.cls.find("Aggregator") != std::string::npos; }

bool remove_buff(UObject* st, UObject* instance)
{
    ue::Call c(ue::get_object(st, STR("BattleBuffComponent")), STR("RemoveBuffInstance"));
    if (!c) return false;
    c.set_object(STR("BuffInstance"), instance).invoke();
    return true;
}

std::map<std::string, std::string> g_class_paths;   // classe de buff -> chemin complet (envoyé par l'hôte)

void note_class_path(const std::string& cls, const std::string& path) { if (g_class_paths.size() < 3000) g_class_paths[cls] = path; }

namespace {

// Notes the class path of every asset whose name starts with "prefix", from the first of these folders that has any.
int note_classes(std::initializer_list<const wchar_t*> dirs, const std::string& prefix, const char* event)
{
    int found = 0;
    UObject* registry = UAssetRegistryHelpers::GetAssetRegistry().ObjectPointer;
    auto* f = static_cast<UFunction*>(ue::find_object(STR("/Script/AssetRegistry.AssetRegistry:GetAssetsByPath")));
    int seen = 0;
    for (const wchar_t* dir : dirs) {
        ue::Call c(registry, f);
        if (!c) break;
        c.set_fname(STR("PackagePath"), dir).set_bool(STR("bRecursive"), true).set_bool(STR("bIncludeOnlyOnDiskAssets"), true);
        if (!c.invoke()) break;
        auto* ap = CastField<FArrayProperty>(c.param_property(STR("OutAssetData")));
        auto* sp = ap ? CastField<FStructProperty>(ap->GetInner()) : nullptr;
        auto* arr = ap ? static_cast<FScriptArray*>(c.param_ptr(STR("OutAssetData"))) : nullptr;
        FProperty* package = sp ? ue::struct_member(sp->GetStruct(), STR("PackageName")) : nullptr;
        FProperty* asset = sp ? ue::struct_member(sp->GetStruct(), STR("AssetName")) : nullptr;
        if (!arr || !package || !asset) break;
        auto* data = static_cast<uint8_t*>(arr->GetData());
        seen = arr->Num();
        for (int32 i = 0; i < arr->Num(); ++i) {
            uint8_t* item = data + static_cast<size_t>(i) * static_cast<size_t>(sp->GetSize());
            std::string name = ue::to_utf8(asset->ContainerPtrToValuePtr<FName>(item)->ToString());
            if (name.rfind(prefix, 0) != 0) continue;
            if (name.ends_with("_C")) name.resize(name.size() - 2);   // jeu empaqueté : l'asset peut être la classe elle-même
            const std::string path = ue::to_utf8(package->ContainerPtrToValuePtr<FName>(item)->ToString()) + "." + name + "_C";
            if (g_class_paths.emplace(name + "_C", path).second) ++found;
        }
        if (found) break;
    }
    log().write(event, JsonObj().add("registry", registry != nullptr).add("function", f != nullptr).add("assets", seen).add("found", found));
    return found;
}

} // namespace

int find_picto_classes()
{
    static int found = -1;
    if (found <= 0) found = note_classes({L"/Game/Gameplay", L"/Game"}, "BP_LU_", "coop_picto_classes");
    return found;
}

int find_status_classes()
{
    static int found = -1;
    if (found < 0) {
        found = note_classes({L"/Game/Gameplay/Buffs", L"/Game/Gameplay"}, "BP_BattleBuff_", "coop_status_classes");
        std::string names;
        for (const auto& [cls, path] : g_class_paths)
            if (cls.rfind("BP_BattleBuff_", 0) == 0) names += (names.empty() ? "" : " ") + cls.substr(14, cls.size() - 16);
        log().write("coop_status_names", JsonObj().add("names", names));
    }
    return found;
}

// Chargement d'une classe par son chemin (picto que ce joueur ne possède pas : jamais chargée ici, 2026-10-24) :
// KismetSystemLibrary MakeSoftClassPath -> Conv_SoftClassPathToSoftClassRef -> LoadClassAsset_Blocking.
UClass* load_class_path(const std::string& path)
{
    UObject* ksl = ue::find_object(STR("/Script/Engine.Default__KismetSystemLibrary"));
    ue::Call mk(ksl, STR("MakeSoftClassPath"));
    ue::Call cv(ksl, STR("Conv_SoftClassPathToSoftClassRef"));
    ue::Call ld(ksl, STR("LoadClassAsset_Blocking"));
    if (!mk || !cv || !ld) return nullptr;
    const std::wstring wp = ue::from_utf8(path);
    mk.set_string(STR("PathString"), wp.c_str());
    if (!mk.invoke() || mk.param_size(STR("ReturnValue")) != cv.param_size(STR("SoftClassPath"))) return nullptr;
    cv.set_raw(STR("SoftClassPath"), mk.param_ptr(STR("ReturnValue")));
    if (!cv.invoke() || cv.param_size(STR("ReturnValue")) != ld.param_size(STR("AssetClass"))) return nullptr;
    ld.set_raw(STR("AssetClass"), cv.param_ptr(STR("ReturnValue")));
    if (!ld.invoke()) return nullptr;
    return static_cast<UClass*>(ld.out_object(STR("ReturnValue")));
}

bool add_buff(UObject* st, const std::string& cls_name, int stacks, int turns, bool permanent, std::string& err, UObject* source, UObject** made, bool own_turns)
{
    // From a status of that kind that is about; else by its path, loading it if need be; a search through every object only when no path is known.
    UClass* cls = ue::class_of_instance(cls_name);
    const auto it = std::find_if(g_class_paths.begin(), g_class_paths.end(), [&](const auto& p) {   // the game isn't strict about capitals
        return std::equal(p.first.begin(), p.first.end(), cls_name.begin(), cls_name.end(), [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    });
    if (!cls && it != g_class_paths.end()) {
        UObject* known = ue::find_object(ue::from_utf8(it->second).c_str());
        if (known && known->GetClassPrivate() && known->GetClassPrivate()->GetName() == STR("BlueprintGeneratedClass")) cls = static_cast<UClass*>(known);
        else {
            cls = load_class_path(it->second);
            log().write("coop_buff_class_loaded", JsonObj().add("class", cls_name).add("path", it->second).add("ok", cls != nullptr));
        }
    }
    if (!cls) cls = ue::find_class_by_short_name(cls_name);
    if (!cls) { err = "buff class not loaded: " + cls_name; return false; }
    FStaticConstructObjectParameters params{cls, st};
    UObject* inst = UObjectGlobals::StaticConstructObject(params);
    if (!inst) { err = "StaticConstructObject failed"; return false; }
    ue::Call act(st, STR("ActivateBuff"));
    if (!act) { err = "ActivateBuff not found"; return false; }
    if (own_turns) ue::set_int(inst, STR("TurnDuration"), turns);
    ue::set_int(inst, STR("StackCount"), stacks);   // avant aussi : l'activation peut déjà compter les cumuls (brûlures)
    act.set_object(STR("BuffInstance"), inst).set_int(STR("StatusEffectProbability"), 4).set_object(STR("SourceCharacter"), source ? source : st).invoke();
    if (!act.out_bool(STR("Success"))) { err = "ActivateBuff refused"; return false; }
    if (!own_turns) ue::set_int(inst, STR("TurnDuration"), turns);
    ue::set_int(inst, STR("StackCount"), stacks);
    if (permanent) { ue::Call p(inst, STR("SetPermanent")); if (p) p.invoke(); }
    if (made) *made = inst;
    return true;
}

UObject* gradient_gauge() { return ue::get_object(battle_manager(), STR("GradientGaugeSystem")); }

namespace {

// Parcourt les champs entiers (bool, octet, énumération, int) et les tableaux de ces types des composants de
// mécanique propre d'un héros (BP_*Mechanic*Component, BP_StainHolderComponent). Champs propres à la classe BP
// seulement (pas ceux d'UActorComponent). visit(nom, adresse, taille, est_bool, bool_prop, conteneur).
template <class Visit>
void for_each_mech_field(UObject* hero, Visit visit)
{
    for (UObject* c : ue::get_object_array(hero, STR("BlueprintCreatedComponents"))) {
        if (!c) continue;
        const std::string cls = char_class(c);
        if (cls.find("Mechanic") == std::string::npos && cls.find("StainHolder") == std::string::npos) continue;
        for (FProperty* p : TFieldRange<FProperty>(c->GetClassPrivate(), EFieldIterationFlags::IncludeDeprecated)) {
            const std::string name = cls + "." + ue::to_utf8(p->GetName());
            if (auto* bp = CastField<FBoolProperty>(p)) { visit(name, nullptr, 0, bp, c); continue; }
            if (CastField<FIntProperty>(p) || CastField<FByteProperty>(p) || CastField<FEnumProperty>(p)) {
                visit(name, p->ContainerPtrToValuePtr<void>(c), p->GetSize(), nullptr, c);
                continue;
            }
            if (auto* ap = CastField<FArrayProperty>(p)) {
                FProperty* inner = ap->GetInner();
                if (!(CastField<FIntProperty>(inner) || CastField<FByteProperty>(inner) || CastField<FEnumProperty>(inner))) continue;
                auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(c));
                int32 n = arr->Num();
                visit(name + "#", &n, -4, nullptr, c);   // taille du tableau (lecture seule)
                auto* data = static_cast<uint8_t*>(arr->GetData());
                for (int32 i = 0; i < n; ++i) visit(name + "[" + std::to_string(i) + "]", data + static_cast<size_t>(i) * inner->GetSize(), inner->GetSize(), nullptr, c);
            }
        }
    }
}

int64_t read_int(const void* p, int size)
{
    switch (size) {
    case 1: return *static_cast<const uint8_t*>(p);
    case 2: return *static_cast<const int16_t*>(p);
    case 4: case -4: return *static_cast<const int32_t*>(p);
    case 8: return *static_cast<const int64_t*>(p);
    default: return 0;
    }
}

} // namespace

UObject* buff_source(UObject* inst)
{
    UObject* st = ue::get_object(inst, STR("SourceCharacterStats"));
    UObject* ch = st ? ue::component_owner(st) : nullptr;
    return ch && ue::is_a(ch, STR("BP_jRPG_Character_Battle_Base_C")) ? ch : nullptr;
}

bool set_buff_source(UObject* inst, UObject* st)
{
    auto** v = ue::value_ptr<UObject*>(inst, STR("SourceCharacterStats"));
    if (!v || !st) return false;
    *v = st;
    return true;
}

namespace {

// Champs propres aux classes d'un bonus, de la plus précise jusqu'à BP_BattleBuffInstance_C (exclue : cumuls, durée,
// source… suivis à part). Écartés : débogage, chronologies et horodatages (propres à chaque PC).
template <class Visit>
void for_each_buff_field(UObject* inst, Visit visit)
{
    int depth = 0;
    for (UStruct* st = inst ? inst->GetClassPrivate() : nullptr; st && depth < 8; st = st->GetSuperStruct(), ++depth) {
        const std::string cls = ue::short_name(st);
        if (cls == "BP_BattleBuffInstance_C" || cls == "Object") break;
        for (FProperty* p : TFieldRange<FProperty>(st, EFieldIterationFlags::IncludeDeprecated)) {
            const bool is_double = CastField<FDoubleProperty>(p) != nullptr;
            if (!is_double && !CastField<FBoolProperty>(p) && !CastField<FIntProperty>(p) && !CastField<FByteProperty>(p) && !CastField<FEnumProperty>(p)) continue;
            const std::string name = ue::to_utf8(p->GetName()) + (is_double ? "~" : "");
            if (name.size() > 120 || name.find("__") != std::string::npos || name.find("DEBUG") != std::string::npos || name.find("Time") != std::string::npos) continue;
            visit(name, p);
        }
    }
}

int64_t buff_value(UObject* o, FProperty* p)
{
    if (auto* bp = CastField<FBoolProperty>(p)) return bp->GetPropertyValueInContainer(o) ? 1 : 0;
    void* addr = p->ContainerPtrToValuePtr<void>(o);
    if (!CastField<FDoubleProperty>(p)) return read_int(addr, p->GetSize());
    const double v = *static_cast<double*>(addr);
    return std::isfinite(v) ? std::llround(std::clamp(v, -1e12, 1e12) * 1000.0) : 0;
}

// Objet par défaut de la classe : « /Game/X/BP_LU_Y.Default__BP_LU_Y_C ».
UObject* class_default(UObject* inst)
{
    std::string path = ue::full_name(inst->GetClassPrivate());
    if (const auto sp = path.find(' '); sp != std::string::npos) path.erase(0, sp + 1);
    const auto dot = path.rfind('.');
    if (dot == std::string::npos) return nullptr;
    path.insert(dot + 1, "Default__");
    UObject* o = ue::find_object(ue::from_utf8(path).c_str());
    return o && o->GetClassPrivate() == inst->GetClassPrivate() ? o : nullptr;
}

} // namespace

std::vector<std::pair<std::string, int64_t>> buff_fields(UObject* inst)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!inst) return out;
    UObject* def = class_default(inst);
    for_each_buff_field(inst, [&](const std::string& name, FProperty* p) {
        const int64_t v = buff_value(inst, p);
        if (v != (def ? buff_value(def, p) : 0)) out.emplace_back(name, v);
    });
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first == b.first; }), out.end());
    return out;
}

int set_buff_fields(UObject* inst, const std::vector<std::pair<std::string, int64_t>>& wanted, int& failed)
{
    if (!inst) { ++failed; return 0; }
    int fixed = 0;
    size_t seen = 0;
    UObject* def = class_default(inst);
    for_each_buff_field(inst, [&](const std::string& name, FProperty* p) {
        const auto it = std::find_if(wanted.begin(), wanted.end(), [&](const auto& w) { return w.first == name; });
        if (it != wanted.end()) ++seen;
        const int64_t want = it != wanted.end() ? it->second : def ? buff_value(def, p) : 0;
        if (buff_value(inst, p) == want) return;
        ++fixed;
        if (auto* bp = CastField<FBoolProperty>(p)) { bp->SetPropertyValueInContainer(inst, want != 0); return; }
        void* addr = p->ContainerPtrToValuePtr<void>(inst);
        if (CastField<FDoubleProperty>(p)) { *static_cast<double*>(addr) = static_cast<double>(want) / 1000.0; return; }
        switch (p->GetSize()) {
        case 1: *static_cast<uint8_t*>(addr) = static_cast<uint8_t>(want); break;
        case 4: *static_cast<int32_t*>(addr) = static_cast<int32_t>(want); break;
        default: --fixed; ++failed; break;
        }
    });
    if (seen < wanted.size()) failed += static_cast<int>(wanted.size() - seen);
    return fixed;
}

std::vector<std::pair<std::string, int64_t>> mechanic_fields(UObject* hero)
{
    std::vector<std::pair<std::string, int64_t>> out;
    for_each_mech_field(hero, [&](const std::string& name, void* addr, int size, FBoolProperty* bp, UObject* comp) {
        out.emplace_back(name, bp ? (bp->GetPropertyValueInContainer(comp) ? 1 : 0) : read_int(addr, size));
    });
    return out;
}

// Champs simples propres à la classe d'un ennemi (phase d'un boss, compteurs d'attaque…) : ceux de ses classes BP, de la
// plus précise jusqu'à la base commune des combattants (exclue). Décimaux multipliés par 1000, nom suivi de « ~ ».
std::vector<std::pair<std::string, int64_t>> enemy_fields(UObject* enemy)
{
    std::vector<std::pair<std::string, int64_t>> out;
    if (!enemy) return out;
    int depth = 0;
    for (UStruct* st = enemy->GetClassPrivate(); st && depth < 12; st = st->GetSuperStruct(), ++depth) {
        const std::string cls = ue::short_name(st);
        if (cls == "BP_jRPG_Character_Battle_Base_C" || cls == "Character" || cls == "Pawn" || cls == "Actor") break;
        for (FProperty* p : TFieldRange<FProperty>(st, EFieldIterationFlags::IncludeDeprecated)) {
            const std::string name = ue::to_utf8(p->GetName());
            if (auto* bp = CastField<FBoolProperty>(p)) out.emplace_back(name, bp->GetPropertyValueInContainer(enemy) ? 1 : 0);
            else if (CastField<FIntProperty>(p) || CastField<FByteProperty>(p) || CastField<FEnumProperty>(p))
                out.emplace_back(name, read_int(p->ContainerPtrToValuePtr<void>(enemy), p->GetSize()));
            else if (CastField<FDoubleProperty>(p)) {
                const double v = *static_cast<double*>(p->ContainerPtrToValuePtr<void>(enemy));
                if (std::isfinite(v)) out.emplace_back(name + "~", std::llround(std::clamp(v, -1e12, 1e12) * 1000.0));
            }
        }
    }
    return out;
}

// Champs d'enemy_fields partagés entre joueurs : entiers et booléens, sans doublon, triés par nom. Écartés : décimaux
// (réglages ou effets visuels), chronologies d'animation (« __ ») et champs purement visuels ou liés à la mort.
std::vector<std::pair<std::string, int64_t>> enemy_shared_fields(UObject* enemy)
{
    auto out = enemy_fields(enemy);
    std::erase_if(out, [](const auto& f) {
        for (const char* skip : {"~", "__", "Desaturat", "Desintegrate", "CurrentIdleState", "IsDying", "SkillSummon"})
            if (f.first.find(skip) != std::string::npos) return true;
        return f.first.size() > 120;
    });
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first == b.first; }), out.end());
    if (out.size() > 64) out.resize(64);   // limite du message (kMaxBuffs)
    return out;
}

// Écrit des champs entiers ou booléens propres à la classe d'un ennemi (noms d'enemy_fields, sans les décimaux).
// Renvoie le nombre de champs changés ; failed : noms introuvables ou de taille inattendue.
int set_enemy_fields(UObject* enemy, const std::vector<std::pair<std::string, int64_t>>& wanted, int& failed)
{
    int fixed = 0;
    for (const auto& [name, value] : wanted) {
        FProperty* p = enemy ? ue::prop(enemy, ue::from_utf8(name).c_str()) : nullptr;
        if (auto* bp = p ? CastField<FBoolProperty>(p) : nullptr) {
            if (bp->GetPropertyValueInContainer(enemy) != (value != 0)) { bp->SetPropertyValueInContainer(enemy, value != 0); ++fixed; }
            continue;
        }
        if (!p || !(CastField<FIntProperty>(p) || CastField<FByteProperty>(p) || CastField<FEnumProperty>(p))) { ++failed; continue; }
        void* addr = p->ContainerPtrToValuePtr<void>(enemy);
        if (read_int(addr, p->GetSize()) == value) continue;
        switch (p->GetSize()) {
        case 1: *static_cast<uint8_t*>(addr) = static_cast<uint8_t>(value); ++fixed; break;
        case 4: *static_cast<int32_t*>(addr) = static_cast<int32_t>(value); ++fixed; break;
        default: ++failed; break;
        }
    }
    return fixed;
}

int set_mechanic_fields(UObject* hero, const std::vector<std::pair<std::string, int64_t>>& wanted, int& failed)
{
    int fixed = 0;
    for_each_mech_field(hero, [&](const std::string& name, void* addr, int size, FBoolProperty* bp, UObject* comp) {
        auto it = std::find_if(wanted.begin(), wanted.end(), [&](const auto& w) { return w.first == name; });
        if (it == wanted.end()) return;
        const int64_t cur = bp ? (bp->GetPropertyValueInContainer(comp) ? 1 : 0) : read_int(addr, size);
        if (cur == it->second) return;
        if (bp) { bp->SetPropertyValueInContainer(comp, it->second != 0); ++fixed; return; }
        switch (size) {
        case 1: *static_cast<uint8_t*>(addr) = static_cast<uint8_t>(it->second); ++fixed; break;
        case 2: *static_cast<int16_t*>(addr) = static_cast<int16_t>(it->second); ++fixed; break;
        case 4: *static_cast<int32_t*>(addr) = static_cast<int32_t>(it->second); ++fixed; break;
        case 8: *static_cast<int64_t*>(addr) = it->second; ++fixed; break;
        default: ++failed; break;   // taille de tableau différente : non réparable champ par champ
        }
    });
    return fixed;
}

bool location(UObject* actor, double out[3])
{
    auto l = actor_location(actor);
    if (!l) return false;
    out[0] = (*l)[0]; out[1] = (*l)[1]; out[2] = (*l)[2];
    return true;
}

std::vector<BodyPoint> body_points(UObject* actor)
{
    std::vector<BodyPoint> out;
    if (!actor) return out;
    auto vec = [](ue::Call& c, const wchar_t* param) -> std::optional<std::array<double, 3>> {
        if (c.param_size(param) != 24) return std::nullopt;
        const auto* v = static_cast<const double*>(c.param_ptr(param));
        return std::array<double, 3>{v[0], v[1], v[2]};
    };
    static UObject* mesh_class = ue::find_object(STR("/Script/Engine.SkeletalMeshComponent"));
    ue::Call find(actor, STR("GetComponentByClass"));
    UObject* mesh = nullptr;
    if (find && mesh_class) { find.set_object(STR("ComponentClass"), mesh_class); if (find.invoke()) mesh = find.out_object(STR("ReturnValue")); }
    if (ue::Call num(mesh, STR("GetNumBones")); mesh && num && num.invoke()) {
        const int64_t n = std::min<int64_t>(num.out_int(STR("ReturnValue")), 400);
        // Un os par partie du corps, du plus sûr (masse centrale) au moins sûr.
        const std::array<std::string, 5> wanted{"pelvis", "hips", "spine", "chest", "head"};
        std::array<std::string, 5> found;
        for (int64_t i = 0; i < n; ++i) {
            ue::Call c(mesh, STR("GetBoneName"));
            if (!c) break;
            c.set_int(STR("BoneIndex"), i);
            if (!c.invoke() || c.param_size(STR("ReturnValue")) != sizeof(RC::Unreal::FName)) break;
            const std::string name = ue::to_utf8(static_cast<RC::Unreal::FName*>(c.param_ptr(STR("ReturnValue")))->ToString());
            std::string low = name;
            for (char& ch : low) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
            for (size_t w = 0; w < wanted.size(); ++w) if (found[w].empty() && low.find(wanted[w]) != std::string::npos) found[w] = name;
        }
        for (const auto& name : found) {
            if (name.empty()) continue;
            ue::Call c(mesh, STR("GetSocketLocation"));
            if (!c) break;
            c.set_fname(STR("InSocketName"), ue::from_utf8(name).c_str());
            if (!c.invoke()) continue;
            if (auto p = vec(c, STR("ReturnValue"))) out.push_back({name, *p});
        }
    }
    ue::Call b(actor, STR("GetActorBounds"));
    if (b) {
        b.set_bool(STR("bOnlyCollidingComponents"), true);
        if (b.invoke()) if (auto p = vec(b, STR("Origin")); p && ((*p)[0] != 0 || (*p)[1] != 0)) out.push_back({"bounds", *p});
    }
    return out;
}

// --- Exploration et session (phase 4) ---------------------------------------------------------

std::wstring saves_dir()
{
    const wchar_t* lad = _wgetenv(L"LOCALAPPDATA");
    return std::wstring(lad ? lad : L"") + L"\\Sandfall\\Saved\\SaveGames";
}

bool make_snapshot(const std::wstring& slot, std::vector<uint8_t>& bytes, std::string& err)
{
    UObject* sm = save_manager();
    if (!sm) { err = "no save manager"; return false; }
    ue::Call create(sm, STR("CreateSaveGameDataFromGameState"));
    if (!create || !create.invoke()) { err = "CreateSaveGameDataFromGameState failed"; return false; }
    UObject* data = create.out_object(STR("SaveGameData"));
    if (!data) { err = "no save game data"; return false; }
    auto* cls = static_cast<UClass*>(load_asset(STR("/Game/Gameplay/Save/SaveObjects/BP_SaveGameObject_V8.BP_SaveGameObject_V8_C")));
    if (!cls) { err = "BP_SaveGameObject_V8_C not loaded"; return false; }
    static std::atomic<int> seq{0};
    const std::wstring name = L"E33Coop_Snapshot_" + std::to_wstring(++seq);
    FStaticConstructObjectParameters params{cls, gi()};
    params.Name = FName(name.c_str(), FNAME_Add);
    UObject* obj = UObjectGlobals::StaticConstructObject(params);
    if (!obj) { err = "StaticConstructObject failed"; return false; }
    ue::Call conv(obj, STR("ConvertFromSaveGameData"));
    if (!conv) { err = "ConvertFromSaveGameData not found"; return false; }
    conv.set_object(STR("SaveGameData"), data).invoke();
    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call save(gps, STR("SaveGameToSlot"));
    if (!save) { err = "SaveGameToSlot not found"; return false; }
    save.set_object(STR("SaveGameObject"), obj).set_string(STR("SlotName"), slot.c_str()).set_int(STR("UserIndex"), 0).invoke();
    if (!save.out_bool(STR("ReturnValue"))) { err = "SaveGameToSlot returned false"; return false; }
    std::wstring rel = slot;
    std::replace(rel.begin(), rel.end(), L'/', L'\\');
    const std::filesystem::path file = std::filesystem::path(saves_dir()) / (rel + L".sav");
    std::ifstream f(file, std::ios::binary);
    if (!f) { err = "cannot read " + ue::to_utf8(file.wstring()); return false; }
    bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (bytes.size() < 4) { err = "snapshot too small"; return false; }
    return true;
}

UObject* explore_pawn()
{
    UObject* ctrl = controller();
    if (!ctrl) return nullptr;
    ue::Call c(ctrl, STR("K2_GetPawn"));
    if (!c || !c.invoke()) return nullptr;
    UObject* p = c.out_object(STR("ReturnValue"));
    return p && ue::is_a(p, STR("BP_jRPG_Character_World_C")) ? p : nullptr;
}

std::string current_level()
{
    UObject* p = explore_pawn();
    if (!p) return {};
    // "/Game/Levels/WorldMap/Camps/Level_Camp_Main.Level_Camp_Main:PersistentLevel.BP_..." -> "Level_Camp_Main"
    const std::string full = ue::full_name(p);
    const auto colon = full.find(":PersistentLevel");
    if (colon == std::string::npos) return {};
    const auto dot = full.rfind('.', colon);
    return dot == std::string::npos ? std::string() : full.substr(dot + 1, colon - dot - 1);
}

bool pawn_state(UObject* pawn, PawnState& out)
{
    auto l = actor_location(pawn);
    if (!l) return false;
    out.pos[0] = (*l)[0]; out.pos[1] = (*l)[1]; out.pos[2] = (*l)[2];
    ue::Call r(pawn, STR("K2_GetActorRotation"));
    if (r && r.invoke())
        if (const auto* rot = static_cast<const double*>(r.param_ptr(STR("ReturnValue")))) out.yaw = rot[1];   // FRotator : Pitch, Yaw, Roll
    ue::Call v(pawn, STR("GetVelocity"));
    if (v && v.invoke())
        if (const auto* vel = static_cast<const double*>(v.param_ptr(STR("ReturnValue")))) { out.vel[0] = vel[0]; out.vel[1] = vel[1]; out.vel[2] = vel[2]; }
    return true;
}

bool move_pawn(UObject* pawn, double dir_x, double dir_y, double scale)
{
    ue::Call c(pawn, STR("AddMovementInput"));
    if (!c) return false;
    if (auto* d = static_cast<double*>(c.param_ptr(STR("WorldDirection")))) { d[0] = dir_x; d[1] = dir_y; d[2] = 0; }
    if (auto* s = static_cast<float*>(c.param_ptr(STR("ScaleValue")))) *s = static_cast<float>(scale);
    c.set_bool(STR("bForce"), true);
    return c.invoke();
}

bool teleport_pawn(UObject* pawn, const double pos[3], double yaw, bool jump)
{
    ue::Call c(pawn, STR("K2_SetActorLocationAndRotation"));
    if (!c) return false;
    if (auto* d = static_cast<double*>(c.param_ptr(STR("NewLocation")))) { d[0] = pos[0]; d[1] = pos[1]; d[2] = pos[2]; }
    if (auto* r = static_cast<double*>(c.param_ptr(STR("NewRotation")))) { r[0] = 0; r[1] = yaw; r[2] = 0; }
    c.set_bool(STR("bSweep"), false).set_bool(STR("bTeleport"), jump);
    return c.invoke();
}

int pawn_gait(UObject* pawn, bool desired)
{
    ue::Call c(pawn, desired ? STR("GetDesiredGait") : STR("GetGait"));
    if (!c || !c.invoke()) return -1;
    return static_cast<int>(c.out_int(STR("ReturnValue"), -1));
}

bool pawn_sprint_action(UObject* pawn, bool on)
{
    ue::Call c(pawn, STR("SprintAction"));
    if (!c) return false;
    c.set_bool(STR("bValue"), on);
    return c.invoke();
}

bool set_pawn_desired_gait(UObject* pawn, int gait)
{
    ue::Call c(pawn, STR("SetDesiredGait"));
    if (!c) return false;
    c.set_int(STR("NewGait"), gait);
    return c.invoke();
}

bool pawn_gait_speeds(UObject* pawn, GaitSpeeds& out)
{
    // UALSCharacterMovementComponent::CurrentMovementSettings (FALSMovementSettings : WalkSpeed, RunSpeed, SprintSpeed
    // en tête, dump ALSV4_CPP).
    UObject* cmc = pawn ? ue::get_object(pawn, STR("CharacterMovement")) : nullptr;
    const auto* st = ue::value_ptr<float>(cmc, STR("CurrentMovementSettings"));
    if (!st) return false;
    out.walk = st[0]; out.run = st[1]; out.sprint = st[2];
    return out.run > 0 && out.sprint >= out.run && out.sprint < 5000;
}

float* pawn_max_walk_speed(UObject* pawn)
{
    UObject* cmc = pawn ? ue::get_object(pawn, STR("CharacterMovement")) : nullptr;
    return ue::value_ptr<float>(cmc, STR("MaxWalkSpeed"));
}

bool set_pawn_sprint_speed(UObject* pawn, float speed)
{
    // Vitesse de sprint des réglages ALS du pion (MaxWalkSpeed écrite directement est ignorée : mesuré le 2026-10-23,
    // le pion restait à 720 avec MaxWalkSpeed à 365 ou 864). bRequestMovementSettingsChange : l'ALS recalcule
    // MaxWalkSpeed depuis ces réglages à la fin du mouvement de l'image.
    UObject* cmc = pawn ? ue::get_object(pawn, STR("CharacterMovement")) : nullptr;
    auto* st = ue::value_ptr<float>(cmc, STR("CurrentMovementSettings"));
    if (!st) return false;
    st[2] = speed;
    if (!ue::set_bool(cmc, STR("bRequestMovementSettingsChange"), true)) ue::set_int(cmc, STR("bRequestMovementSettingsChange"), 1);
    return true;
}

bool move_info(UObject* pawn, MoveInfo& out)
{
    if (!pawn) return false;
    out.cls = ue::short_name(pawn->GetClassPrivate());
    // ACharacter::CharacterMovement -> MovementMode (TEnumAsByte<EMovementMode>), CustomMovementMode (Engine, dump)
    if (UObject* cmc = ue::get_object(pawn, STR("CharacterMovement"))) {
        out.move = static_cast<int>(ue::get_int(cmc, STR("MovementMode"), -1));
        out.custom = static_cast<int>(ue::get_int(cmc, STR("CustomMovementMode"), 0));
    }
    // BP_jRPG_Character_World_C has that variable (dump), but the hero of the world map is another class, BP_jRPG_Character_WorldMap_pawn_C, where it
    // reads false (build 110 test, 2026-12-30).
    out.world_map = ue::get_bool(pawn, STR("bIsWorldMapPawn")) || out.cls.find("WorldMap") != std::string::npos;
    out.mount = ue::get_bool(gi(), STR("IsMountInUse"));           // BP_jRPG_GI_Custom_C, sauvegardé aussi (dump)
    ue::Call parent(pawn, STR("GetAttachParentActor"));
    out.attached = parent && parent.invoke() && parent.out_object(STR("ReturnValue")) != nullptr;
    return true;
}

bool set_movement_mode(UObject* pawn, int mode, int custom)
{
    UObject* cmc = ue::get_object(pawn, STR("CharacterMovement"));
    ue::Call c(cmc, STR("SetMovementMode"));
    if (!c) return false;
    c.set_int(STR("NewMovementMode"), mode).set_int(STR("NewCustomMode"), custom);
    return c.invoke();
}

bool set_pawn_visible(UObject* pawn, bool visible)
{
    ue::Call h(pawn, STR("SetActorHiddenInGame"));
    ue::Call col(pawn, STR("SetActorEnableCollision"));
    if (!h || !col) return false;
    h.set_bool(STR("bNewHidden"), !visible).invoke();
    col.set_bool(STR("bNewActorEnableCollision"), visible).invoke();
    return true;
}

std::vector<std::string> function_names(UObject* o, const std::vector<std::string>& needles, size_t max)
{
    std::vector<std::string> out;
    if (!o || !o->GetClassPrivate()) return out;
    auto lower = [](std::string s) { for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); return s; };
    for (UFunction* f : TFieldRange<UFunction>(o->GetClassPrivate(), EFieldIterationFlags::IncludeSuper)) {
        if (!f) continue;
        const std::string n = ue::to_utf8(f->GetName());
        const std::string ln = lower(n);
        for (const auto& k : needles)
            if (ln.find(k) != std::string::npos) { out.push_back(n); break; }
        if (out.size() >= max) break;
    }
    return out;
}

bool map_destination(std::string& level, std::string& spawn_tag)
{
    UObject* g = gi();
    if (!g) return false;
    level = ue::get_name_string(g, STR("LevelDestinationAssetName"));
    auto* tag = ue::value_ptr<FName>(g, STR("SpawnPointTag"));   // FGameplayTag : TagName en tête
    spawn_tag = tag ? ue::to_utf8(tag->ToString()) : std::string();
    return !level.empty() && level != "None";
}

bool jump_learned()
{
    UObject* lib = ue::find_object(STR("/Game/Gameplay/GlobalVariables/BP_GlobalVariablesFunctionLibrary.Default__BP_GlobalVariablesFunctionLibrary_C"));
    UObject* ctx = explore_pawn();
    if (!ctx) ctx = controller();
    ue::Call c(lib, STR("HasUnlockedJump"));
    if (!c || !ctx) return true;
    c.set_object(STR("__WorldContext"), ctx);
    return !c.invoke() || c.out_bool(STR("ReturnValue"), true);
}

bool change_map(const std::wstring& level, const std::wstring& spawn_tag)
{
    UObject* lib = ue::find_object(STR("/Game/jRPGTemplate/Blueprints/Basics/FL_jRPG_CustomFunctionLibrary.Default__FL_jRPG_CustomFunctionLibrary_C"));
    UObject* ctx = explore_pawn();
    if (!ctx) ctx = controller();
    ue::Call c(lib, STR("ChangeMapByAssetName"));
    if (!c || !ctx) return false;
    c.set_fname(STR("LevelAssetName"), level.c_str())
        .set_fname(STR("SpawnPointTag"), spawn_tag.empty() ? STR("None") : spawn_tag.c_str())
        .set_object(STR("__WorldContext"), ctx);
    return c.invoke();
}

std::vector<UObject*> actor_instances(const std::wstring& cls)
{
    std::vector<UObject*> all, out;
    ue::find_all_of(cls.c_str(), all);
    for (UObject* o : all)
        if (ue::in_use(o) && ue::to_utf8(o->GetName()).rfind("Default__", 0) != 0) out.push_back(o);   // objet par défaut de la classe ; ni ceux que le jeu a retirés du monde (D61)
    return out;
}

UObject* own_arena(const std::string& encounter, std::string& all)
{
    auto lower = [](std::string t) { for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return t; };
    std::vector<std::string> words(1);
    for (char c : lower(encounter)) {
        if (c >= 'a' && c <= 'z') words.back() += c;
        else if (!words.back().empty()) words.emplace_back();
    }
    std::erase_if(words, [](const std::string& w) { return w.size() < 4 || w == "boss" || w == "alpha" || w == "battle" || w == "quest"; });   // short ones: the area
    std::vector<UObject*> maps;
    ue::find_all_of(STR("BP_BattleMap_C"), maps);   // with the arenas made for one boss, whose classes come from this one
    UObject* found = nullptr;
    for (UObject* m : maps) {
        const std::string name = ue::short_name(m->GetClassPrivate()) + ":" + ue::short_name(m);
        if (name.find(":Default__") != std::string::npos) continue;
        all += (all.empty() ? "" : ",") + name;
        for (const auto& w : words) if (!found && lower(name).find(w) != std::string::npos) found = m;
    }
    return found;
}

std::vector<TeleportPoint> teleport_points()
{
    std::vector<TeleportPoint> out;
    for (UObject* o : actor_instances(STR("BP_jRPG_MapTeleportPoint_C"))) {
        TeleportPoint t;
        t.actor = o;
        t.name = ue::short_name(o);
        // LevelDestination : FDataTableRowHandle { DataTable, RowName }
        if (auto* sp = CastField<FStructProperty>(ue::prop(o, STR("LevelDestination")))) {
            void* base = sp->ContainerPtrToValuePtr<void>(o);
            if (FProperty* rn = ue::struct_member(sp->GetStruct(), L"RowName"))
                t.row = ue::to_utf8(static_cast<FName*>(rn->ContainerPtrToValuePtr<void>(base))->ToString());
        }
        if (auto* tag = ue::value_ptr<FName>(o, STR("DestinationSpawnPointTag"))) t.spawn = ue::to_utf8(tag->ToString());
        t.world_map = ue::get_bool(o, STR("IsInWorldMapLevel"));
        location(o, t.pos);
        for (int i = 0; i < 3; ++i) t.box[i] = t.pos[i];
        if (UObject* box = ue::get_object(o, STR("TeleportBox"))) {
            ue::Call c(box, STR("K2_GetComponentLocation"));
            if (c && c.invoke())
                if (const auto* v = static_cast<const double*>(c.param_ptr(STR("ReturnValue")))) { t.box[0] = v[0]; t.box[1] = v[1]; t.box[2] = v[2]; }
        }
        out.push_back(std::move(t));
    }
    return out;
}

int set_teleport_points_active(bool on)
{
    int n = 0;
    for (UObject* o : actor_instances(STR("BP_jRPG_MapTeleportPoint_C"))) {
        UObject* box = ue::get_object(o, STR("TeleportBox"));
        ue::Call c(box, STR("SetGenerateOverlapEvents"));
        if (!c) continue;
        c.set_bool(STR("bInGenerateOverlapEvents"), on);
        if (c.invoke()) ++n;
    }
    return n;
}

bool interact(UObject* target, bool instant)
{
    UObject* pawn = explore_pawn();
    ue::Call c(target, STR("OnInteractionRequested"));
    if (!c || !pawn) return false;
    c.set_object(STR("InteractingWorldCharacter"), pawn).set_bool(STR("Instant"), instant);
    return c.invoke();
}

UObject* dialogue_system() { return ue::get_object(controller(), STR("BP_DialogueSystemComponent")); }

bool in_dialogue()
{
    ue::Call c(dialogue_system(), STR("IsInDialogue"));
    if (!c || !c.invoke()) return false;
    return c.out_bool(STR("ReturnValue"));
}

bool next_dialogue_line()
{
    ue::Call c(dialogue_system(), STR("OnNextClicked"));   // its parameter, the button that was clicked, stays empty
    return c && c.invoke();
}

bool choose_dialogue(int index)
{
    ue::Call c(dialogue_system(), STR("OnChoiceMade"));
    if (!c) return false;
    c.set_int(STR("ChoiceIndex"), index);
    return c.invoke();
}

std::vector<std::string> picked_heroes(UnrealScriptFunctionCallableContext& ctx, UFunction* fn)
{
    std::vector<std::string> out;
    auto* ap = fn ? CastField<FArrayProperty>(fn->FindProperty(FName(STR("CharacterDatas"), FNAME_Find))) : nullptr;
    if (!ap || !CastField<FObjectProperty>(ap->GetInner())) return out;
    auto* arr = static_cast<FScriptArray*>(ap->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) ? ue::out_param_address(ctx, fn, STR("CharacterDatas"))
                                                                                                : ue::param_address(ctx, fn, STR("CharacterDatas")));
    if (!arr) return out;
    auto** data = static_cast<UObject**>(arr->GetData());
    for (int32 i = 0; i < arr->Num() && i < 8; ++i)
        if (auto* id = data[i] ? ue::value_ptr<FName>(data[i], STR("HardcodedNameID")) : nullptr) out.push_back(ue::to_utf8(id->ToString()));
    return out;
}

bool pick_heroes(const std::vector<std::string>& heroes)
{
    std::vector<UObject*> data;
    for (auto& h : heroes) if (UObject* d = character_data(h)) data.push_back(d);
    ue::Call c(dialogue_system(), STR("OnCharacterSelectionDone"));
    if (!c || data.empty() || data.size() != heroes.size()) return false;
    return c.set_object_array(STR("CharacterDatas"), data).invoke();
}

bool cancel_hero_pick()
{
    ue::Call c(dialogue_system(), STR("OnCharacterSelectionCanceled"));
    return c && c.invoke();
}

bool set_hero_pick_enabled(bool on)
{
    UObject* win = ue::get_object(dialogue_system(), STR("CharacterSelectorWindow"));
    if (!win) return false;
    for (const wchar_t* b : {STR("ConfirmButton"), STR("CancelButton")}) {
        ue::Call c(ue::get_object(win, b), STR("SetIsInteractionEnabled"));
        if (c) c.set_bool(STR("bInIsInteractionEnabled"), on).invoke();
    }
    ue::Call c(win, STR("SetIsEnabled"));
    return c && c.set_bool(STR("bInIsEnabled"), on).invoke();
}

bool playing_cinematic() { return ue::get_bool(ue::get_object(controller(), STR("BP_CinematicSystem")), STR("IsPlayingCinematic")); }

namespace {

void read_battle_params(UStruct* st, void* base, std::string& encounter, std::string& enemy_global_id)
{
    if (auto* row = CastField<FStructProperty>(ue::struct_member(st, STR("EncounterRow")))) {
        void* rb = row->ContainerPtrToValuePtr<void>(base);
        if (FProperty* rn = ue::struct_member(row->GetStruct(), STR("RowName")))
            encounter = ue::to_utf8(static_cast<FName*>(rn->ContainerPtrToValuePtr<void>(rb))->ToString());
    }
    if (FProperty* id = ue::struct_member(st, STR("EnemyGlobalID")))
        enemy_global_id = ue::to_utf8(static_cast<FName*>(id->ContainerPtrToValuePtr<void>(base))->ToString());
}

// The parameter of StartBattleNEW: by value (locals) or by reference.
void* start_params_address(UnrealScriptFunctionCallableContext& ctx, UFunction* fn, UStruct*& st)
{
    auto* sp = fn ? CastField<FStructProperty>(fn->FindProperty(FName(STR("BattleStartParams"), FNAME_Find))) : nullptr;
    if (!sp) return nullptr;
    st = sp->GetStruct();
    return sp->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) ? ue::out_param_address(ctx, fn, STR("BattleStartParams")) : ue::param_address(ctx, fn, STR("BattleStartParams"));
}

} // namespace

std::vector<std::string> battle_party()
{
    UObject* bm = battle_manager();
    auto* sp = CastField<FStructProperty>(ue::prop(bm, STR("CurrentBattleStartParams")));
    if (!sp) return {};
    return slot_names(CastField<FArrayProperty>(ue::struct_member(sp->GetStruct(), STR("OverrideParty"))), sp->ContainerPtrToValuePtr<void>(bm));
}

bool start_params(UnrealScriptFunctionCallableContext& ctx, UFunction* fn, std::string& encounter, std::string& enemy_global_id, std::vector<std::string>& heroes)
{
    UStruct* st = nullptr;
    void* base = start_params_address(ctx, fn, st);
    if (!base) return false;
    read_battle_params(st, base, encounter, enemy_global_id);
    heroes = slot_names(CastField<FArrayProperty>(ue::struct_member(st, STR("OverrideParty"))), base);
    return true;
}

bool start_params_add_hero(UnrealScriptFunctionCallableContext& ctx, UFunction* fn, const std::string& hero)
{
    UStruct* st = nullptr;
    void* base = start_params_address(ctx, fn, st);
    auto* ap = base ? CastField<FArrayProperty>(ue::struct_member(st, STR("OverrideParty"))) : nullptr;
    auto* inner = ap ? CastField<FStructProperty>(ap->GetInner()) : nullptr;
    if (!inner || !ue::struct_member(inner->GetStruct(), STR("CharacterHardcodedName"))) return false;
    auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(base));
    const int32 at = arr->Num();
    arr->AddZeroed(1, inner->GetSize(), static_cast<uint32>(alignof(uint64_t)));
    void* slot = static_cast<uint8_t*>(arr->GetData()) + static_cast<size_t>(at) * inner->GetSize();
    return set_member_fname(inner->GetStruct(), slot, STR("CharacterHardcodedName"), ue::from_utf8(hero).c_str());
}

bool battle_params(std::string& encounter, std::string& enemy_global_id, int& engage)
{
    UObject* bm = battle_manager();
    auto* sp = CastField<FStructProperty>(ue::prop(bm, STR("CurrentBattleStartParams")));
    if (!sp) return false;
    UStruct* st = sp->GetStruct();
    void* base = sp->ContainerPtrToValuePtr<void>(bm);
    read_battle_params(st, base, encounter, enemy_global_id);
    if (FProperty* e = ue::struct_member(st, STR("EngagementType"))) engage = *static_cast<uint8_t*>(e->ContainerPtrToValuePtr<void>(base));
    return !encounter.empty() && encounter != "None";
}

// Ennemis rendus passifs par le mod (nom court), pour les rendre au jeu quand ce joueur redevient meneur.
static std::vector<std::string> g_passive_capsules, g_passive_detection;

// Who stands in which area, for the rules by enemy name (plates, Wards): a Chromatic of a later area's files can stand in Act 1. Each fight once per area.
static void note_world_enemy(UObject* enemy, const std::string& level)
{
    auto* sp = CastField<FStructProperty>(ue::prop(enemy, STR("SelectedEncounter")));
    FProperty* rn = sp ? ue::struct_member(sp->GetStruct(), STR("RowName")) : nullptr;
    if (!rn) return;
    const std::string encounter = ue::to_utf8(static_cast<FName*>(rn->ContainerPtrToValuePtr<void>(sp->ContainerPtrToValuePtr<void>(enemy)))->ToString());
    static std::set<std::string> seen;
    if (encounter.empty() || encounter == "None" || !seen.insert(level + "/" + encounter).second) return;
    JsonObj o;
    o.add("level", level).add("encounter", encounter).add("class", ue::short_name(enemy->GetClassPrivate()));
    if (auto l = actor_location(enemy)) o.add("x", (*l)[0]).add("y", (*l)[1]);
    log().write("area_enemy", o);
}

int passive_world_enemies()
{
    const std::string level = current_level();
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_jRPG_Enemy_World_Base_Seamless_C"), all);
    int n = 0;
    auto remember = [](std::vector<std::string>& v, const std::string& name) {
        if (std::find(v.begin(), v.end(), name) == v.end()) v.push_back(name);
    };
    for (UObject* e : all) {
        if (!e || e->GetName().rfind(STR("Default__"), 0) == 0) continue;
        note_world_enemy(e, level);
        const std::string name = ue::short_name(e);
        // Pas de combat au contact : la capsule de rencontre ne génère plus de chevauchements (le jeu peut la remettre :
        // appelé régulièrement). StartBattle appelé directement (par le mod) marche toujours.
        if (UObject* cap = ue::get_object(e, STR("EncounterCapsuleRange"))) {
            ue::Call c(cap, STR("SetGenerateOverlapEvents"));
            if (c) { c.set_bool(STR("bInGenerateOverlapEvents"), false).invoke(); ++n; remember(g_passive_capsules, name); }
        }
        // Pas de poursuite ni de détection du pion (verrou posé une seule fois : tant que la détection reste coupée).
        // Sauf les Pétanks : ils fuient le joueur qui les voit ; sans détection, ils restaient immobiles chez le suiveur
        // (vu le 2026-10-25 au Sanctuaire ancien). Leur capsule reste coupée : pas de combat au contact ici.
        if (name.find("Petank") != std::string::npos) continue;
        if (ue::get_bool(e, STR("EnableDetection"))) {
            ue::set_bool(e, STR("EnableDetection"), false);
            ue::Call lock(e, STR("AddAggroLock"));
            if (lock) lock.set_fname(STR("LockName"), STR("E33Coop")).invoke();
            remember(g_passive_detection, name);
        }
    }
    return n;
}

int restore_world_enemies()
{
    if (g_passive_capsules.empty() && g_passive_detection.empty()) return 0;
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_jRPG_Enemy_World_Base_Seamless_C"), all);
    auto has = [](const std::vector<std::string>& v, const std::string& name) { return std::find(v.begin(), v.end(), name) != v.end(); };
    int n = 0;
    for (UObject* e : all) {
        if (!e || e->GetName().rfind(STR("Default__"), 0) == 0) continue;
        const std::string name = ue::short_name(e);
        bool touched = false;
        if (has(g_passive_capsules, name))
            if (UObject* cap = ue::get_object(e, STR("EncounterCapsuleRange"))) {
                ue::Call c(cap, STR("SetGenerateOverlapEvents"));
                if (c) { c.set_bool(STR("bInGenerateOverlapEvents"), true).invoke(); touched = true; }
            }
        if (has(g_passive_detection, name)) {
            ue::Call unlock(e, STR("RemoveAggroLock"));
            if (unlock) unlock.set_fname(STR("LockName"), STR("E33Coop")).invoke();
            ue::set_bool(e, STR("EnableDetection"), true);
            touched = true;
        }
        if (touched) ++n;
    }
    g_passive_capsules.clear();
    g_passive_detection.clear();
    return n;
}

UObject* find_world_enemy(const std::string& name)
{
    std::vector<UObject*> all;
    ue::find_all_of(STR("BP_jRPG_Enemy_World_Base_Seamless_C"), all);
    if (!name.empty()) {
        for (UObject* e : all) if (ue::short_name(e) == name) return e;
        return nullptr;
    }
    UObject* pawn = explore_pawn();
    auto p = pawn ? actor_location(pawn) : std::nullopt;
    if (!p) return nullptr;
    UObject* best = nullptr;
    double bd = 1e300;
    for (UObject* e : all) {
        auto l = actor_location(e);
        if (!l) continue;
        const double dx = (*l)[0] - (*p)[0], dy = (*l)[1] - (*p)[1];
        if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = e; }
    }
    return best;
}

bool start_world_battle(UObject* enemy, const std::wstring& encounter, int engage, std::string& err)
{
    if (!enemy) { err = "no world enemy"; return false; }
    if (!encounter.empty()) {
        auto* sp = CastField<FStructProperty>(ue::prop(enemy, STR("SelectedEncounter")));
        if (!sp) { err = "SelectedEncounter not found"; return false; }
        FProperty* rn = ue::struct_member(sp->GetStruct(), STR("RowName"));
        if (!rn) { err = "RowName not found"; return false; }
        *static_cast<FName*>(rn->ContainerPtrToValuePtr<void>(sp->ContainerPtrToValuePtr<void>(enemy))) = FName(encounter.c_str(), FNAME_Add);
    }
    ue::Call c(enemy, STR("StartBattle"));
    if (!c) { err = "StartBattle not found"; return false; }
    c.set_int(STR("EngagementType"), engage);
    return c.invoke();
}

bool set_game_paused(bool paused)
{
    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call c(gps, STR("SetGamePaused"));
    if (!c || !controller()) return false;
    c.set_object(STR("WorldContextObject"), controller()).set_bool(STR("bPaused"), paused);
    return c.invoke();
}

bool pause_menu_visible() { return ue::get_bool(controller(), STR("IsPauseMenuVisible")); }

UObject* defeat_screen()
{
    UObject* bm = battle_manager();
    return bm ? ue::get_object(bm, STR("GameOverScreenWidget")) : nullptr;
}

UObject* defeat_modal(UObject* screen, bool* visible, UObject* skip)
{
    if (visible) *visible = false;
    if (!screen) return nullptr;
    UObject* hidden = nullptr;
    std::vector<UObject*> all;
    ue::find_all_of(STR("WBP_ModalPopup_C"), all);
    for (UObject* m : all) {
        if (!m || m == skip || ue::get_object(m, STR("ParentActivatableWidget")) != screen || !ue::get_bool(m, STR("bIsActive"))) continue;
        // ESlateVisibility : 1 réduite (Collapsed), 2 masquée (Hidden)
        const int64_t v = ue::get_int(m, STR("Visibility"), 0);
        const bool vis = v != 1 && v != 2;
        if (vis) { if (visible) *visible = true; return m; }
        if (!hidden) hidden = m;
    }
    return hidden;
}

bool is_game_paused()
{
    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call c(gps, STR("IsGamePaused"));
    if (!c || !controller()) return false;
    c.set_object(STR("WorldContextObject"), controller());
    if (!c.invoke()) return false;
    return c.out_bool(STR("ReturnValue"));
}

// FQualifiedFrameTime: frame (int32), part of a frame (float), frames per second (int32 / int32)
static double frame_time(UObject* player, const wchar_t* fn)
{
    ue::Call at(player, fn);
    if (!at || at.param_size(STR("ReturnValue")) != 16 || !at.invoke()) return kNoTime;
    const auto* v = static_cast<const int32_t*>(at.param_ptr(STR("ReturnValue")));
    return v && v[2] > 0 ? static_cast<double>(v[0]) * v[3] / v[2] : kNoTime;
}

double sequence_start(UObject* player) { return frame_time(player, STR("GetStartTime")); }

std::map<UObject*, double> playing_sequences()
{
    std::map<UObject*, double> out;
    for (UObject* p : actor_instances(STR("LevelSequencePlayer"))) {
        ue::Call on(p, STR("IsPlaying"));
        if (!on || !on.invoke() || !on.out_bool(STR("ReturnValue"))) continue;
        out[p] = frame_time(p, STR("GetCurrentTime"));
    }
    return out;
}

std::string sequence_of(UObject* player) { UObject* q = ue::get_object(player, STR("Sequence")); return q ? ue::full_name(q) : ""; }

double film_time(UObject* media)
{
    ue::Call c(media, STR("GetTime"));   // FTimespan: an int64 in steps of 0.1 microseconds
    if (!c || c.param_size(STR("ReturnValue")) != 8 || !c.invoke()) return -1;
    const auto* v = static_cast<const int64_t*>(c.param_ptr(STR("ReturnValue")));
    return v ? static_cast<double>(*v) / 1e7 : -1;
}

UObject* tutorial_card()
{
    std::vector<UObject*> all;
    ue::find_all_of(STR("WBP_TutorialCard_C"), all);
    for (UObject* w : all) {
        ue::Call c(w, STR("IsActivated"));
        if (c && c.invoke() && c.out_bool(STR("ReturnValue"))) return w;
    }
    return nullptr;
}

static HWND own_window()
{
    HWND win = nullptr;
    EnumWindows([](HWND h, LPARAM out) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 63);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || std::wstring(cls) != L"UnrealWindow") return TRUE;
        *reinterpret_cast<HWND*>(out) = h;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&win));
    return win;
}

// One press of a key or mouse button by its name in the game ("Q", "SpaceBar", "RightMouseButton"). false: unknown here (a gamepad's).
static bool press_key(const std::string& name)
{
    HWND win = own_window();
    if (!win) return false;
    UINT down = WM_KEYDOWN, up = WM_KEYUP;
    WPARAM vk = 0, held = 0;
    static const std::map<std::string, WPARAM> named{
        {"SpaceBar", VK_SPACE}, {"LeftShift", VK_SHIFT}, {"LeftControl", VK_CONTROL}, {"Tab", VK_TAB}, {"Enter", VK_RETURN}, {"Zero", '0'}, {"One", '1'}, {"Two", '2'},
        {"Three", '3'}, {"Four", '4'}, {"Five", '5'}, {"Six", '6'}, {"Seven", '7'}, {"Eight", '8'}, {"Nine", '9'}, {"Up", VK_UP}, {"Down", VK_DOWN}, {"Left", VK_LEFT}, {"Right", VK_RIGHT}};
    if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z') vk = static_cast<WPARAM>(name[0]);
    else if (const auto it = named.find(name); it != named.end()) vk = it->second;
    else if (name == "LeftMouseButton") { down = WM_LBUTTONDOWN; up = WM_LBUTTONUP; held = MK_LBUTTON; }
    else if (name == "RightMouseButton") { down = WM_RBUTTONDOWN; up = WM_RBUTTONUP; held = MK_RBUTTON; }
    else if (name == "MiddleMouseButton") { down = WM_MBUTTONDOWN; up = WM_MBUTTONUP; held = MK_MBUTTON; }
    else if (name == "ThumbMouseButton" || name == "ThumbMouseButton2") {
        const WPARAM which = static_cast<WPARAM>(name == "ThumbMouseButton" ? XBUTTON1 : XBUTTON2) << 16;
        down = WM_XBUTTONDOWN; up = WM_XBUTTONUP; vk = which; held = which | (name == "ThumbMouseButton" ? MK_XBUTTON1 : MK_XBUTTON2);
    } else return false;
    LPARAM lp = 0, lp_up = 0;
    if (down == WM_KEYDOWN) {
        lp = 1 | (static_cast<LPARAM>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC)) << 16);
        lp_up = lp | (static_cast<LPARAM>(3) << 30);
    } else {
        RECT rc{};
        GetClientRect(win, &rc);
        lp = lp_up = MAKELPARAM(rc.right / 2, rc.bottom / 2);
    }
    if (!PostMessageW(win, down, held ? held : vk, lp)) return false;
    std::thread([=] { Sleep(100); PostMessageW(win, up, vk, lp_up); }).detach();   // held for some frames, like a finger
    return true;
}

// The keys that an action of the game is on right now, also after the player changed them.
static std::vector<std::string> keys_of(const wchar_t* action_path)
{
    std::vector<std::string> out;
    UObject* action = loaded_asset(action_path);
    ue::Call c(input_subsystem(), STR("QueryKeysMappedToAction"));
    if (!action || !c) return out;
    if (!c.set_object(STR("Action"), action).invoke()) return out;
    auto* ap = CastField<FArrayProperty>(c.param_property(STR("ReturnValue")));
    auto* inner = ap ? CastField<FStructProperty>(ap->GetInner()) : nullptr;
    FProperty* name = inner ? ue::struct_member(inner->GetStruct(), STR("KeyName")) : nullptr;
    auto* arr = static_cast<FScriptArray*>(c.param_ptr(STR("ReturnValue")));
    if (!name || !arr) return out;
    auto* data = static_cast<uint8_t*>(arr->GetData());
    for (int32 i = 0; data && i < arr->Num(); ++i)
        out.push_back(ue::to_utf8(static_cast<FName*>(name->ContainerPtrToValuePtr<void>(data + static_cast<size_t>(i) * inner->GetSize()))->ToString()));
    return out;
}

// Most cards close with Space, but the ones that teach a move only with the key of that move, in the middle of the enemy's hit (test of build 180).
std::string close_card_key(int attempt)
{
    static const std::array<const wchar_t*, 5> moves{L"Dodge", L"Parry", L"Jump", L"JumpCounter", L"GradientCounter"};
    std::vector<std::string> keys{"SpaceBar"};
    for (const wchar_t* m : moves) {
        const std::wstring a = std::wstring(L"IA_Battle_Defense_") + m;
        for (const auto& k : keys_of((L"/Game/Gameplay/Inputs/InputMappingProfiles/Battle/InputActions/" + a + L"." + a).c_str()))
            if (k.rfind("Gamepad", 0) != 0 && std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
    }
    if (keys.size() == 1) keys.insert(keys.end(), {"Q", "E"});   // the game didn't tell: its own default keys for dodge and parry
    const std::string& k = keys[static_cast<size_t>(std::max(attempt, 1) - 1) % keys.size()];
    return press_key(k) ? k : k + " (not sent)";
}

bool press_space() { return press_key("SpaceBar"); }

double world_seconds()
{
    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call c(gps, STR("GetTimeSeconds"));
    if (!c || !controller()) return -1;
    c.set_object(STR("WorldContextObject"), controller());
    return c.invoke() ? c.out_double(STR("ReturnValue"), -1) : -1;
}

bool back_to_title()
{
    ue::Call c(controller(), STR("BackToTitleMenu"));
    return c && c.invoke();
}

bool run_zone_action(const std::string& name_part, std::string& err)
{
    std::vector<UObject*> zones;
    ue::find_all_of(STR("BP_GameActionTriggerZone_C"), zones);
    UObject* zone = nullptr;
    for (UObject* z : zones) if (ue::short_name(z).find(name_part) != std::string::npos) { zone = z; break; }
    if (!zone) { err = "zone not found: " + name_part; return false; }
    auto* wp = CastField<FStructProperty>(ue::prop(zone, STR("GameActionOnOverlap")));
    if (!wp) { err = "GameActionOnOverlap not found"; return false; }
    void* w = wp->ContainerPtrToValuePtr<void>(zone);
    UObject* action = nullptr;
    for (const wchar_t* m : {STR("GameActionReference"), STR("GameActionInline")})
        if (FProperty* p = ue::struct_member(wp->GetStruct(), m))
            if (!action) action = *static_cast<UObject**>(p->ContainerPtrToValuePtr<void>(w));
    if (!action) { err = "zone has no overlap action"; return false; }
    UObject* executor = ue::get_object(controller(), STR("BP_GameActionExecutorComponent"));
    ue::Call c(executor, STR("ExecuteGameAction"));
    if (!c) { err = "ExecuteGameAction not found"; return false; }
    c.set_object(STR("GameAction"), action).invoke();
    log().write("zone_action", JsonObj().add("zone", ue::short_name(zone)).add("action", ue::full_name(action)));
    return true;
}

namespace {
// Classes of a game action and of the actions inside it (sequences, conditions).
void action_classes(UObject* a, int depth, std::set<UObject*>& seen, std::string& out);
void action_values(FProperty* p, void* v, int depth, std::set<UObject*>& seen, std::string& out)
{
    if (auto* op = CastField<FObjectProperty>(p)) {
        if (UObject* o = *static_cast<UObject**>(v); o && ue::short_name(o->GetClassPrivate()).find("GameAction") != std::string::npos) action_classes(o, depth + 1, seen, out);
    } else if (auto* sp = CastField<FStructProperty>(p)) {
        for (const wchar_t* m : {STR("GameActionReference"), STR("GameActionInline")})
            if (FProperty* q = ue::struct_member(sp->GetStruct(), m)) action_values(q, q->ContainerPtrToValuePtr<void>(v), depth, seen, out);
    } else if (auto* ap = CastField<FArrayProperty>(p)) {
        struct Raw { uint8_t* data; int32_t num, max; };
        const auto* arr = static_cast<const Raw*>(v);
        const int size = ap->GetInner()->GetSize();
        for (int i = 0; arr->data && i < arr->num && i < 40; ++i) action_values(ap->GetInner(), arr->data + static_cast<size_t>(i) * size, depth, seen, out);
    }
}
void action_classes(UObject* a, int depth, std::set<UObject*>& seen, std::string& out)
{
    if (!a || depth > 5 || !seen.insert(a).second || out.size() > 600) return;
    out += (out.empty() ? "" : " ") + ue::short_name(a->GetClassPrivate()) + ":" + ue::short_name(a);
    for (FProperty* p : TFieldRange<FProperty>(a->GetClassPrivate(), EFieldIterationFlags::IncludeSuper))
        if (p) action_values(p, p->ContainerPtrToValuePtr<void>(a), depth, seen, out);
}
} // namespace

std::vector<ActionZone> action_zones()
{
    std::vector<ActionZone> out;
    for (UObject* o : actor_instances(STR("BP_GameActionTriggerZone_C"))) {
        auto* wp = CastField<FStructProperty>(ue::prop(o, STR("GameActionOnOverlap")));
        if (!wp) continue;
        ActionZone z;
        z.actor = o;
        z.name = ue::short_name(o);
        z.done = ue::get_bool(o, STR("IsBehaviorDone"));
        std::set<UObject*> seen;
        action_values(wp, wp->ContainerPtrToValuePtr<void>(o), 0, seen, z.actions);
        if (z.actions.empty()) continue;
        location(o, z.pos);
        ue::Call b(o, STR("GetActorBounds"));
        if (b && b.set_bool(STR("bOnlyCollidingComponents"), false).invoke()) {
            const auto* at = static_cast<const double*>(b.param_ptr(STR("Origin")));
            const auto* ext = static_cast<const double*>(b.param_ptr(STR("BoxExtent")));
            if (at && ext) { std::copy(at, at + 3, z.pos); std::copy(ext, ext + 3, z.half); }
        }
        out.push_back(z);
    }
    return out;
}

bool skip_cinematic()
{
    // Comme le joueur : cinématique mise en pause (ses commandes s'affichent), puis « Passer ». Sans la pause,
    // SkipCinematic est ignoré (vu le 2026-10-23, scène de Sophie : 50 appels sans effet ; pause puis passage : fin en 1 s).
    UObject* cs = ue::get_object(controller(), STR("BP_CinematicSystem"));
    if (!ue::get_bool(cs, STR("CinematicPaused"))) { ue::Call p(cs, STR("PauseCinematic")); if (p) p.invoke(); }
    ue::Call c(cs, STR("SkipCinematic"));
    return c && c.invoke();
}

// --- Builds des personnages (phase 5, D13) ----------------------------------------------------

std::vector<std::string> character_names()
{
    std::vector<std::string> out;
    std::vector<std::pair<void*, void*>> pairs;
    if (!reflect::map_pairs(gi(), STR("CharactersCollection"), pairs, nullptr, nullptr)) return out;
    for (auto& [k, v] : pairs) out.push_back(ue::to_utf8(static_cast<FName*>(k)->ToString()));
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> party_names()
{
    std::vector<std::string> out;
    auto* ap = CastField<FArrayProperty>(ue::prop(gi(), STR("CurrentParty")));
    if (!ap) return out;
    auto* inner = CastField<FStructProperty>(ap->GetInner());
    auto* arr = ap->ContainerPtrToValuePtr<FScriptArray>(gi());
    if (!inner || !arr) return out;
    FProperty* name = ue::struct_member(inner->GetStruct(), STR("CharacterHardcodedName"));
    auto* data = static_cast<uint8_t*>(arr->GetData());
    for (int32 i = 0; i < arr->Num() && name; ++i)
        out.push_back(ue::to_utf8(static_cast<FName*>(name->ContainerPtrToValuePtr<void>(data + static_cast<size_t>(i) * inner->GetSize()))->ToString()));
    return out;
}

bool set_party_names(const std::vector<std::string>& names, std::string& err)
{
    UObject* mgr = ue::get_object(controller(), STR("AC_jRPG_CharactersManager"));
    if (!mgr) { err = "no characters manager"; return false; }
    ue::Call c(mgr, STR("SetParty"));
    if (!c) { err = "SetParty not found"; return false; }
    std::vector<std::wstring> wide;
    for (auto& n : names) wide.push_back(ue::from_utf8(n));
    c.set_fname_array(STR("InputPin"), wide).invoke();
    return true;
}

UObject* character_data(const std::string& wanted)
{
    std::vector<std::pair<void*, void*>> pairs;
    if (!reflect::map_pairs(gi(), STR("CharactersCollection"), pairs, nullptr, nullptr)) return nullptr;
    for (auto& [k, v] : pairs)
        if (ue::to_utf8(static_cast<FName*>(k)->ToString()) == wanted) return *static_cast<UObject**>(v);
    return nullptr;
}

void unequip_skill(const std::string& hero, const std::string& asset)
{
    ue::Call c(ue::get_object(character_data(hero), STR("SkillGraphSystem")), STR("UnequipSkill"));
    if (c) c.set_object(STR("SkillID"), load_asset(ue::from_utf8(asset).c_str())).invoke();
}

bool learn_skill(const std::string& hero, const std::string& asset, std::string& info)
{
    UObject* graph = ue::get_object(character_data(hero), STR("SkillGraphSystem"));
    UObject* skill = load_asset(ue::from_utf8(asset).c_str());
    if (!graph || !skill) { info = !graph ? "no skill graph" : "skill not found"; return false; }
    auto equipped = [&] {
        ue::Call c(graph, STR("GetAllAvailableEquippedSkills"));
        if (!c || !c.invoke()) return false;
        for (UObject* s : c.out_object_array(STR("ReturnValue"))) if (s == skill) return true;
        return false;
    };
    ue::set_int(graph, STR("SkillPointsFromLeveling"), ue::get_int(graph, STR("SkillPointsFromLeveling")) + 10);
    ue::Call un(graph, STR("TryUnlockSkill"));
    if (un) un.set_object(STR("Skill"), skill).invoke();
    info = std::string("unlocked ") + (un && un.out_bool(STR("Success")) ? "yes" : "no");
    if (!equipped()) {
        ue::Call eq(graph, STR("EquipSkill"));
        if (eq) eq.set_object(STR("SkillID"), skill).invoke();
    }
    if (!equipped()) {   // the game's own way to give a hero other skills for one fight
        auto now = ue::get_object_array(graph, STR("EquippedSkills"));
        now.push_back(skill);
        ue::Call ov(graph, STR("SetEquippedSkillOverrides"));
        if (ov) ov.set_object_array(STR("EquippedSkills_0"), now).set_object_array(STR("EquippedSkills"), now).invoke();
        info += ", override";
    }
    const bool ok = equipped();
    info += ok ? ", equipped yes" : ", equipped no";
    return ok;
}

// Part of the build? HP and MP change outside the menus, experience and level come from the fights (see below).
static bool build_leaf(const std::string& path)
{
    return path.find("CurrentHP") == std::string::npos && path.find("CurrentMP") == std::string::npos && path != ".CurrentExperience" && path != ".CurrentLevel"
        && path.rfind(".CharacterActions#", 0) != 0 && path.rfind(".CharacterActions{", 0) != 0;   // the same for every hero, nobody chooses them; LoadCharacterState drops them
}

// LoadCharacterState leaves the hero's basic actions (Attack, Defend, Items, Flee...) empty (build 116 test). They come back from the state.
static void keep_actions(UObject* cd, const std::string& name, FProperty* state_prop, void* state)
{
    auto* sp = CastField<FStructProperty>(state_prop);
    auto* from = sp ? CastField<FMapProperty>(ue::struct_member(sp->GetStruct(), STR("CharacterActions"))) : nullptr;
    auto* to = CastField<FMapProperty>(ue::prop(cd, STR("CharacterActions")));
    if (!from || !state) return;
    auto* sent = from->ContainerPtrToValuePtr<FScriptMap>(state);
    if (sent->Num() == 0) return;
    const char* what = "no such field on the hero";
    if (to) {
        auto* here = to->ContainerPtrToValuePtr<FScriptMap>(cd);
        if (here->Num() > 0) return;
        const bool same = to->GetSize() == from->GetSize() && to->GetKeyProp()->GetSize() == 8 && from->GetKeyProp()->GetSize() == 8
                       && to->GetValueProp()->GetSize() == from->GetValueProp()->GetSize() && to->GetValueProp()->GetSize() <= 4;
        if (same) to->CopyCompleteValue(here, sent);
        what = !same ? "another kind of field" : here->Num() == sent->Num() ? "back" : "not taken";
    }
    log().write("coop_build_actions", JsonObj().add("name", name).add("sent", static_cast<int64_t>(sent->Num())).add("result", what));
}

// What a hero wears, from a saved state: place -> item (EquippedItemsPerSlot). An empty place is left out.
static Worn worn_in(FProperty* state_prop, void* state)
{
    Worn out;
    auto* sp = CastField<FStructProperty>(state_prop);
    auto* mp = sp ? CastField<FMapProperty>(ue::struct_member(sp->GetStruct(), STR("EquippedItemsPerSlot"))) : nullptr;
    if (!mp || !state) return out;
    auto* m = mp->ContainerPtrToValuePtr<FScriptMap>(state);
    const FScriptMapLayout& layout = mp->GetMapLayout();
    for (int32 i = 0; i < m->GetMaxIndex(); ++i) {
        if (!m->IsValidIndex(i)) continue;
        auto* pair = static_cast<uint8_t*>(m->GetData(i, layout));
        const std::string item = ue::to_utf8(reinterpret_cast<FName*>(pair + layout.ValueOffset)->ToString());
        if (!item.empty() && item != "None") out[{*pair, *reinterpret_cast<int32_t*>(pair + 4)}] = item;
    }
    return out;
}

std::string unspent_points()
{
    std::string out;
    for (const auto& n : character_names()) {
        UObject* cd = character_data(n);
        if (!cd) continue;
        std::string attributes = "?";
        if (UFunction* f = cd->GetFunctionByNameInChain(STR("GetAttributePointsToAssign"))) {
            ue::Call c(cd, f);
            if (c && c.invoke())
                for (FProperty* p : TFieldRange<FProperty>(f, EFieldIterationFlags::IncludeDeprecated))
                    if (p->HasAnyPropertyFlags(EPropertyFlags::CPF_OutParm) && p->GetSize() <= 8) { attributes = std::to_string(c.out_int(p->GetName().c_str(), -1)); break; }
        }
        out += (out.empty() ? "" : ", ") + n + " " + attributes + "+" + std::to_string(ue::get_int(ue::get_object(cd, STR("SkillGraphSystem")), STR("SkillPointsFromLeveling"), -1));
    }
    return out;
}

bool worn_of(UObject* cd, Worn& worn)
{
    ue::Call c(cd, STR("SaveCharacterState"));
    if (!c || !c.invoke()) return false;
    FProperty* p = c.param_property(STR("OutState"));
    void* v = c.param_ptr(STR("OutState"));
    if (!p || !v) return false;
    worn = worn_in(p, v);
    p->DestroyValue(v);   // copies, as in character_build
    if (FProperty* p2 = c.param_property(STR("StructOut"))) p2->DestroyValue(c.param_ptr(STR("StructOut")));
    return true;
}

bool character_build(const std::string& name, uint64_t& hash, std::string* summary, Worn* worn, reflect::Leaves* leaves)
{
    UObject* cd = character_data(name);
    ue::Call c(cd, STR("SaveCharacterState"));
    if (!c || !c.invoke()) return false;
    FProperty* p = c.param_property(STR("OutState"));
    void* v = c.param_ptr(STR("OutState"));
    if (!p || !v) return false;
    reflect::Leaves all, kept;
    reflect::flatten(p, v, "", all);
    // PV et PM changent hors des menus (dégâts d'exploration, soins) : ce n'est pas le build. XP et niveau non plus :
    // gagnés en combat, pareil chez tout le monde (combats communs). Les compter faisait passer chaque fin de combat pour
    // une modification de build (personnage d'un autre joueur « annulé », proposé à l'hôte, refusé ; essai du 2026-10-25).
    for (auto& l : all) if (build_leaf(l.first)) kept.push_back(l);
    hash = reflect::hash(kept);
    if (summary) *summary = std::to_string(kept.size()) + " leaves";
    if (worn) *worn = worn_in(p, v);
    if (leaves) *leaves = std::move(kept);
    // Les sorties sont des copies (tableaux, maps) : libérées ici, sinon fuite à chaque contrôle.
    p->DestroyValue(v);
    if (FProperty* p2 = c.param_property(STR("StructOut"))) p2->DestroyValue(c.param_ptr(STR("StructOut")));
    return true;
}

namespace {
UObject* new_save_object(const wchar_t* prefix, std::string& err)
{
    auto* cls = static_cast<UClass*>(load_asset(STR("/Game/Gameplay/Save/SaveObjects/BP_SaveGameObject_V8.BP_SaveGameObject_V8_C")));
    if (!cls) { err = "BP_SaveGameObject_V8_C not loaded"; return nullptr; }
    static std::atomic<int> seq{0};
    const std::wstring name = std::wstring(prefix) + std::to_wstring(++seq);
    FStaticConstructObjectParameters params{cls, gi()};
    params.Name = FName(name.c_str(), FNAME_Add);
    UObject* obj = UObjectGlobals::StaticConstructObject(params);
    if (!obj) err = "StaticConstructObject failed";
    return obj;
}

std::filesystem::path slot_file(const std::wstring& slot)
{
    std::wstring rel = slot;
    std::replace(rel.begin(), rel.end(), L'/', L'\\');
    return std::filesystem::path(saves_dir()) / (rel + L".sav");
}

bool write_slot_file(const std::wstring& slot, const std::vector<uint8_t>& bytes, std::string& err)
{
    const auto file = slot_file(slot);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!f) { err = "cannot write " + ue::to_utf8(file.wstring()); return false; }
    return true;
}

bool read_slot_file(const std::wstring& slot, std::vector<uint8_t>& bytes, std::string& err)
{
    const auto file = slot_file(slot);
    std::ifstream f(file, std::ios::binary);
    if (!f) { err = "cannot read " + ue::to_utf8(file.wstring()); return false; }
    bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return bytes.size() >= 4;
}
} // namespace

bool make_characters_blob(const std::wstring& slot, std::vector<uint8_t>& bytes, std::string& err)
{
    UObject* sm = save_manager();
    if (!sm) { err = "no save manager"; return false; }
    ue::Call create(sm, STR("CreateSaveGameDataFromGameState"));
    if (!create || !create.invoke()) { err = "CreateSaveGameDataFromGameState failed"; return false; }
    UObject* data = create.out_object(STR("SaveGameData"));
    if (!data) { err = "no save game data"; return false; }
    UObject* obj = new_save_object(L"E33Coop_Build_", err);
    if (!obj) return false;
    // Seulement les personnages : copie profonde de la map (même type des deux côtés), le reste de la save reste vide.
    FProperty* src = ue::prop(data, STR("CharactersCollection"));
    FProperty* dst = ue::prop(obj, STR("CharactersCollection"));
    if (!src || !dst) { err = "CharactersCollection not found"; return false; }
    dst->CopyCompleteValue(dst->ContainerPtrToValuePtr<void>(obj), src->ContainerPtrToValuePtr<void>(data));
    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call save(gps, STR("SaveGameToSlot"));
    if (!save) { err = "SaveGameToSlot not found"; return false; }
    save.set_object(STR("SaveGameObject"), obj).set_string(STR("SlotName"), slot.c_str()).set_int(STR("UserIndex"), 0).invoke();
    if (!save.out_bool(STR("ReturnValue"))) { err = "SaveGameToSlot returned false"; return false; }
    return read_slot_file(slot, bytes, err);
}

namespace {
// Équipement après LoadCharacterState (2026-10-25, arme de Lune changée par TOTOFFF, « Lunerim » toujours affiché chez
// Killian) : l'état chargé porte EquippedItemsPerSlot (emplacement -> identifiant), mais l'objet réellement équipé
// (EquipmentInstancePerSlot, ce que montrent les menus et le combat) n'est pas remplacé. Pour chaque emplacement,
// l'instance de l'inventaire qui porte cet identifiant est mise dans l'emplacement si elle diffère.
//
// A place that is empty in the state is emptied here too (a picto taken off). Two passes: when two pictos trade places, the first one is still
// worn in its old place while the other goes on.
std::map<std::string, UObject*> item_instances()
{
    std::map<std::string, UObject*> out;
    std::vector<std::pair<void*, void*>> pairs;
    if (reflect::map_pairs(ue::get_object(gi(), STR("InventorySystem")), STR("ItemInstances"), pairs, nullptr, nullptr))
        for (auto& [k, v] : pairs) out[ue::to_utf8(static_cast<FName*>(k)->ToString())] = *static_cast<UObject**>(v);
    return out;
}

// Calls one of the game's functions about a place (a struct of 8 bytes: kind, number) and maybe an item, whatever its parameters are named.
bool slot_call(UObject* cd, const wchar_t* fn, const std::pair<int, int>& place, UObject* item)
{
    ue::Call c(cd, fn);
    if (!c) return false;
    uint8_t raw[8]{};
    raw[0] = static_cast<uint8_t>(place.first);
    const int32_t index = place.second;
    std::memcpy(raw + 4, &index, 4);
    bool placed = false;
    for (const auto& p : fn_params(cd, ue::to_utf8(fn))) {
        // The place counts as "out" in ReplaceItemInstanceInSlot (passed by reference), and is needed all the same (build 116 test).
        if (p.kind == 's' && !placed && p.prop->GetSize() == 8) { c.set_raw(p.name.c_str(), raw); placed = true; }
        else if (p.kind == 'o' && item) c.set_object(p.name.c_str(), item);
    }
    return placed && c.invoke();
}

UObject* item_in(UObject* cd, const std::pair<int, int>& place, bool& known)
{
    ue::Call get(cd, STR("GetItemInstanceInSlot"));
    known = false;
    if (!get || get.param_size(STR("Slot")) != 8) return nullptr;
    uint8_t raw[8]{};
    raw[0] = static_cast<uint8_t>(place.first);
    const int32_t index = place.second;
    std::memcpy(raw + 4, &index, 4);
    known = get.set_raw(STR("Slot"), raw).invoke();
    return known ? get.out_object(STR("ItemInstance")) : nullptr;
}

// One item in one place of a hero, or nothing there (item empty). true: it is so afterwards.
bool put_on(UObject* cd, const std::string& who, const std::pair<int, int>& place, const std::string& item, const std::map<std::string, UObject*>& instances)
{
    bool known = false;
    UObject* cur = item_in(cd, place, known);
    auto it = instances.find(item);
    UObject* want = item.empty() || it == instances.end() ? nullptr : it->second;
    if (!known || (!item.empty() && !want)) {
        log().write("coop_build_equip", JsonObj().add("name", who).add("slot_type", place.first).add("slot", place.second).add("item", item)
                                            .add("found", want != nullptr).add("ok", false).add("place_known", known));
        return false;
    }
    if (cur == want) return true;
    std::string by;
    bool ok = false;
    for (const wchar_t* fn : want ? std::vector<const wchar_t*>{STR("ReplaceItemInstanceInSlot"), STR("EquipItemInstanceInSlot")} : std::vector<const wchar_t*>{STR("UnequipItemInstanceInSlot")}) {
        const bool called = slot_call(cd, fn, place, want);
        ok = called && item_in(cd, place, known) == want;
        by += (by.empty() ? "" : ", ") + (called ? ue::to_utf8(fn) : "not called: " + function_signature(cd, ue::to_utf8(fn)));
        if (ok) break;
    }
    log().write("coop_build_equip", JsonObj().add("name", who).add("slot_type", place.first).add("slot", place.second).add("item", item)
                                        .add("was", cur ? ue::short_name(cur) : std::string("null")).add("found", want != nullptr).add("by", by).add("ok", ok));
    return ok;
}

bool dress_all(UObject* cd, const std::string& who, const Worn& want, const Worn& before)
{
    const auto instances = item_instances();
    bool ok = false;
    for (int pass = 0; pass < 2 && !ok; ++pass) {
        ok = true;
        for (auto& [place, item] : before) if (!want.count(place)) ok = put_on(cd, who, place, {}, instances) && ok;
        for (auto& [place, item] : want) ok = put_on(cd, who, place, item, instances) && ok;
        for (auto& [place, item] : want) {   // did a later one take it off again?
            bool known = false;
            auto it = instances.find(item);
            if (it != instances.end() && item_in(cd, place, known) != it->second) ok = false;
        }
    }
    return ok;
}
} // namespace

bool dress(const std::string& name, const Worn& want)
{
    UObject* cd = character_data(name);
    uint64_t h = 0;
    Worn now;
    if (!cd || !character_build(name, h, nullptr, &now)) return false;
    if (now == want) return true;
    const bool ok = dress_all(cd, name, want, now);
    ue::Call d(cd, STR("DispatchModificationsIfPossible"));
    if (d) d.set_string(STR("DebugReason"), STR("E33Coop dress")).invoke();
    return ok;
}

bool apply_characters_blob(const std::wstring& slot, const std::vector<uint8_t>& bytes, const std::vector<std::string>& names,
                           std::vector<std::string>& applied, std::string& err)
{
    applied.clear();
    if (!write_slot_file(slot, bytes, err)) return false;
    UObject* gps = ue::find_object(STR("/Script/Engine.Default__GameplayStatics"));
    ue::Call load(gps, STR("LoadGameFromSlot"));
    if (!load) { err = "LoadGameFromSlot not found"; return false; }
    load.set_string(STR("SlotName"), slot.c_str()).set_int(STR("UserIndex"), 0).invoke();
    UObject* obj = load.out_object(STR("ReturnValue"));
    if (!obj) { err = "LoadGameFromSlot returned null"; return false; }
    std::vector<std::pair<void*, void*>> pairs;
    if (!reflect::map_pairs(obj, STR("CharactersCollection"), pairs, nullptr, nullptr)) { err = "no CharactersCollection in blob"; return false; }
    for (auto& [k, v] : pairs) {
        const std::string name = ue::to_utf8(static_cast<FName*>(k)->ToString());
        if (std::find(names.begin(), names.end(), name) == names.end()) continue;
        UObject* cd = character_data(name);
        ue::Call c(cd, STR("LoadCharacterState"));
        FProperty* p = c ? c.param_property(STR("CharacterState")) : nullptr;
        if (!p) { err = "LoadCharacterState not found for " + name; continue; }
        void* dst = c.param_ptr(STR("CharacterState"));
        p->InitializeValue(dst);
        p->CopyCompleteValue(dst, v);
        uint64_t before_hash = 0;
        Worn before;
        character_build(name, before_hash, nullptr, &before);
        // No experience to add: with it the hero could reach a level in the call below and get that level's points on top of the ones in the state.
        if (auto* st = CastField<FStructProperty>(p))
            if (FProperty* xp = ue::struct_member(st->GetStruct(), STR("CurrentExperience")); xp && xp->GetSize() <= 8)
                std::memset(xp->ContainerPtrToValuePtr<void>(dst), 0, static_cast<size_t>(xp->GetSize()));
        // LoadCharacterState ajoute l'XP de l'état reçu à celle du personnage au lieu de la remplacer (essai du
        // 2026-10-25 : Frey 769 -> 1538, Lune 1002 -> 3006 puis niveau 18 chez l'hôte seulement). XP et niveau ne
        // viennent pas des builds (combats communs) : on garde ceux d'ici.
        // Weapon and pictos first: putting them on changes the active effects, and those then come from the state, exactly as they were sent.
        dress_all(cd, name, worn_in(p, dst), before);
        const int64_t level_before = ue::get_int(cd, STR("CurrentLevel"), -1);
        const int64_t xp_before = ue::get_int(cd, STR("CurrentExperienceInLevel"), -1);
        c.invoke();
        if (level_before >= 0 && xp_before >= 0) {
            const int64_t level_after = ue::get_int(cd, STR("CurrentLevel"), -1);
            const int64_t xp_after = ue::get_int(cd, STR("CurrentExperienceInLevel"), -1);
            if (level_after != level_before || xp_after != xp_before) {
                if (level_after != level_before) {
                    ue::Call sl(cd, STR("SetLevel"));
                    if (sl) sl.set_int(STR("NewLevel"), level_before).invoke();
                }
                ue::set_int(cd, STR("CurrentLevel"), level_before);
                ue::set_int(cd, STR("CurrentExperienceInLevel"), xp_before);
                log().write("coop_build_xp_kept", JsonObj().add("name", name).add("level", level_before).add("xp", xp_before)
                                                      .add("level_load", level_after).add("xp_load", xp_after));
            }
        }
        keep_actions(cd, name, p, v);
        dress_all(cd, name, worn_in(p, dst), before);
        reflect::Leaves sent, now;
        uint64_t now_hash = 0;
        if (character_build(name, now_hash, nullptr, nullptr, &now)) {
            reflect::Leaves all;
            reflect::flatten(p, v, "", all);
            for (auto& l : all) if (build_leaf(l.first)) sent.push_back(l);
            if (reflect::hash(sent) != now_hash) log().write("coop_build_diff", JsonObj().add("name", name).raw("mine_theirs", reflect::diff_json(now, sent)));
        }
        p->DestroyValue(dst);
        ue::Call d(cd, STR("DispatchModificationsIfPossible"));
        if (d) d.set_string(STR("DebugReason"), STR("E33Coop build")).invoke();
        applied.push_back(name);
    }
    return true;
}

// --- Ressources communes (phase 5, D13 option 1) ---------------------------------------------------

UObject* inventory_manager() { return ue::get_object(controller(), STR("AC_jRPG_InventoryManager")); }

// Rows of a data table (key text -> row memory) and the row struct. RowMap is not reflected; it follows RowStruct
// (UDataTable, UE 5.4): TMap<FName, uint8*> = sparse array of 24-byte elements + bit array of the used ones.
namespace {
std::vector<std::pair<std::string, uint8_t*>> table_rows(UObject* dt, UStruct*& row_struct)
{
    std::vector<std::pair<std::string, uint8_t*>> out;
    auto** rs = ue::value_ptr<UStruct*>(dt, STR("RowStruct"));
    row_struct = rs ? *rs : nullptr;
    if (!row_struct) return out;
    const auto* map = reinterpret_cast<const uint8_t*>(rs) + sizeof(void*);
    auto* data = *reinterpret_cast<uint8_t* const*>(map);
    const int32_t num = *reinterpret_cast<const int32_t*>(map + 8);
    const auto* bits = *reinterpret_cast<const uint32_t* const*>(map + 32);   // more than 128 rows: bits on the heap
    if (!bits) bits = reinterpret_cast<const uint32_t*>(map + 16);
    if (!data || num <= 0 || num > 4096) return out;
    for (int32_t i = 0; i < num; ++i) {
        if (!(bits[i / 32] & (1u << (i % 32)))) continue;
        uint8_t* e = data + static_cast<size_t>(i) * 24;
        out.emplace_back(ue::to_utf8(reinterpret_cast<FName*>(e)->ToString()), *reinterpret_cast<uint8_t**>(e + 8));
    }
    return out;
}
} // namespace

std::vector<std::pair<std::string, uint8_t*>> data_table_rows(UObject* table, UStruct*& row_struct) { return table_rows(table, row_struct); }
std::map<std::string, UObject*> item_instances_by_name() { return item_instances(); }

std::vector<UObject*> data_tables()
{
    std::vector<UObject*> out;
    for (const wchar_t* cls : {STR("DataTable"), STR("CompositeDataTable")}) {
        std::vector<UObject*> all;
        ue::find_all_of(cls, all);
        for (UObject* t : all) if (t && std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
    }
    return out;
}

std::vector<PassiveRow> passive_rows()
{
    static std::vector<std::string> known;    // names of the tables; looked up anew each time, since the game may throw one away
    static std::chrono::steady_clock::time_point next{};
    std::vector<UObject*> tables;
    if (!known.empty())   // by class: a look by path goes through every object of the game and its owners, slow and once a crash (build 92)
        for (const wchar_t* cls : {STR("DataTable"), STR("CompositeDataTable")}) {
            std::vector<UObject*> all;
            ue::find_all_of(cls, all);
            for (UObject* t : all)
                if (t && std::find(known.begin(), known.end(), ue::to_utf8(t->GetName())) != known.end() && std::find(tables.begin(), tables.end(), t) == tables.end()) {
                    auto** rs = ue::value_ptr<UStruct*>(t, STR("RowStruct"));
                    if (rs && *rs && ue::struct_member(*rs, STR("BattleBuffs")) && ue::struct_member(*rs, STR("Description"))) tables.push_back(t);
                }
        }
    if (tables.empty() && std::chrono::steady_clock::now() >= next) {
        next = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        known.clear();
        std::string names;
        for (const wchar_t* cls : {STR("DataTable"), STR("CompositeDataTable")}) {
            std::vector<UObject*> all;
            ue::find_all_of(cls, all);
            for (UObject* t : all) {
                auto** rs = t ? ue::value_ptr<UStruct*>(t, STR("RowStruct")) : nullptr;
                if (!rs || !*rs || std::find(tables.begin(), tables.end(), t) != tables.end()) continue;
                if (!ue::struct_member(*rs, STR("BattleBuffs")) || !ue::struct_member(*rs, STR("LuminaCost")) || !ue::struct_member(*rs, STR("Description"))) continue;
                tables.push_back(t);
                known.push_back(ue::to_utf8(t->GetName()));
                names += (names.empty() ? "" : " ") + ue::full_name(t);
            }
        }
        if (!tables.empty()) log().write("passive_tables", JsonObj().add("tables", names));
    }
    std::vector<PassiveRow> out;
    for (UObject* t : tables) {
        UStruct* st = nullptr;
        const auto rows = table_rows(t, st);
        FProperty* text = ue::struct_member(st, STR("Description"));
        auto* classes = CastField<FArrayProperty>(ue::struct_member(st, STR("BattleBuffs")));
        if (!text || !classes) continue;
        const bool soft = classes->GetInner() && classes->GetInner()->GetSize() == 40;   // a soft reference: 8 bytes, then the package's and the class's name
        for (const auto& [key, mem] : rows) {
            if (!mem) continue;
            PassiveRow r{key, {}, ue::to_utf8(t->GetName()), text->ContainerPtrToValuePtr<uint8_t>(mem), static_cast<size_t>(text->GetSize())};
            auto* arr = classes->ContainerPtrToValuePtr<FScriptArray>(mem);
            if (soft && arr->Num() > 0 && arr->Num() < 16) r.cls = ue::to_utf8(reinterpret_cast<FName*>(static_cast<uint8_t*>(arr->GetData()) + 16)->ToString());
            if (r.cls.rfind("BP_", 0) != 0) r.cls.clear();
            out.push_back(std::move(r));
        }
    }
    return out;
}

// Test only: what a player does in the menus of a hero, by the game's own functions.
bool build_test(const std::string& op, const std::string& hero, const std::string& other, std::string& info)
{
    UObject* cd = character_data(hero);
    uint64_t h = 0;
    Worn worn, theirs;
    if (!cd || !character_build(hero, h, nullptr, &worn)) { info = "no hero " + hero; return false; }
    auto lower = [](std::string t) { for (auto& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); return t; };
    if (op == "levels") {
        ue::Call c(cd, STR("SetLevel"));
        const int64_t was = ue::get_int(cd, STR("CurrentLevel"), -1);
        const bool ok = c && was > 0 && c.set_int(STR("NewLevel"), was + 10).invoke();
        info = "level " + std::to_string(was) + " -> " + std::to_string(ue::get_int(cd, STR("CurrentLevel"), -1)) + ", skill points "
             + std::to_string(ue::get_int(ue::get_object(cd, STR("SkillGraphSystem")), STR("SkillPointsFromLeveling"), -1));
        return ok;
    }
    if (op == "learn" || op == "points") {   // learned without a place among the equipped ones (other: the skill's asset); points: at least six to spend
        UObject* graph = ue::get_object(cd, STR("SkillGraphSystem"));
        if (!graph) { info = "no skill graph"; return false; }
        const int64_t have = ue::get_int(graph, STR("SkillPointsFromLeveling"));
        if (op == "points") {
            if (have < 6) ue::set_int(graph, STR("SkillPointsFromLeveling"), 6);
            info = "skill points " + std::to_string(have) + " -> " + std::to_string(ue::get_int(graph, STR("SkillPointsFromLeveling")));
            return ue::get_int(graph, STR("SkillPointsFromLeveling")) >= 6;
        }
        UObject* skill = load_asset(ue::from_utf8(other).c_str());
        if (!skill) { info = "skill not found: " + other; return false; }
        ue::set_int(graph, STR("SkillPointsFromLeveling"), have + 10);
        ue::Call un(graph, STR("TryUnlockSkill"));
        const bool ok = un && un.set_object(STR("Skill"), skill).invoke() && un.out_bool(STR("Success"));
        ue::set_int(graph, STR("SkillPointsFromLeveling"), have);   // what it cost is the test's, not the hero's
        info = ue::short_name(skill) + (ok ? " learned" : " not learned") + ", equipped " + std::to_string(ue::get_object_array(graph, STR("EquippedSkills")).size());
        return ok;
    }
    if (op == "skill_off") {
        UObject* graph = ue::get_object(cd, STR("SkillGraphSystem"));
        const auto on = ue::get_object_array(graph, STR("EquippedSkills"));
        for (UObject* sk : on) {
            if (!sk) continue;
            ue::Call c(graph, STR("UnequipSkill"));
            const bool ok = c && c.set_object(STR("SkillID"), sk).invoke();
            const uint64_t was = h;
            character_build(hero, h);
            info = ue::short_name(sk) + ", places " + std::to_string(on.size()) + " -> " + std::to_string(ue::get_object_array(graph, STR("EquippedSkills")).size())
                 + (h != was ? "" : ", but the hero's saved state is the same: " + function_signature(graph, "UnequipSkill"));
            return ok && h != was;
        }
        info = "no skill equipped";
        return false;
    }
    if (op == "materials") {   // what the Curator asks for: a stack of each, and gold
        std::vector<UObject*> tables, more;
        ue::find_all_of(STR("DataTable"), tables);
        ue::find_all_of(STR("CompositeDataTable"), more);
        tables.insert(tables.end(), more.begin(), more.end());
        int given = 0;
        for (UObject* t : tables) {
            if (!t || ue::short_name(t) != "DT_Items_UpgradeMaterials") continue;
            UStruct* st = nullptr;
            for (auto& [key, mem] : table_rows(t, st)) {
                FProperty* id = st && mem ? ue::struct_member(st, STR("Item_HardcodedName")) : nullptr;
                const std::string n = id ? ue::to_utf8(static_cast<FName*>(id->ContainerPtrToValuePtr<void>(mem))->ToString()) : std::string();
                if (n.empty() || n == "None") continue;
                std::string err;
                const bool ok = economy_apply("item:" + n, 20, err);
                given += ok;
                info += (info.empty() ? "" : ",") + n + (ok ? "" : "(no: " + err + ")");
            }
            break;
        }
        std::string err;
        if (economy_apply("item:Consumable_LuminaPoint", 5, err)) info += ",Consumable_LuminaPoint";
        else info += "; Colour of Lumina: " + err;
        if (!economy_apply("gold", 20000, err)) info += "; gold: " + err;
        if (!given) info += "; no materials found, tables looked at: " + std::to_string(tables.size());
        return given > 0;
    }
    // The kind of every item, from the game's own tables. The column is the one that says for the worn weapon what its place says.
    static std::map<std::string, int> kinds;
    static int weapon = -1, picto = -1;
    if (kinds.empty()) {
        std::string worn_weapon;
        for (auto& [place, item] : worn) if (lower(item).find(hero == "Lune" ? "im" : "am") != std::string::npos) { worn_weapon = lower(item); weapon = place.first; }
        std::vector<UObject*> tables;
        ue::find_all_of(STR("DataTable"), tables);
        {
            std::vector<UObject*> more;
            ue::find_all_of(STR("CompositeDataTable"), more);
            tables.insert(tables.end(), more.begin(), more.end());
        }
        std::string seen;
        for (UObject* t : tables) {
            auto** rs = t ? ue::value_ptr<UStruct*>(t, STR("RowStruct")) : nullptr;
            FProperty* id = rs && *rs ? ue::struct_member(*rs, STR("Item_HardcodedName")) : nullptr;
            if (!id) continue;
            UStruct* st = nullptr;
            std::map<std::string, uint8_t*> rows;
            for (auto& [key, mem] : table_rows(t, st)) if (mem) rows[lower(ue::to_utf8(static_cast<FName*>(id->ContainerPtrToValuePtr<void>(mem))->ToString()))] = mem;
            seen += (seen.empty() ? "" : "; ") + ue::short_name(t) + " " + std::to_string(rows.size());
            if (!rows.count(worn_weapon) || !rows.count("dodger")) continue;
            for (FProperty* p : TFieldRange<FProperty>(st, EFieldIterationFlags::IncludeDeprecated)) {
                if (p->GetSize() != 1 || lower(ue::to_utf8(p->GetName())).find("type") == std::string::npos) continue;
                const int w = *p->ContainerPtrToValuePtr<uint8_t>(rows[worn_weapon]), d = *p->ContainerPtrToValuePtr<uint8_t>(rows["dodger"]);
                seen += ", " + ue::to_utf8(p->GetName()) + " " + std::to_string(w) + "/" + std::to_string(d);
                if (w != weapon || d == w || !kinds.empty()) continue;
                picto = d;
                for (auto& [n, mem] : rows) kinds[n] = *p->ContainerPtrToValuePtr<uint8_t>(mem);
            }
            if (!kinds.empty()) break;
        }
        log().write("tr_item_kinds", JsonObj().add("tables", seen).add("worn_weapon", worn_weapon).add("weapon", weapon).add("picto", picto).add("items", static_cast<int64_t>(kinds.size())));
        if (kinds.empty()) { info = "no table tells the kinds of items: " + seen; return false; }
    }
    auto kind = [&](const std::string& item) { const auto it = kinds.find(lower(item)); return it == kinds.end() ? -1 : it->second; };
    if (op == "stock") {   // eight pictos and four weapons of this hero more in the bag
        std::set<std::string> have;
        for (auto& [n, o] : item_instances()) have.insert(lower(n));
        const size_t before = have.size();
        int pictos = 0, weapons = 0;
        // Pictos of the first act first, the tables also hold unfinished ones.
        std::vector<std::pair<std::string, int>> order;
        for (const char* n : {"rewardingmark", "healingmark", "energybreak", "cleansingtint", "teamwork", "sosshell", "bootyhunter", "manofparry"})
            if (kind(n) == picto) order.emplace_back(n, picto);
        for (auto& [n, k] : kinds) if (n.find("placeholder") == std::string::npos && n.rfind("absorb", 0) != 0) order.emplace_back(n, k);
        for (auto& [n, k] : order) {
            const bool fits = k == weapon && n.size() > 2 && n.substr(n.size() - 2) == (hero == "Lune" ? "im" : "am");
            if (have.count(n) || n == "none" || !((k == picto && pictos < 8) || (fits && weapons < 4))) continue;
            std::string err;
            const bool ok = economy_apply("item:" + n, 1, err);
            have.insert(n);
            (k == picto ? pictos : weapons) += ok;
            info += (info.empty() ? "" : ",") + n + (ok ? "" : "(no)");
        }
        std::set<std::string> now;
        for (auto& [n, o] : item_instances()) now.insert(lower(n));
        info += "; items that can be worn " + std::to_string(before) + " -> " + std::to_string(now.size());
        return pictos > 2 && now.size() > before;
    }
    if (op == "report") {   // what a person can change on this hero right now
        reflect::Leaves leaves;
        character_build(hero, h, nullptr, nullptr, &leaves);
        int64_t assigned = 0;
        std::string names;
        for (auto& [path, v] : leaves) {
            if (path.rfind(".AssignedAttributePoints", 0) == 0) assigned += std::atoll(v.c_str());
            if (path.rfind(".UnlockedSkills", 0) == 0 || path.rfind(".EquippedSkills", 0) == 0) names += (names.empty() ? "" : ", ") + path.substr(1) + "=" + v;
        }
        int weapons = 0, pictos = 0;
        for (auto& [item, o] : item_instances()) {
            const int k = kind(item);
            pictos += k == picto;
            weapons += k == weapon && item.size() > 2 && lower(item).substr(item.size() - 2) == (hero == "Lune" ? "im" : "am");
        }
        UObject* graph = ue::get_object(cd, STR("SkillGraphSystem"));
        std::string about;   // where the game keeps the attribute points, for the log
        for (const auto& f : function_names(cd, {"attribute"}, 20)) about += (about.empty() ? "" : "; ") + function_signature(cd, f);
        info = "level " + std::to_string(ue::get_int(cd, STR("CurrentLevel"), -1)) + ", weapons " + std::to_string(weapons) + ", pictos " + std::to_string(pictos)
             + ", equipped skills " + std::to_string(ue::get_object_array(graph, STR("EquippedSkills")).size()) + ", skill points " + std::to_string(ue::get_int(graph, STR("SkillPointsFromLeveling"), -1))
             + ", attribute points assigned " + std::to_string(assigned);
        log().write("tr_build_report", JsonObj().add("hero", hero).add("level", ue::get_int(cd, STR("CurrentLevel"), -1)).add("weapons", weapons).add("pictos", pictos)
                                           .add("equipped", static_cast<int64_t>(ue::get_object_array(graph, STR("EquippedSkills")).size()))
                                           .add("skill_points", ue::get_int(graph, STR("SkillPointsFromLeveling"), -1)).add("assigned", assigned).add("skills", names).add("functions", about));
        return true;
    }
    std::set<std::string> taken;
    for (const auto& n : character_names()) {
        Worn w;
        if (!character_build(n, h, nullptr, &w)) continue;
        for (auto& [place, item] : w) taken.insert(item);
        if (n == other) theirs = w;
    }
    Worn want = worn;
    std::pair<int, int> place{picto, 0};
    if (op == "picto_off") {
        for (auto& [p, item] : worn) if (p.first == picto) { place = p; break; }
        info = worn.count(place) ? worn[place] + " off" : "wears no picto";
        if (!want.erase(place)) return false;
    } else {
        std::string item;
        if (op == "picto_from") { for (auto& [p, i] : theirs) if (p.first == picto && item.empty()) item = i; }
        else if (op == "picto") { for (auto& [n, o] : item_instances()) if (item.empty() && o && !taken.count(n) && kind(n) == picto) item = n; }
        else if (op == "weapon") {
            const std::string end = hero == "Lune" ? "im" : "am";
            for (auto& [n, o] : item_instances()) if (item.empty() && o && !taken.count(n) && kind(n) == weapon && lower(n).substr(n.size() - 2) == end) item = n;
            for (auto& [p, i] : worn) if (p.first == weapon) place = p;
        } else { info = "unknown op " + op; return false; }
        if (item.empty()) { info = "nothing to put on"; return false; }
        if (op != "weapon") while (worn.count(place) && place.second < 2) ++place.second;
        info = item + " on place " + std::to_string(place.first) + "/" + std::to_string(place.second) + ", was " + (worn.count(place) ? worn[place] : "empty");
        want[place] = item;
    }
    const bool ok = dress(hero, want);
    Worn now;
    character_build(hero, h, nullptr, &now);
    if (now != want) info += ", but the hero's saved state says otherwise";
    return ok && now == want;
}

bool add_story_hero(const std::string& name, int level, std::string& err)
{
    UObject* mgr = ue::get_object(controller(), STR("AC_jRPG_CharactersManager"));
    if (!mgr) { err = "no characters manager"; return false; }
    std::string rows_seen, from;
    bool items_added = false;
    if (!character_data(name)) {
        // The game's own starting state of each hero. This table comes with the action that swaps two heroes in the story.
        load_asset(STR("/Game/Gameplay/GameActionsSystem/ReplaceCharacter/BP_GameActionInstance_ReplaceCharacter.BP_GameActionInstance_ReplaceCharacter_C"));
        std::vector<UObject*> tables;
        ue::find_all_of(STR("DataTable"), tables);
        UObject* dt = nullptr;
        for (UObject* t : tables) if (t && ue::to_utf8(t->GetName()) == "DT_jRPG_CharacterSaveStates") { dt = t; break; }
        if (!dt) { err = "DT_jRPG_CharacterSaveStates not loaded (" + std::to_string(tables.size()) + " tables)"; return false; }
        UStruct* st = nullptr;
        const auto rows = table_rows(dt, st);
        FProperty* id = ue::struct_member(st, STR("CharacterHardcodedName"));
        uint8_t* row = nullptr;
        for (const auto& [key, mem] : rows) {
            const std::string who = id && mem ? ue::to_utf8(static_cast<FName*>(id->ContainerPtrToValuePtr<void>(mem))->ToString()) : std::string();
            rows_seen += (rows_seen.empty() ? "" : ",") + key + "=" + who;
            if (who == name && (!row || key == name)) { row = mem; from = key; }
        }
        if (!row) { err = "no starting state for " + name + " (rows: " + rows_seen + ")"; return false; }
        auto pass_state = [&](UObject* target, const wchar_t* function) {
            ue::Call c(target, function);
            FProperty* p = c ? c.param_property(STR("CharacterSaveState")) : nullptr;
            if (!p) return false;
            void* dst = c.param_ptr(STR("CharacterSaveState"));
            p->InitializeValue(dst);
            p->CopyCompleteValue(dst, row);
            const bool ok = c.invoke();
            if (UObject* cd = ok ? character_data(name) : nullptr) dress_all(cd, name, worn_in(p, dst), {});
            p->DestroyValue(dst);
            return ok;
        };
        items_added = pass_state(inventory_manager(), STR("AddMissingItemsFromCharacterSave"));   // the starting weapon
        if (!pass_state(mgr, STR("AddNewCharacterToCollection"))) { err = "AddNewCharacterToCollection not found"; return false; }
    }
    UObject* cd = character_data(name);
    if (!cd) { err = name + " not in the collection after AddNewCharacterToCollection"; return false; }
    ue::Call ex(cd, STR("SetIsExcluded"));
    if (ex) ex.set_bool(STR("Excluded"), false).invoke();
    ue::Call sl(cd, STR("SetLevel"));
    if (sl && level > 0) sl.set_int(STR("NewLevel"), level).invoke();
    ue::Call heal(mgr, STR("FullHealAllCharacters"));
    if (heal) heal.invoke();
    ue::Call w(cd, STR("GetEquippedWeaponItemInstance"));
    if (w) w.invoke();
    UObject* weapon = w ? w.out_object(STR("ReturnValue")) : nullptr;
    log().write("story_hero_added", JsonObj().add("hero", name).add("row", from).add("rows", rows_seen).add("items", items_added)
                                        .add("level", ue::get_int(cd, STR("CurrentLevel"), -1)).add("hp", ue::get_double(cd, STR("CurrentHP"), -1))
                                        .add("weapon", weapon ? ue::short_name(weapon) : std::string("none")));
    return true;
}

int64_t hero_level(const std::string& name) { return ue::get_int(character_data(name), STR("CurrentLevel"), -1); }

void economy_sample(std::map<std::string, int64_t>& out)
{
    out.clear();
    UObject* g = gi();
    if (!g) return;
    if (auto* gold = ue::value_ptr<int32_t>(g, STR("Gold"))) out["gold"] = *gold;
    // Objets : GI.Inventory (quantités par identifiant d'objet, toutes piles confondues).
    if (auto* ap = CastField<FArrayProperty>(ue::prop(g, STR("Inventory")))) {
        auto* inner = CastField<FStructProperty>(ap->GetInner());
        auto* arr = ap->ContainerPtrToValuePtr<FScriptArray>(g);
        if (inner && arr) {
            UStruct* st = inner->GetStruct();
            FProperty* stacks = ue::struct_member(st, STR("StacksAmount"));
            auto* stat = CastField<FStructProperty>(ue::struct_member(st, STR("ItemStaticData")));
            FProperty* id = stat ? ue::struct_member(stat->GetStruct(), STR("Item_HardcodedName")) : nullptr;
            auto* data = static_cast<uint8_t*>(arr->GetData());
            for (int32 i = 0; i < arr->Num() && stacks && id; ++i) {
                uint8_t* e = data + static_cast<size_t>(i) * inner->GetSize();
                const std::string name = ue::to_utf8(static_cast<FName*>(id->ContainerPtrToValuePtr<void>(stat->ContainerPtrToValuePtr<void>(e)))->ToString());
                out["item:" + name] += *static_cast<int32_t*>(stacks->ContainerPtrToValuePtr<void>(e));
            }
        }
    }
    // Niveaux des équipements (armes, pictos) : instances du système d'amélioration.
    std::vector<std::pair<void*, void*>> pairs;
    if (reflect::map_pairs(ue::get_object(g, STR("InventorySystem")), STR("ItemInstances"), pairs, nullptr, nullptr)) {
        for (auto& [k, v] : pairs) {
            UObject* inst = *static_cast<UObject**>(v);
            if (!inst || !ue::prop(inst, STR("CurrentLevel"))) continue;
            out["level:" + ue::to_utf8(static_cast<FName*>(k)->ToString())] = ue::get_int(inst, STR("CurrentLevel"));
        }
    }
}

bool replay_item_use(const std::string& what, std::string& err)
{
    ModCall mod;   // nos hooks d'utilisation ne renvoient pas ce rejeu
    if (what == "heal_party") {
        ue::Call c(controller(), STR("HealParty"));
        if (!c) { err = "HealParty not found"; return false; }
        return c.invoke();
    }
    const auto at = what.find('@');
    if (at == std::string::npos) { err = "bad use " + what; return false; }
    ue::Call c(inventory_manager(), STR("UseItemOnCharacter"));
    if (!c) { err = "UseItemOnCharacter not found"; return false; }
    const std::wstring item = ue::from_utf8(what.substr(0, at)), ch = ue::from_utf8(what.substr(at + 1));
    return c.set_fname(STR("ItemToUse"), item.c_str()).set_fname(STR("CharacterHardcodedName"), ch.c_str()).invoke();
}

static bool call_plain(UObject* o, const wchar_t* fn, std::string& err)
{
    ue::Call c(o, fn);
    if (o && c && c.invoke()) return true;
    err += (err.empty() ? "" : "; ") + ue::to_utf8(fn) + " failed";
    return false;
}

bool rest_team(std::string& err)
{
    ModCall mod;
    const bool items = call_plain(inventory_manager(), STR("RefillConsumables"), err);
    return call_plain(ue::get_object(controller(), STR("AC_jRPG_CharactersManager")), STR("FullHealAllCharacters"), err) && items;
}

bool rest_area(std::string& err)
{
    ModCall mod;
    return call_plain(gi(), STR("ResetStateByRestPointUsed"), err);
}

int beaten_until_rest()
{
    std::vector<std::pair<void*, void*>> pairs;
    return reflect::map_pairs(gi(), STR("TransientBattledEnemies"), pairs, nullptr, nullptr) ? static_cast<int>(pairs.size()) : -1;
}

std::string team_health()
{
    std::string out;
    std::vector<std::pair<void*, void*>> pairs;
    if (!reflect::map_pairs(gi(), STR("CharactersCollection"), pairs, nullptr, nullptr)) return out;
    for (auto& [k, v] : pairs)
        if (UObject* cd = *static_cast<UObject**>(v))
            out += (out.empty() ? "" : ", ") + ue::to_utf8(static_cast<FName*>(k)->ToString()) + " " + std::to_string(static_cast<int64_t>(ue::get_double(cd, STR("CurrentHP"), -1)));
    return out;
}

bool economy_apply(const std::string& key, int64_t delta, std::string& err)
{
    if (delta == 0) return true;
    UObject* inv = inventory_manager();
    if (key == "gold") {
        if (!inv) { err = "no inventory manager"; return false; }
        if (delta > 0) {
            ue::Call c(inv, STR("ReceiveGold"));
            if (!c) { err = "ReceiveGold not found"; return false; }
            return c.set_int(STR("GoldAmount"), delta).set_string(STR("Reason"), STR("E33Coop")).invoke();
        }
        ue::Call c(inv, STR("TrySpendGold"));
        if (!c) { err = "TrySpendGold not found"; return false; }
        c.set_int(STR("GoldAmount"), -delta).set_string(STR("Reason"), STR("E33Coop")).invoke();
        if (!c.out_bool(STR("Success"))) { err = "not enough gold"; return false; }
        return true;
    }
    if (key.rfind("item:", 0) == 0) {
        if (!inv) { err = "no inventory manager"; return false; }
        const std::wstring id = ue::from_utf8(key.substr(5));
        if (delta > 0) {
            ue::Call c(inv, STR("AddItemToInventory"));
            if (!c) { err = "AddItemToInventory not found"; return false; }
            return c.set_fname(STR("ItemHardcodedName"), id.c_str()).set_int(STR("Amount"), delta).invoke();
        }
        ue::Call c(inv, STR("RemoveItemFromInventory"));
        if (!c) { err = "RemoveItemFromInventory not found"; return false; }
        return c.set_fname(STR("ItemHardcodedName"), id.c_str()).set_int(STR("Amount"), -delta).set_bool(STR("KeepEmptyStack"), false).invoke();
    }
    if (key.rfind("level:", 0) == 0) {
        const std::string id = key.substr(6);
        std::vector<std::pair<void*, void*>> pairs;
        if (!reflect::map_pairs(ue::get_object(gi(), STR("InventorySystem")), STR("ItemInstances"), pairs, nullptr, nullptr)) { err = "no item instances"; return false; }
        for (auto& [k, v] : pairs) {
            if (ue::to_utf8(static_cast<FName*>(k)->ToString()) != id) continue;
            UObject* inst = *static_cast<UObject**>(v);
            ue::Call c(inst, STR("ChangeLevel"));
            if (!c) { err = "ChangeLevel not found"; return false; }
            return c.set_int(STR("NewLevel"), ue::get_int(inst, STR("CurrentLevel")) + delta).set_string(STR("DebugReason"), STR("E33Coop")).invoke();
        }
        err = "item instance not found: " + id;
        return false;
    }
    err = "unknown key " + key;
    return false;
}

// --- Drapeaux persistants (D38) ---------------------------------------------------------------------
// Dump du 2026-10-25 (BP_jRPG_GI_Custom.hpp) : NamedIDsStates TMap<UNamedID*, bool>, AllNamedIDs TArray<UNamedID*>,
// WritePersistentFlag(NamedID, Value), GetAllNamedIDs(AllNamedIDs), FindNamedIDByGuid(Guid) ; UNamedID : Guid, Name.

std::string named_id_name(UObject* id) { return id ? ue::to_utf8(id->GetName()) : std::string(); }

bool named_id_guid(UObject* id, uint32_t out[4])
{
    FProperty* p = ue::prop(id, STR("Guid"));
    if (!p || p->GetSize() != 16) return false;
    std::memcpy(out, p->ContainerPtrToValuePtr<void>(id), 16);
    return true;
}

namespace {
bool named_id_matches(UObject* o, const std::string& name, const uint32_t* guid)
{
    if (!o) return false;
    if (!name.empty() && named_id_name(o) == name) return true;
    uint32_t g[4]{};
    return guid && (guid[0] | guid[1] | guid[2] | guid[3]) && named_id_guid(o, g) && std::memcmp(g, guid, 16) == 0;
}
} // namespace

UObject* find_named_id(const std::string& name, const uint32_t* guid, std::string& how)
{
    UObject* g = gi();
    if (!g) { how = "no_gi"; return nullptr; }
    std::vector<std::pair<void*, void*>> pairs;
    if (reflect::map_pairs(g, STR("NamedIDsStates"), pairs, nullptr, nullptr))
        for (auto& [k, v] : pairs)
            if (UObject* o = *static_cast<UObject**>(k); named_id_matches(o, name, guid)) { how = "states"; return o; }
    if (auto* ap = CastField<FArrayProperty>(ue::prop(g, STR("AllNamedIDs")))) {
        auto* arr = ap->ContainerPtrToValuePtr<FScriptArray>(g);
        auto** data = arr ? static_cast<UObject**>(arr->GetData()) : nullptr;
        for (int32 i = 0; data && i < arr->Num(); ++i)
            if (named_id_matches(data[i], name, guid)) { how = "all_field"; return data[i]; }
    }
    {
        ModCall mod;
        ue::Call c(g, STR("GetAllNamedIDs"));
        if (c && c.invoke())
            for (UObject* o : c.out_object_array(STR("AllNamedIDs")))
                if (named_id_matches(o, name, guid)) { how = "all_call"; return o; }
    }
    if (guid && (guid[0] | guid[1] | guid[2] | guid[3])) {
        ModCall mod;
        ue::Call c(g, STR("FindNamedIDByGuid"));
        if (c && c.param_size(STR("Guid")) == 16) {
            c.set_raw(STR("Guid"), guid).invoke();
            if (UObject* o = c.out_object(STR("ReturnValue"))) { how = "guid"; return o; }
        }
    }
    how = "not_found";
    return nullptr;
}

int persistent_flag(UObject* id)
{
    std::vector<std::pair<void*, void*>> pairs;
    FProperty* vp = nullptr;
    if (!id || !reflect::map_pairs(gi(), STR("NamedIDsStates"), pairs, nullptr, &vp)) return -1;
    auto* bp = CastField<FBoolProperty>(vp);
    for (auto& [k, v] : pairs)
        if (*static_cast<UObject**>(k) == id) return bp ? (bp->GetPropertyValue(v) ? 1 : 0) : (*static_cast<uint8_t*>(v) ? 1 : 0);
    return -1;
}

bool write_persistent_flag(UObject* id, bool value)
{
    if (!id) return false;
    ModCall mod;   // notre hook de WritePersistentFlag ne republie pas cette écriture
    ue::Call c(gi(), STR("WritePersistentFlag"));
    if (!c) return false;
    c.set_object(STR("NamedID"), id).set_bool(STR("Value"), value).invoke();
    return persistent_flag(id) == (value ? 1 : 0);
}

} // namespace e33::game

namespace e33::game {

// Actions liées à une touche dans un contexte Enhanced Input (membre Mappings), « + » entre elles ; "" : aucune.
static std::string actions_on_key(UObject* imc, const char* only_key)
{
    if (!imc) return "";
    auto* ap = CastField<FArrayProperty>(ue::prop(imc, STR("Mappings")));
    if (!ap) return "?";
    auto* inner = CastField<FStructProperty>(ap->GetInner());
    if (!inner) return "?";
    UStruct* st = inner->GetStruct();
    FProperty* action = ue::struct_member(st, STR("Action"));
    auto* key = CastField<FStructProperty>(ue::struct_member(st, STR("Key")));
    FProperty* key_name = key ? ue::struct_member(key->GetStruct(), STR("KeyName")) : nullptr;
    if (!action || !key || !key_name) return "?";
    auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(imc));
    auto* data = static_cast<uint8_t*>(arr->GetData());
    std::string out;
    for (int32 i = 0; i < arr->Num(); ++i) {
        uint8_t* m = data + static_cast<size_t>(i) * inner->GetSize();
        UObject* a = *static_cast<UObject**>(action->ContainerPtrToValuePtr<void>(m));
        void* k = key->ContainerPtrToValuePtr<void>(m);
        FName* kn = static_cast<FName*>(key_name->ContainerPtrToValuePtr<void>(k));
        const std::string kname = ue::to_utf8(kn->ToString());
        if (kname != only_key) continue;
        if (!out.empty()) out += "+";
        out += a ? ue::short_name(a) : std::string("null");
    }
    return out;
}

// Contextes actifs (tous ceux chargés) qui lient cette touche, avec leur priorité et l'action liée.
std::string active_contexts_with_key(const char* key)
{
    UObject* sub = input_subsystem();
    if (!sub) return "?";
    std::vector<UObject*> all;
    ue::find_all_of(STR("InputMappingContext"), all);
    std::string out;
    for (UObject* imc : all) {
        ue::Call has(sub, STR("HasMappingContext"));
        if (!imc || !has) continue;
        has.set_object(STR("MappingContext"), imc).invoke();
        if (!has.out_bool(STR("ReturnValue"))) continue;
        const std::string acts = actions_on_key(imc, key);
        if (acts.empty()) continue;
        if (!out.empty()) out += ",";
        out += ue::short_name(imc) + ":" + std::to_string(has.out_int(STR("OutFoundPriority"))) + "[" + acts + "]";
    }
    return out;
}

// Contexte actif de plus haute priorité qui lie cette touche : celui qui la reçoit (Enhanced Input).
std::string top_context_for_key(const char* key)
{
    UObject* sub = input_subsystem();
    if (!sub) return "?";
    std::vector<UObject*> all;
    ue::find_all_of(STR("InputMappingContext"), all);
    std::string best;
    int64_t best_prio = -1000000;
    for (UObject* imc : all) {
        ue::Call has(sub, STR("HasMappingContext"));
        if (!imc || !has) continue;
        has.set_object(STR("MappingContext"), imc).invoke();
        if (!has.out_bool(STR("ReturnValue"))) continue;
        const int64_t prio = has.out_int(STR("OutFoundPriority"));
        if (prio <= best_prio || actions_on_key(imc, key).empty()) continue;
        best_prio = prio;
        best = ue::short_name(imc);
    }
    return best;
}

// Widgets CommonUI activés (ils peuvent prendre des boutons de la manette avant le jeu).
std::string active_common_widgets()
{
    std::vector<UObject*> all;
    ue::find_all_of(STR("CommonActivatableWidget"), all);
    std::string out;
    int n = 0;
    for (UObject* w : all) {
        if (!w || n >= 30) continue;
        ue::Call c(w, STR("IsActivated"));
        if (!c || !c.invoke() || !c.out_bool(STR("ReturnValue"))) continue;
        ++n;
        if (!out.empty()) out += ",";
        out += ue::short_name(w->GetClassPrivate());
    }
    return out;
}

} // namespace e33::game
