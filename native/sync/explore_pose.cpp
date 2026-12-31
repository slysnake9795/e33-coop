// What a hero is doing besides walking (climbing a rope or holds, pulling up on a ledge, a grapple, a strike), told to the other players and shown on
// the body that stands for that hero there (explore_own.cpp).
//
// The hero of the game (BP_jRPG_Character_World_C) has a climbing component and the grapple; the followers' bodies have neither, but the same kind of
// skeleton animation (ALS). So the moves aren't started again on the body: it is placed where the player is, and gets
//  - the montage that plays on the hero (GetCurrentMontage), at the same point and pace,
//  - the state of the character (MovementState, MovementAction: ALS picks the ledge pose from them),
//  - the variables of the animation blueprint whose name speaks of climbing, ropes, grapples or ledges,
//  - on a rope or a wall, the variables of the animation blueprints linked to it that make the pose there (ABP_Rope_C, ABP_Climbing_V2_C; build 135 test).
//    Which of them shows is up to ABP_CustomMovement_C, by the way of moving the body is given.
#include "explore_internal.hpp"

#include "../hooks/reflect.hpp"

#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/Property/FEnumProperty.hpp>

namespace e33::explore::detail::pose {

using namespace RC::Unreal;

namespace {


struct Field { std::string name; FProperty* p; char kind; };   // kind: b bool, i whole number or enum, f float, d double, v three doubles

constexpr const char* kSpeaksOf[] = {"climb", "rope", "grap", "hook", "ledge", "mantl", "ladder", "swing", "hang"};
constexpr size_t kMaxText = 480;

// The game's own animations for hanging on something. On the hero they don't run as montages (build 131 test), so they are told by name.
const std::string kRopeUp = "/Game/Animations/WorldInteractions/Rope/Maelle_ClimbingRope_Loop.Maelle_ClimbingRope_Loop";
const std::string kRopeDown = "/Game/Animations/WorldInteractions/Rope/Maelle_ClimbingRopeDown_Loop.Maelle_ClimbingRopeDown_Loop";
const std::string kWallHang = "/Game/Animations/AnimPacks/Exploration/ClimbLedge_Anim_Pack/Char_climb_hang_idle_UE5.Char_climb_hang_idle_UE5";

char kind_of(FProperty* p)
{
    if (CastField<FBoolProperty>(p)) return 'b';
    if (auto* n = CastField<FNumericProperty>(p)) return !n->IsFloatingPoint() ? 'i' : p->GetSize() == 4 ? 'f' : 'd';
    if (CastField<FEnumProperty>(p)) return 'i';
    if (auto* sp = CastField<FStructProperty>(p); sp && p->GetSize() == 24) {
        const auto n = sp->GetStruct()->GetName();
        if (n == STR("Vector") || n == STR("Rotator")) return 'v';
    }
    return 0;
}

// The fields of an object's class, once for each class.
const std::vector<Field>& fields(UObject* o, bool all)
{
    static std::map<std::pair<UClass*, bool>, std::vector<Field>> known;
    auto [it, fresh] = known.try_emplace({o->GetClassPrivate(), all});
    if (!fresh) return it->second;
    for (FProperty* p : TFieldRange<FProperty>(o->GetClassPrivate(), EFieldIterationFlags::IncludeSuper)) {
        const char k = kind_of(p);
        if (!k) continue;
        const std::string name = ue::to_utf8(p->GetName());
        std::string low = name;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        for (size_t at; (at = low.find("propert")) != std::string::npos;) low.erase(at, 7);   // "Property" has a rope in it
        const bool speaks = std::any_of(std::begin(kSpeaksOf), std::end(kSpeaksOf), [&](const char* w) { return low.find(w) != std::string::npos; });
        if ((all || speaks) && name.find_first_of("=;,") == std::string::npos) it->second.push_back({name, p, k});
    }
    return it->second;
}

std::string text_of(UObject* o, const Field& f)
{
    const void* v = f.p->ContainerPtrToValuePtr<void>(o);
    char t[96];
    switch (f.kind) {
    case 'b': return static_cast<FBoolProperty*>(f.p)->GetPropertyValueInContainer(o) ? "1" : "0";
    case 'i': return std::to_string(ue::get_int(o, f.p->GetName().c_str()));
    case 'f': std::snprintf(t, sizeof t, "%.3g", static_cast<double>(*static_cast<const float*>(v))); return t;
    case 'd': std::snprintf(t, sizeof t, "%.4g", *static_cast<const double*>(v)); return t;
    default: {
        const auto* d = static_cast<const double*>(v);
        std::snprintf(t, sizeof t, "%.6g,%.6g,%.6g", d[0], d[1], d[2]);
        return t;
    }
    }
}

bool set_text(UObject* o, const Field& f, const std::string& s)
{
    double x[3]{};
    const char* c = s.c_str();
    for (int i = 0; i < (f.kind == 'v' ? 3 : 1); ++i) {
        char* end = nullptr;
        x[i] = std::strtod(c, &end);
        if (end == c || !std::isfinite(x[i])) return false;
        c = *end == ',' ? end + 1 : end;
    }
    void* v = f.p->ContainerPtrToValuePtr<void>(o);
    switch (f.kind) {
    case 'b': static_cast<FBoolProperty*>(f.p)->SetPropertyValueInContainer(o, x[0] != 0); return true;
    case 'i': return std::fabs(x[0]) < 2e9 && ue::set_int(o, f.p->GetName().c_str(), static_cast<int64_t>(x[0]));
    case 'f': *static_cast<float*>(v) = static_cast<float>(x[0]); return true;
    case 'd': *static_cast<double*>(v) = x[0]; return true;
    default: std::copy(x, x + 3, static_cast<double*>(v)); return true;
    }
}

// "name=value;name=value", the fields that aren't zero
std::map<std::string, std::string> parse(const std::string& s)
{
    std::map<std::string, std::string> out;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find(';', at), s.size()), eq = s.find('=', at);
        if (eq < end) out[s.substr(at, eq - at)] = s.substr(eq + 1, end - eq - 1);
        at = end + 1;
    }
    return out;
}

