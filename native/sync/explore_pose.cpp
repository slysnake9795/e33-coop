// What a hero is doing besides walking (climbing a rope or holds, pulling up on a ledge, a grapple, a strike), told to the other players and shown on
// the body that stands for that hero there (explore_own.cpp).
//
// The hero of the game (BP_jRPG_Character_World_C) has a climbing component and the grapple; the followers' bodies have neither, but the same kind of
// skeleton animation (ALS). So the moves aren't started again on the body: it is placed where the player is, and gets
//  - the montage that plays on the hero (GetCurrentMontage), at the same point and pace,
//  - the state of the character (MovementState, MovementAction: ALS picks the ledge pose from them),
//  - the variables of the animation blueprint whose name speaks of climbing, ropes, grapples or ledges.
#include "explore_internal.hpp"

#include <Unreal/Property/FEnumProperty.hpp>

namespace e33::explore::detail::pose {

using namespace RC::Unreal;

namespace {


struct Field { std::string name; FProperty* p; char kind; };   // kind: b bool, i whole number or enum, f float, d double, v three doubles

constexpr const char* kSpeaksOf[] = {"climb", "rope", "grap", "hook", "ledge", "mantl", "ladder", "swing", "hang"};
constexpr size_t kMaxText = 480;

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
    UObject* o = ue::find_object(ue::from_utf8(path).c_str());
    if (o && !ue::is_a(o, STR("AnimMontage")) && ue::short_name(o->GetClassPrivate()) != "AnimMontage") o = nullptr;
    if (!o) { bump("own_pose_unknown"); log().write("own_pose_unknown", JsonObj().add("montage", path)); }
    known[path] = {o, s.now};
    return o;
}

std::string shorter(const std::string& path) { const size_t dot = path.find_last_of('.'); return dot == std::string::npos ? path : path.substr(dot + 1); }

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

} // namespace

bool special(const proto::PilotState& p)
{
    return p.move == 0 || (p.move >= 4 && p.move != proto::kMoveUnknown) || (p.flags & proto::kPilotAttached);
}

void read(UObject* pawn, proto::PilotState& m)
{
    if (!own::on() || !pawn || (m.flags & (proto::kPilotWorldMap | proto::kPilotMount)) || own::scene_on_here()) return;
    UObject* anim = anim_of(pawn);
    if (ue::Call c(pawn, STR("GetCurrentMontage")); c && c.invoke())
        if (UObject* montage = c.out_object(STR("ReturnValue"))) {
            const std::string name = ue::full_name(montage);   // "AnimMontage /Game/...": the path is what comes after the class
            const size_t sp = name.find(' ');
            m.montage = sp == std::string::npos ? name : name.substr(sp + 1);
            if (m.montage.size() > 200) m.montage.clear();
            else {
                m.montage_pos = static_cast<float>(ask_montage(anim, STR("Montage_GetPosition"), montage, 0));
                m.montage_rate = static_cast<float>(ask_montage(anim, STR("Montage_GetPlayRate"), montage, 1));
            }
        }
    if (special(m)) {
        for (const wchar_t* f : {STR("MovementState"), STR("MovementAction")})
            m.pose += "@" + ue::to_utf8(f) + "=" + std::to_string(ue::get_int(pawn, f)) + ";";
        if (anim) for (const auto& f : fields(anim, false)) {
            const std::string v = text_of(anim, f);
            if (v == "0" || v == "0,0,0") continue;
            if (m.pose.size() + f.name.size() + v.size() + 2 > kMaxText) break;
            m.pose += f.name + "=" + v + ";";
        }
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
}

void Shown::show_montage(UObject* anim, const proto::PilotState& p)
{
    UObject* m = p.montage.empty() ? nullptr : montage_at(p.montage);
    if (!m) {
        if (!playing.empty()) {
            if (UObject* old = montage_at(playing)) {
                ue::Call c(anim, STR("Montage_Stop"));
                if (c) c.set_real(STR("InBlendOutTime"), 0.2).set_object(STR("Montage"), old).invoke();
            }
            playing.clear();
        }
        return;
    }
    const double rate = std::clamp(std::isfinite(p.montage_rate) ? static_cast<double>(p.montage_rate) : 1.0, -5.0, 5.0);
    const double pos = std::isfinite(p.montage_pos) ? std::max(0.0, static_cast<double>(p.montage_pos)) : 0.0;
    bool active = false;
    if (ue::Call c(anim, STR("Montage_IsActive")); playing == p.montage && c && c.set_object(STR("Montage"), m).invoke()) active = c.out_bool(STR("ReturnValue"));
    if (!active) {
        if (playing == p.montage && s.now < again_at) return;   // it was cut off on this body: tried again, not every frame
        ue::Call c(anim, STR("Montage_Play"));
        const bool ok = c && c.set_object(STR("MontageToPlay"), m).set_real(STR("InPlayRate"), rate == 0 ? 1.0 : rate).set_real(STR("InTimeToStartMontageAt"), pos)
                                 .set_bool(STR("bStopAllMontages"), true).invoke();
        const double length = ok ? c.out_double(STR("ReturnValue"), 0) : 0;
        if (playing != p.montage) {
            bump(length > 0 ? "own_poses_played" : "own_pose_errors");
            log().write("own_pose", JsonObj().add("montage", shorter(p.montage)).add("ok", length > 0).add("pos", pos).add("rate", rate));
        }
        playing = p.montage;
        set_rate = rate == 0 ? 1.0 : rate;
        again_at = s.now + 0.5;
        seen_pos = pos;
        seen_at = s.now;
    }
    if (rate != set_rate) {
        if (ue::Call c(anim, STR("Montage_SetPlayRate")); c) c.set_object(STR("Montage"), m).set_real(STR("NewPlayRate"), rate).invoke();
        set_rate = rate;
    }
    if (p.seq != seen_seq) { seen_seq = p.seq; seen_pos = pos; seen_at = s.now; }
    const double want = seen_pos + (s.now - seen_at) * rate, is = ask_montage(anim, STR("Montage_GetPosition"), m, want);
    if (std::fabs(want - is) > 0.25 && s.now >= again_at) {   // it goes round in a loop, or jumped to another part
        again_at = s.now + 0.3;
        if (ue::Call c(anim, STR("Montage_SetPosition")); c) c.set_object(STR("Montage"), m).set_real(STR("NewPosition"), std::max(0.0, want)).invoke();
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
    if (!p.montage.empty() || !playing.empty()) show_montage(anim, p);
    if (special(p)) { posed = true; show_state(pawn, anim, p); }
    else if (posed) {
        posed = false;
        for (const auto& f : fields(anim, false)) if (const auto it = before.find(f.name); it != before.end()) set_text(anim, f, it->second);
        before.clear();
        pose_text.clear();
        pose_now.clear();
        if (ue::Call c(pawn, STR("SetMovementAction")); c) c.set_int(STR("NewAction"), 0).set_bool(STR("bForce"), true).invoke();
        if (ue::Call c(pawn, STR("SetMovementState")); c) c.set_int(STR("NewState"), p.move == 3 ? 2 : 1).set_bool(STR("bForce"), true).invoke();   // ALS: 1 on the ground, 2 in the air
    }
}

} // namespace e33::explore::detail::pose