UObject* anim_of(UObject* pawn) { return ue::get_object(ue::get_object(pawn, STR("Mesh")), STR("AnimScriptInstance")); }

double ask_montage(UObject* anim, const wchar_t* fn, UObject* montage, double def)
{
    ue::Call c(anim, fn);
    return anim && c && c.set_object(STR("Montage"), montage).invoke() ? c.out_double(STR("ReturnValue"), def) : def;
}

// A montage by its path. The hero of this side has the same class, so its montages are there; one that isn't found isn't looked for again and again
// (a look for something that isn't loaded goes through the objects of the whole game).
UObject* montage_at(const std::string& path)
{
    struct Known { UObject* o; double at; };
    static std::map<std::string, Known> known;
    if (auto it = known.find(path); it != known.end()) {
        if (s.now - it->second.at < (it->second.o ? 5.0 : 30.0)) return it->second.o;
    }
    if (known.size() > 200) known.clear();
    const bool ours = path == kRopeUp || path == kRopeDown || path == kWallHang;   // these are loaded if they aren't yet
    UObject* o = ours ? game::load_asset(ue::from_utf8(path).c_str()) : ue::find_object(ue::from_utf8(path).c_str());
    if (o && !ue::is_a(o, STR("AnimMontage")) && !ue::is_a(o, STR("AnimSequenceBase"))) o = nullptr;
    if (!o) { bump("own_pose_unknown"); log().write("own_pose_unknown", JsonObj().add("montage", path)); }
    known[path] = {o, s.now};
    return o;
}

std::string shorter(const std::string& path) { const size_t dot = path.find_last_of('.'); return dot == std::string::npos ? path : path.substr(dot + 1); }

// Most moves (climbing, getting up) aren't montages of their own: the game makes one on the spot around a plain animation, and that one exists on this PC
// only (build 129 test). Then the animation is told: "anim|slot|loops|number|path". The number tells one play from the next.
struct Anim { std::string slot, path; int loops = 1; };

std::string anim_inside(UObject* montage)
{
    auto first = [](FProperty* p, void* owner) -> std::pair<UStruct*, void*> {   // the first struct in an array of structs
        auto* ap = CastField<FArrayProperty>(p);
        auto* sp = ap ? CastField<FStructProperty>(ap->GetInner()) : nullptr;
        if (!sp || !owner) return {nullptr, nullptr};
        auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(owner));
        return arr->Num() > 0 ? std::pair<UStruct*, void*>{sp->GetStruct(), arr->GetData()} : std::pair<UStruct*, void*>{nullptr, nullptr};
    };
    const auto [track, at] = first(ue::prop(montage, STR("SlotAnimTracks")), montage);
    FProperty* slot = ue::struct_member(track, L"SlotName");
    auto* inner = CastField<FStructProperty>(ue::struct_member(track, L"AnimTrack"));
    if (!at || !slot || !inner) return {};
    const auto [seg, in] = first(ue::struct_member(inner->GetStruct(), L"AnimSegments"), inner->ContainerPtrToValuePtr<void>(at));
    FProperty* ref = ue::struct_member(seg, L"AnimReference");
    FProperty* loops = ue::struct_member(seg, L"LoopingCount");
    if (!in || !ref) return {};
    UObject* o = *static_cast<UObject**>(ref->ContainerPtrToValuePtr<void>(in));
    if (!o) return {};
    const std::string full = ue::full_name(o), name = ue::short_name(montage);
    const size_t sp = full.find(' '), us = name.find_last_of('_');
    return "anim|" + ue::to_utf8(static_cast<FName*>(slot->ContainerPtrToValuePtr<void>(at))->ToString()) + "|" + std::to_string(loops ? *static_cast<int32*>(loops->ContainerPtrToValuePtr<void>(in)) : 1) + "|" +
           (us == std::string::npos ? name : name.substr(us + 1)) + "|" + (sp == std::string::npos ? full : full.substr(sp + 1));
}

bool anim_of_text(const std::string& s, Anim& out)
{
    if (s.rfind("anim|", 0) != 0) return false;
    const size_t a = s.find('|', 5), b = a == std::string::npos ? a : s.find('|', a + 1), c = b == std::string::npos ? b : s.find('|', b + 1);
    if (c == std::string::npos) return false;
    out.slot = s.substr(5, a - 5);
    out.loops = std::clamp(std::atoi(s.substr(a + 1, b - a - 1).c_str()), 1, 1000);
    out.path = s.substr(c + 1);
    return !out.slot.empty() && !out.path.empty();
}

UObject* playing_on(UObject* anim)
{
    ue::Call c(anim, STR("GetCurrentActiveMontage"));
    return anim && c && c.invoke() ? c.out_object(STR("ReturnValue")) : nullptr;
}

// The animation blueprints linked to the body's own that belong to ropes and walls.
std::vector<UObject*> rope_and_wall(UObject* pawn)
{
    std::vector<UObject*> out;
    UObject* mesh = ue::get_object(pawn, STR("Mesh"));
    auto* ap = mesh ? CastField<FArrayProperty>(ue::prop(mesh, STR("LinkedInstances"))) : nullptr;
    if (!ap || !CastField<FObjectProperty>(ap->GetInner())) return out;
    auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(mesh));
    for (int32 i = 0; i < std::min(arr->Num(), 8); ++i)
        if (UObject* o = static_cast<UObject**>(arr->GetData())[i]) {
            const std::string cls = ue::short_name(o->GetClassPrivate());
            if (cls == "ABP_Rope_C" || cls.rfind("ABP_Climbing", 0) == 0) out.push_back(o);
        }
    return out;
}

// Their own variables, without those every animation blueprint has.
const std::vector<Field>& own_fields(UObject* o)
{
    static std::map<UClass*, std::vector<Field>> known;
    auto [it, fresh] = known.try_emplace(o->GetClassPrivate());
    if (fresh)
        for (const auto& f : fields(o, true))
            if (f.name != "RootMotionMode" && f.name != "DeltaTime" && f.name.rfind("__", 0) != 0 && !(f.name.size() > 1 && f.name[0] == 'b' && std::isupper(static_cast<unsigned char>(f.name[1])))) it->second.push_back(f);
    return it->second;
}

// In a test: what changes in the animation when the hero begins or ends such a move, to learn what makes the pose.
void study(UObject* anim, const std::string& what)
{
    static std::map<std::string, std::string> before;
    static UClass* cls = nullptr;
    static double looked = 0;
    static std::string last;
    static int written = 0;
    const bool turn = what != last;
    if (!anim || (!turn && s.now < looked)) return;
    looked = s.now + 0.5;
    std::map<std::string, std::string> now;
    for (const auto& f : fields(anim, true)) now[f.name] = text_of(anim, f);
    if (cls != anim->GetClassPrivate()) { cls = anim->GetClassPrivate(); before.clear(); }
    if (turn && !before.empty() && written < 40) {
        ++written;
        std::string list;
        for (const auto& [k, v] : now)
            if (const auto it = before.find(k); it == before.end() || it->second != v) list += (list.empty() ? "" : "; ") + k + " " + (it == before.end() ? "?" : it->second) + ">" + v;
        log().write("pose_study", JsonObj().add("from", last).add("to", what).add("anim", ue::short_name(cls)).add("changed", list.substr(0, 6000)));
    }
    last = what;
    before = std::move(now);
}

// -e33climblook=1 (play-along.ps1): what drives the climbing pose, on the player's hero and on the body that shows another one. As such a move
// begins, 0.7 s into it and after it: what changed in the climbing component, the animation blueprint and the ones linked to it. Nothing before the first one.
void climb_look(UObject* pawn, UObject* anim, bool climbing, const char* who)
{
    static const bool wanted = cmdline::arg(L"e33climblook") == L"1";
    struct Seen { bool on = false; double since = -100, next = 0; std::map<std::string, std::string> was; };
    static std::map<std::string, Seen> seen;
    static int written = 0;
    if (!wanted || !anim || written >= 80) return;
    Seen& b = seen[who];
    const char* when = nullptr;
    if (climbing != b.on) { b.on = climbing; b.since = s.now; b.next = climbing ? s.now + 0.7 : 1e18; when = climbing ? "begins" : "over"; }
    else if (climbing && s.now >= b.next) { b.next = 1e18; when = "going"; }
    if (!when) return;
    std::map<std::string, std::string> now;
    auto take = [&](const char* name, const reflect::Leaves& l) { for (const auto& [k, v] : l) if (now.size() < 3000) now[std::string(name) + "." + k] = v.substr(0, 80); };
    UObject* mesh = ue::get_object(pawn, STR("Mesh"));
    if (UObject* cc = ue::get_object(pawn, STR("BP_ClimbingComponent"))) take("climb", reflect::object_fields(cc));
    for (FProperty* p : TFieldRange<FProperty>(pawn->GetClassPrivate(), EFieldIterationFlags::IncludeSuper))   // the rope, the grapple
        if (const std::string name = ue::to_utf8(p->GetName()); CastField<FObjectProperty>(p) && name.find("CapacityComponent") != std::string::npos)
            if (UObject* o = *static_cast<UObject**>(p->ContainerPtrToValuePtr<void>(pawn))) for (const auto& f : fields(o, true)) now[name + "." + f.name] = text_of(o, f);
    now["mesh.anim"] = ue::short_name(anim->GetClassPrivate());
    for (const auto& f : fields(anim, true)) now["anim." + f.name] = text_of(anim, f);
    // Not the names of the animation states: GetCurrentStateName takes any number for a state machine, reads something else there and crashes (build 133 test).
    if (auto* ap = mesh ? CastField<FArrayProperty>(ue::prop(mesh, STR("LinkedInstances"))) : nullptr; ap && CastField<FObjectProperty>(ap->GetInner())) {
        auto* arr = static_cast<FScriptArray*>(ap->ContainerPtrToValuePtr<void>(mesh));
        for (int32 i = 0; i < std::min(arr->Num(), 8); ++i)
            if (UObject* o = static_cast<UObject**>(arr->GetData())[i]; o && o != anim) {
                const std::string at = "linked" + std::to_string(i);
                now[at] = ue::short_name(o->GetClassPrivate());
                for (const auto& f : fields(o, true)) now[at + "." + f.name] = text_of(o, f);
            }
    }
    std::string list;
    for (const auto& [k, v] : now)
        if (const auto it = b.was.find(k); it == b.was.end() ? v != "0" && v != "0,0,0" && v != "0.000" && v != "null" && v != "false" : it->second != v) list += (list.empty() ? "" : "; ") + k + " " + (it == b.was.end() ? "?" : it->second) + ">" + v;
    ++written;
    log().write("climb_look", JsonObj().add("who", who).add("when", when).add("fields", static_cast<int64_t>(now.size())).add("changed", list.substr(0, 8000)));
    b.was = std::move(now);
}

// Hanging on a rope or a wall without a montage: which of the game's animations shows it, how far into it and how fast. On a rope it follows the way the
// hero goes, and stops with it.
void hang(proto::PilotState& m)
{
    static double at = -100, z = 0, up = 0, pos = 0;
    static std::string path;
    if (m.move != 6 || (m.custom != 6 && m.custom != 8) || !m.montage.empty()) { at = -100; path.clear(); return; }
    const double dt = s.now - at;
    if (dt > 0.5) { up = pos = 0; path.clear(); }
    else if (dt > 0.001) up += ((m.z - z) / dt - up) * std::min(1.0, dt / 0.15);
    const bool wall = m.custom == 6;   // 8 a rope, 7 the grapple, which has a montage (build 135 test)
    const std::string& want = wall ? kWallHang : up < -20 ? kRopeDown : up > 20 || path.empty() ? kRopeUp : path;
    const double rate = wall || std::fabs(up) > 20 ? 1 : 0;
    if (want != path) { path = want; pos = 0; }
    else if (dt <= 0.5) pos += dt * rate;
    at = s.now;
    z = m.z;
    m.montage = "anim|DefaultSlot|1000|hang|" + path;
    m.montage_pos = static_cast<float>(pos);
    m.montage_rate = static_cast<float>(rate);
}

} // namespace

bool special(const proto::PilotState& p)
{
    return p.move == 0 || (p.move >= 4 && p.move != proto::kMoveUnknown) || (p.flags & proto::kPilotAttached);
}

void read(UObject* pawn, proto::PilotState& m)
{
    if (!pawn || (m.flags & (proto::kPilotWorldMap | proto::kPilotMount)) || own::scene_on_here()) return;
    UObject* anim = anim_of(pawn);
    if (ue::Call c(pawn, STR("GetCurrentMontage")); c && c.invoke())
        if (UObject* montage = c.out_object(STR("ReturnValue"))) {
            const std::string name = ue::full_name(montage);   // "AnimMontage /Game/...": the path is what comes after the class
            const size_t sp = name.find(' ');
            m.montage = sp == std::string::npos ? name : name.substr(sp + 1);
            if (m.montage.rfind("/Engine/Transient", 0) == 0) m.montage = anim_inside(montage);
            // The little steps when a hero stops or turns: the body's own animation makes them by itself, and they would lie over a rope's pose.
            if (m.montage.size() > 250 || m.montage.rfind("anim|Grounded Slot|", 0) == 0) m.montage.clear();
            else {
                m.montage_pos = static_cast<float>(ask_montage(anim, STR("Montage_GetPosition"), montage, 0));
                m.montage_rate = static_cast<float>(ask_montage(anim, STR("Montage_GetPlayRate"), montage, 1));
            }
        }
    hang(m);
    if (special(m)) {
        for (const wchar_t* f : {STR("MovementState"), STR("MovementAction")})
            m.pose += "@" + ue::to_utf8(f) + "=" + std::to_string(ue::get_int(pawn, f)) + ";";
        auto add = [&](const std::string& name, const std::string& v) { if (v != "0" && v != "0,0,0" && m.pose.size() + name.size() + v.size() + 2 <= kMaxText) m.pose += name + "=" + v + ";"; };
        if (m.move == 6) for (UObject* o : rope_and_wall(pawn))
            for (const auto& f : own_fields(o)) add("~" + ue::short_name(o->GetClassPrivate()) + "." + f.name, text_of(o, f));
        if (anim) for (const auto& f : fields(anim, false)) add(f.name, text_of(anim, f));
    }
    const std::string what = std::to_string(m.move) + "/" + std::to_string(m.custom) + (m.flags & proto::kPilotAttached ? "/attached" : "") + " " + shorter(m.montage);
    static std::string last;
    static int written = 0;
    if (what != last && written < 400) {   // how a player moves, in a few words
        ++written;
        last = what;
        log().write("hero_moves", JsonObj().add("hero", m.chr).add("move", static_cast<int>(m.move)).add("custom", static_cast<int>(m.custom)).add("flags", static_cast<int>(m.flags)).add("montage", m.montage)
                                      .add("pos", m.montage_pos).add("rate", m.montage_rate).add("pose", m.pose).add("x", std::round(m.x)).add("y", std::round(m.y)).add("z", std::round(m.z)).add("vz", std::round(m.vz)));
    }
    static const bool test = cmdline::test_mode();
    if (test) study(anim, what);
    climb_look(pawn, anim, special(m), "hero");
}

void Shown::show_montage(UObject* anim, const proto::PilotState& p)
{
    Anim plain;
    const bool made_here = anim_of_text(p.montage, plain);
    UObject* m = p.montage.empty() ? nullptr : montage_at(made_here ? plain.path : p.montage);
    UObject* on_it = playing_on(anim);   // never kept: a montage made on the spot is gone soon after it ends
    if (!m) {
        if (!playing.empty()) {
            if (on_it && ue::short_name(on_it) == shown_name) {
                ue::Call c(anim, STR("Montage_Stop"));
                if (c) c.set_real(STR("InBlendOutTime"), 0.2).set_object(STR("Montage"), on_it).invoke();
            }
            playing.clear();
        }
        return;
    }
    const double rate = std::clamp(std::isfinite(p.montage_rate) ? static_cast<double>(p.montage_rate) : 1.0, -5.0, 5.0);
    const double pos = std::isfinite(p.montage_pos) ? std::max(0.0, static_cast<double>(p.montage_pos)) : 0.0;
    if (playing != p.montage || !on_it || ue::short_name(on_it) != shown_name) {
        if (playing == p.montage && s.now < again_at) return;   // it was cut off on this body: tried again, not every frame
        const double start = rate == 0 ? 1.0 : rate;
        if (made_here) {
            ue::Call c(anim, STR("PlaySlotAnimationAsDynamicMontage"));
            if (c) c.set_object(STR("Asset"), m).set_fname(STR("SlotNodeName"), ue::from_utf8(plain.slot).c_str()).set_real(STR("BlendInTime"), 0.2).set_real(STR("BlendOutTime"), 0.2)
                       .set_real(STR("InPlayRate"), start).set_int(STR("LoopCount"), plain.loops).set_real(STR("BlendOutTriggerTime"), -1).set_real(STR("InTimeToStartMontageAt"), pos).invoke();
        } else {
            ue::Call c(anim, STR("Montage_Play"));
            if (c) c.set_object(STR("MontageToPlay"), m).set_real(STR("InPlayRate"), start).set_real(STR("InTimeToStartMontageAt"), pos).set_bool(STR("bStopAllMontages"), true).invoke();
        }
        on_it = playing_on(anim);
        const std::string now_name = on_it ? ue::short_name(on_it) : std::string();
        if (playing != p.montage) {
            bump(on_it ? "own_poses_played" : "own_pose_errors");
            log().write("own_pose", JsonObj().add("montage", shorter(p.montage)).add("ok", on_it != nullptr).add("as", now_name).add("pos", pos).add("rate", rate));
        }
        playing = p.montage;
        shown_name = now_name;
        set_rate = start;
        again_at = s.now + 0.5;
        seen_pos = pos;
        seen_at = s.now;
    }
    if (!on_it) return;
    if (rate != set_rate) {
        if (ue::Call c(anim, STR("Montage_SetPlayRate")); c) c.set_object(STR("Montage"), on_it).set_real(STR("NewPlayRate"), rate).invoke();
        set_rate = rate;
    }
    if (p.seq != seen_seq) { seen_seq = p.seq; seen_pos = pos; seen_at = s.now; }
    const double want = seen_pos + (s.now - seen_at) * rate, is = ask_montage(anim, STR("Montage_GetPosition"), on_it, want);
    if (std::fabs(want - is) > 0.25 && s.now >= again_at) {   // it goes round in a loop, or jumped to another part
        again_at = s.now + 0.3;
        if (ue::Call c(anim, STR("Montage_SetPosition")); c) c.set_object(STR("Montage"), on_it).set_real(STR("NewPosition"), std::max(0.0, want)).invoke();
        ++set_back;
    }
}

void Shown::show_state(UObject* pawn, UObject* anim, const proto::PilotState& p)
{
    if (p.pose != pose_text) {
        pose_text = p.pose;
        pose_now = parse(p.pose);
    }
    for (const auto& [name, v] : pose_now) {
        if (name == "@MovementState" || name == "@MovementAction") {
            const bool state = name == "@MovementState";
            const int want = std::atoi(v.c_str());
            if (want < 0 || want > 20 || ue::get_int(pawn, state ? STR("MovementState") : STR("MovementAction")) == want) continue;
            ue::Call c(pawn, state ? STR("SetMovementState") : STR("SetMovementAction"));
            if (c) c.set_int(state ? STR("NewState") : STR("NewAction"), want).set_bool(STR("bForce"), true).invoke();
        }
    }
    for (UObject* o : rope_and_wall(pawn)) {
        const std::string at = "~" + ue::short_name(o->GetClassPrivate()) + ".";
        for (const auto& f : own_fields(o)) {
            const std::string name = at + f.name, is = text_of(o, f);
            if (const auto was = links.find(name); was != links.end()) ++(was->second == is ? links_kept : links_lost);
            const auto it = pose_now.find(name);
            if (it == pose_now.end() && !links.count(name)) continue;
            const std::string want = it != pose_now.end() ? it->second : f.kind == 'v' ? "0,0,0" : "0";
            if (is != want) { before.emplace(name, is); set_text(o, f, want); }
            links[name] = text_of(o, f);
        }
    }
    if (!anim) return;
    for (const auto& f : fields(anim, false)) {   // written every frame: the animation blueprint may set them again by itself
        const auto it = pose_now.find(f.name);
        const std::string want = it != pose_now.end() ? it->second : f.kind == 'v' ? "0,0,0" : "0";
        const std::string is = text_of(anim, f);
        if (is == want) continue;
        before.emplace(f.name, is);
        set_text(anim, f, want);
    }
}

void Shown::apply(UObject* pawn, const proto::PilotState& p)
{
    UObject* anim = anim_of(pawn);
    if (!anim) return;
    climb_look(pawn, anim, special(p), "body");
    if (special(p)) {
        if (!posed) { posed = true; special_since = s.now; }
        show_state(pawn, anim, p);
    } else if (posed) {
        posed = false;
        if (!links.empty()) log().write("own_links", JsonObj().add("kept", links_kept).add("lost", links_lost).add("n", static_cast<int64_t>(links.size())).add("instead", playing.find("|hang|") != std::string::npos));
        for (UObject* o : rope_and_wall(pawn))
            for (const auto& f : own_fields(o)) if (const auto it = before.find("~" + ue::short_name(o->GetClassPrivate()) + "." + f.name); it != before.end()) set_text(o, f, it->second);
        for (const auto& f : fields(anim, false)) if (const auto it = before.find(f.name); it != before.end()) set_text(anim, f, it->second);
        before.clear();
        links.clear();
        links_kept = links_lost = 0;
        pose_text.clear();
        pose_now.clear();
        if (ue::Call c(pawn, STR("SetMovementAction")); c) c.set_int(STR("NewAction"), 0).set_bool(STR("bForce"), true).invoke();
        if (ue::Call c(pawn, STR("SetMovementState")); c) c.set_int(STR("NewState"), p.move == 3 ? 2 : 1).set_bool(STR("bForce"), true).invoke();   // ALS: 1 on the ground, 2 in the air
    }
    // The game's own pose for a rope or a wall comes from the linked blueprints. If they don't keep what they are given, the plain animation is played instead.
    const bool hangs = p.montage.find("|hang|") != std::string::npos;
    if (hangs && (s.now - special_since < 0.15 || links_kept > 4 * links_lost)) {
        if (!playing.empty()) { proto::PilotState none = p; none.montage.clear(); show_montage(anim, none); }
        give_root_back(anim);
        return;
    }
    // These carry the way from the hero's middle to the rope in their root: played as a montage it was taken out, and Gustave hung an arm's length beside
    // the rope (build 136 test). So nothing is taken out of the root meanwhile.
    if (hangs && root_mode < 0) { root_mode = static_cast<int>(ue::get_int(anim, STR("RootMotionMode"), 3)); ue::set_int(anim, STR("RootMotionMode"), 0); }
    else if (!hangs) give_root_back(anim);
    if (!p.montage.empty() || !playing.empty()) show_montage(anim, p);
}

void Shown::give_root_back(UObject* anim)
{
    if (root_mode >= 0) ue::set_int(anim, STR("RootMotionMode"), root_mode);
    root_mode = -1;
}

} // namespace e33::explore::detail::pose
