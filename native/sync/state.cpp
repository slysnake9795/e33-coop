#include "state.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

#include "../common/jsonlog.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../common/hero_skills.hpp"
#include "hero_skills.hpp"

using RC::Unreal::UObject;

namespace e33::sync {

namespace {

bool same_buff(const proto::BuffState& a, const proto::BuffState& b)
{
    return a.cls == b.cls && a.stacks == b.stacks && a.turns == b.turns && a.permanent == b.permanent;
}

// Source et champs propres en dernier : l'ordre haché (classe, cumuls, durée) ne change pas.
bool buff_less(const proto::BuffState& a, const proto::BuffState& b)
{
    const auto ka = std::tie(a.cls, a.stacks, a.turns, a.permanent), kb = std::tie(b.cls, b.stacks, b.turns, b.permanent);
    if (ka != kb) return ka < kb;
    const auto sa = std::pair(static_cast<int>(a.source.kind), a.source.spot), sb = std::pair(static_cast<int>(b.source.kind), b.source.spot);
    if (sa != sb) return sa < sb;
    return std::lexicographical_compare(a.fields.begin(), a.fields.end(), b.fields.begin(), b.fields.end(),
                                        [](const proto::MechField& x, const proto::MechField& y) { return std::tie(x.name, x.value) < std::tie(y.name, y.value); });
}

bool same_source(const proto::BuffState& a, const proto::BuffState& b)
{
    if (a.source.spot == proto::kAutoSpot || b.source.spot == proto::kAutoSpot) return true;   // inconnue d'un côté : pas comparable
    return a.source.kind == b.source.kind && a.source.spot == b.source.spot;
}

// Décimaux (« ~ », en millièmes) : même valeur à un millième près.
bool same_fields(const std::vector<proto::MechField>& a, const std::vector<proto::MechField>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].name != b[i].name) return false;
        const int64_t tolerance = a[i].name.ends_with("~") ? 1 : 0;
        if (std::abs(a[i].value - b[i].value) > tolerance) return false;
    }
    return true;
}

bool same_details(const std::vector<proto::BuffState>& a, const std::vector<proto::BuffState>& b)
{
    if (a.size() != b.size()) return true;   // liste différente : déjà vue par ailleurs
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].cls == b[i].cls && !(same_source(a[i], b[i]) && same_fields(a[i].fields, b[i].fields))) return false;
    return true;
}

const char* const kForetell = "BP_BattleBuff_Foretell_C";

proto::BuffState buff_state(const game::Buff& b)
{
    proto::BuffState x{b.cls, b.stacks, b.turns, b.permanent};
    if (UObject* src = game::buff_source(b.instance)) x.source = unit_of(src);
    if (b.cls == kForetell) return x;   // compared by its number; what its own fields mean isn't known
    for (auto& [name, value] : game::buff_fields(b.instance)) if (x.fields.size() < proto::kMaxBuffFields) x.fields.push_back({name, value});
    return x;
}

std::string unit_key(const proto::Unit& u) { return std::string(u.kind == proto::ActorKind::Hero ? "H" : "E") + std::to_string(u.spot); }

const proto::UnitState* find(const proto::StateSync& st, const proto::Unit& u)
{
    for (auto& x : st.units) if (x.unit.kind == u.kind && x.unit.spot == u.spot) return &x;
    return nullptr;
}

bool same_mech(const std::vector<proto::MechField>& a, const std::vector<proto::MechField>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (a[i].name != b[i].name || a[i].value != b[i].value) return false;
    return true;
}

// État propre d'un ennemi (phase d'un boss, compteurs d'attaque…) : comparé seulement si les deux côtés l'envoient.
bool mech_compared(const proto::UnitState& local, const proto::UnitState& host)
{
    return host.unit.kind == proto::ActorKind::Hero || (!local.mech.empty() && !host.mech.empty()) || !hero_skills::same_shared(local.mech, host.mech);
}

// Champs de a absents de b ou de valeur différente (log court).
std::string mech_str(const std::vector<proto::MechField>& a, const std::vector<proto::MechField>& b)
{
    std::string s;
    for (auto& f : a) {
        auto it = std::find_if(b.begin(), b.end(), [&](const proto::MechField& g) { return g.name == f.name; });
        if (it != b.end() && it->value == f.value) continue;
        s += (s.empty() ? "" : " ") + f.name + "=" + std::to_string(f.value);
    }
    return s;
}

// Zones de visée libre (D37). Comparées sur « collision active ou non » de chaque forme : le mode exact (requête,
// physique…) ne dit rien de plus sur l'état de la zone et n'est remis que par la réparation.
bool same_parts(const std::vector<proto::PartState>& a, const std::vector<proto::PartState>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].present != b[i].present || a[i].coll.size() != b[i].coll.size()) return false;
        for (size_t k = 0; k < a[i].coll.size(); ++k) if ((a[i].coll[k] != 0) != (b[i].coll[k] != 0)) return false;
    }
    return true;
}

// ECollisionEnabled d'une forme ; -1 si illisible.
int collision_of(UObject* shape)
{
    ue::Call c(shape, STR("GetCollisionEnabled"));
    if (!c || !c.invoke()) return -1;
    return static_cast<int>(c.out_int(STR("ReturnValue"), -1));
}

// Zones de visée libre d'un combattant : FreeAimTargetParts (BP_FreeAimTargetPart_C), formes = ValidChildren.
// La zone n'a aucun compteur ni PV propre (dump 2026-10-18) ; le jeu lit son état par la collision de ses formes
// (DEBUG_GetColor -> K2_IsCollisionEnabled) et la coupe par DisablePartsCollisions. Classe inattendue : zone absente.
std::vector<proto::PartState> read_parts(UObject* ch)
{
    std::vector<proto::PartState> out;
    if (!ch) return out;
    const auto parts = ue::get_object_array(ch, STR("FreeAimTargetParts"));
    for (size_t i = 0; i < parts.size() && i < proto::kMaxParts; ++i) {
        proto::PartState p;
        UObject* part = parts[i];
        if (part && ue::is_a(part, STR("BP_FreeAimTargetPart_C"))) {
            p.present = true;
            const auto shapes = ue::get_object_array(part, STR("ValidChildren"));
            for (size_t k = 0; k < shapes.size() && k < proto::kMaxPartShapes; ++k)
                p.coll.push_back(static_cast<uint8_t>(std::clamp(collision_of(shapes[k]), 0, 5)));   // illisible = sans collision
        }
        out.push_back(std::move(p));
    }
    return out;
}

// Remet les zones de l'hôte sur un ennemi d'ici. Toutes les formes coupées chez l'hôte : fonction du jeu
// (DisablePartsCollisions) ; puis SetCollisionEnabled sur chaque forme encore différente. Les visuels propres à
// l'ennemi (boule détruite…) ne sont pas touchés.
void repair_parts(UObject* ch, const proto::UnitState& lu, const proto::UnitState& hu, RepairStats& r)
{
    const auto parts = ue::get_object_array(ch, STR("FreeAimTargetParts"));
    const size_t n = std::min<size_t>(parts.size(), proto::kMaxParts);
    auto note = [&](int index, const std::string& local, const std::string& host, const char* how, int failed) {
        log().write("coop_repair_parts", JsonObj().add("unit", unit_key(hu.unit)).add("cls", hu.cls).add("part", index).add("local", local)
                                             .add("host", host).add("how", how).add("failed", failed));
    };
    if (n != hu.parts.size() || n != lu.parts.size()) {
        ++r.failed;
        note(-1, proto::parts_str(lu.parts), proto::parts_str(hu.parts), "count", 1);
        return;
    }
    for (size_t i = 0; i < n; ++i) {
        const auto& want = hu.parts[i];
        if (same_parts({lu.parts[i]}, {want})) continue;
        ++r.parts;
        const std::string ls = proto::parts_str({lu.parts[i]}), hs = proto::parts_str({want});
        UObject* part = parts[i];
        if (!want.present || !part || !ue::is_a(part, STR("BP_FreeAimTargetPart_C"))) { ++r.failed; note(static_cast<int>(i), ls, hs, "absent", 1); continue; }
        const auto shapes = ue::get_object_array(part, STR("ValidChildren"));
        if (std::min<size_t>(shapes.size(), proto::kMaxPartShapes) != want.coll.size()) { ++r.failed; note(static_cast<int>(i), ls, hs, "shapes", 1); continue; }
        const bool all_off = std::all_of(want.coll.begin(), want.coll.end(), [](uint8_t v) { return v == 0; });
        const char* how = "set";
        if (all_off && !want.coll.empty()) {
            ue::Call c(part, STR("DisablePartsCollisions"));
            if (c && c.invoke()) how = "disable";
        }
        int failed = 0;
        for (size_t k = 0; k < want.coll.size(); ++k) {
            UObject* shape = shapes[k];
            const int cur = shape ? collision_of(shape) : -1;
            if (cur >= 0 && (cur != 0) == (want.coll[k] != 0)) continue;
            ue::Call c(shape, STR("SetCollisionEnabled"));
            if (!c) { ++failed; continue; }
            c.set_int(STR("NewType"), want.coll[k]).invoke();
            const int now = collision_of(shape);
            if (now < 0 || (now != 0) != (want.coll[k] != 0)) ++failed;
        }
        r.failed += failed;
        note(static_cast<int>(i), ls, hs, how, failed);
    }
}

// Bonus dont seul le détail diffère de l'autre liste (log court) : classe, source, champs.
std::string details_str(const std::vector<proto::BuffState>& v, const std::vector<proto::BuffState>& other)
{
    std::string s;
    for (size_t i = 0; i < v.size() && i < other.size(); ++i) {
        if (v[i].cls != other[i].cls || (same_source(v[i], other[i]) && same_fields(v[i].fields, other[i].fields))) continue;
        s += (s.empty() ? "" : " ") + v[i].cls + "@" + (v[i].source.spot == proto::kAutoSpot ? std::string("?") : unit_key(v[i].source));
        const std::string f = mech_str(v[i].fields, other[i].fields);
        if (!f.empty()) s += "{" + f + "}";
    }
    return s;
}

std::string buffs_str(const std::vector<proto::BuffState>& v)
{
    std::string s;
    for (auto& b : v) s += (s.empty() ? "" : " ") + b.cls + "x" + std::to_string(b.stacks) + "t" + std::to_string(b.turns) + (b.permanent ? "p" : "");
    return s;
}

} // namespace

namespace {
bool same_initiative(const proto::UnitState& a, const proto::UnitState& b) { return a.dead || b.dead || std::abs(a.initiative - b.initiative) < 0.05; }
}

bool initiative_differs(const proto::StateSync& local, const proto::StateSync& host)
{
    if (!local.initiative_known || !host.initiative_known) return false;
    for (auto& hu : host.units)
        if (const auto* lu = find(local, hu.unit); lu && !same_initiative(*lu, hu)) return true;
    return false;
}

bool parts_differ(const proto::StateSync& local, const proto::StateSync& host)
{
    if (!local.parts_known || !host.parts_known) return false;
    for (auto& hu : host.units) {
        if (hu.unit.kind != proto::ActorKind::Enemy || hu.dead) continue;
        const auto* lu = find(local, hu.unit);
        if (lu && !lu->dead && !same_parts(lu->parts, hu.parts)) return true;
    }
    return false;
}

bool details_differ(const proto::StateSync& local, const proto::StateSync& host)
{
    if (!local.details_known || !host.details_known) return false;
    for (auto& hu : host.units) {
        const auto* lu = find(local, hu.unit);
        if (!lu || hu.dead || lu->dead) continue;
        if (lu->engage_bonus != hu.engage_bonus || !same_details(lu->buffs, hu.buffs)) return true;
    }
    return false;
}

proto::Unit unit_of(UObject* ch)
{
    return {game::is_player(ch) ? proto::ActorKind::Hero : proto::ActorKind::Enemy, static_cast<uint8_t>(std::clamp(game::spot(ch), 0, 254))};
}

proto::StateSync snapshot(uint32_t battle_id, uint32_t turn)
{
    proto::StateSync st;
    st.battle_id = battle_id;
    st.turn = turn;
    st.parts_known = true;
    st.initiative_known = true;
    st.details_known = true;
    auto add = [&](UObject* c) {
        UObject* s = game::stats(c);
        proto::UnitState u;
        u.unit = unit_of(c);
        u.cls = game::char_class(c);
        u.hp = ue::get_double(s, STR("CurrentHP"));
        u.ap = ue::get_double(s, STR("CurrentAP"));
        u.shield = static_cast<int32_t>(ue::get_int(s, STR("CurrentShieldPoints")));
        u.break_bar = ue::get_int(s, STR("StunBreakBarCurrent"));
        u.dead = game::is_dead_fast(c);
        u.initiative = ue::get_double(s, STR("CurrentInitiative"));
        u.engage_bonus = ue::get_bool(s, STR("HasEngagementBonus"));
        if (u.unit.kind == proto::ActorKind::Hero) game::note_hero(u.unit.spot, game::hardcoded_name(c));
        for (auto& b : game::buffs(s)) {
            if (game::is_helper_buff(b)) continue;
            u.buffs.push_back(buff_state(b));
            u.buffs.back().order = static_cast<uint8_t>(std::min<size_t>(u.buffs.size() - 1, 255));   // ordre d'activation, avant le tri
            // Chemin de la classe : un client qui ne l'a jamais chargée (picto qu'il ne possède pas) la charge pour la réparation.
            if (b.instance && b.cls.rfind("BP_", 0) == 0) {
                bool known = false;
                for (auto& [c, p] : st.class_paths) known = known || c == b.cls;
                if (!known && st.class_paths.size() < 256) {
                    const std::string full = ue::full_name(b.instance->GetClassPrivate());
                    const auto sp = full.find(' ');
                    if (sp != std::string::npos) st.class_paths.emplace_back(b.cls, full.substr(sp + 1));
                }
            }
        }
        std::sort(u.buffs.begin(), u.buffs.end(), buff_less);
        if (u.unit.kind == proto::ActorKind::Hero)
            for (auto& [name, value] : game::mechanic_fields(c)) u.mech.push_back({name, value});
        else {
            u.parts = read_parts(c);   // zones de visée libre (D37)
            if (!u.dead) for (auto& [name, value] : game::enemy_shared_fields(c)) u.mech.push_back({name, value});
        }
        if (!u.dead) for (auto& [name, value] : hero_skills::shared_fields(c)) u.mech.push_back({name, value});   // co-op effects of the skills
        st.units.push_back(std::move(u));
    };
    auto heroes = game::players();
    auto foes = game::enemies();
    auto by_spot = [](UObject* a, UObject* b) { return game::spot(a) < game::spot(b); };
    std::sort(heroes.begin(), heroes.end(), by_spot);
    std::sort(foes.begin(), foes.end(), by_spot);
    for (UObject* c : heroes) add(c);
    for (UObject* c : foes) add(c);
    if (UObject* g = game::gradient_gauge()) {
        st.gradient_charges = static_cast<int32_t>(ue::get_int(g, STR("AvailableCharges")));
        st.gradient_progress = ue::get_double(g, STR("CurrentProgress"));
    }
    return st;
}

int keep_early_buffs(const proto::StateSync& local, proto::StateSync& host, const std::vector<std::pair<proto::Unit, std::string>>& fresh)
{
    int kept = 0;
    for (auto& [unit, cls] : fresh) {
        const auto* lu = find(local, unit);
        if (!lu) continue;
        for (auto& hu : host.units) {
            if (hu.unit.kind != unit.kind || hu.unit.spot != unit.spot || hu.dead != lu->dead) continue;
            auto is_cls = [&](const proto::BuffState& b) { return b.cls == cls; };
            const auto mine = std::count_if(lu->buffs.begin(), lu->buffs.end(), is_cls), theirs = std::count_if(hu.buffs.begin(), hu.buffs.end(), is_cls);
            if (mine != 1 || theirs != 0) continue;   // plusieurs instances : on ne sait pas laquelle, réparation normale
            hu.buffs.push_back(*std::find_if(lu->buffs.begin(), lu->buffs.end(), is_cls));
            std::sort(hu.buffs.begin(), hu.buffs.end(), buff_less);
            ++kept;
        }
    }
    return kept;
}

bool enemy_state_known(const proto::StateSync& st)
{
    return std::any_of(st.units.begin(), st.units.end(), [](const proto::UnitState& u) { return u.unit.kind == proto::ActorKind::Enemy && !u.dead && !u.mech.empty(); });
}

uint64_t hash(const proto::StateSync& st, proto::Unit actor, bool with_parts, bool with_enemy_state)
{
    wire::Fnv64 h;
    for (auto& u : st.units) {
        // Ennemi mort : compté comme absent. Le jeu le retire de BM.Enemies, parfois pas au même instant partout (et
        // un ennemi tué ici par la réparation d'un écart « extra » peut y rester le temps de sa mort).
        if (u.unit.kind == proto::ActorKind::Enemy && u.dead) continue;
        h.i64(static_cast<int64_t>(u.unit.kind));
        h.i64(u.unit.spot);
        h.i64(std::llround(u.hp));
        h.i64(std::llround(u.ap));
        h.i64(u.shield);
        h.i64(u.break_bar);
        h.i64(u.dead ? 1 : 0);
        h.i64(static_cast<int64_t>(u.buffs.size()));
        for (auto& b : u.buffs) { h.str(b.cls); h.i64(b.stacks); h.i64(b.turns); h.i64(b.permanent ? 1 : 0); }
        if (u.unit.kind == proto::ActorKind::Hero || with_enemy_state) {
            h.i64(static_cast<int64_t>(u.mech.size()));
            for (auto& f : u.mech) { h.str(f.name); h.i64(f.value); }
        } else h.i64(0);   // hash d'avant le partage de l'état des ennemis
        if (with_parts && u.unit.kind == proto::ActorKind::Enemy) {   // D37 : collision active ou non, forme par forme
            h.i64(static_cast<int64_t>(u.parts.size()));
            for (auto& p : u.parts) {
                h.i64(p.present ? 1 : 0);
                h.i64(static_cast<int64_t>(p.coll.size()));
                for (auto v : p.coll) h.i64(v != 0 ? 1 : 0);
            }
        }
    }
    h.i64(st.gradient_charges);
    h.i64(std::llround(st.gradient_progress * 1000));
    h.i64(static_cast<int64_t>(actor.kind));
    h.i64(actor.spot);
    return h.value();
}

std::string diff(const proto::StateSync& local, const proto::StateSync& host)
{
    std::string out = "[";
    auto item = [&](const std::string& unit, const std::string& field, const std::string& l, const std::string& r) {
        if (out.size() > 1) out += ",";
        out += JsonObj().add("u", unit).add("f", field).add("local", l).add("host", r).str();
    };
    auto num = [](double v) { char b[32]; std::snprintf(b, sizeof b, "%.2f", v); return std::string(b); };
    for (auto& hu : host.units) {
        const auto* lu = find(local, hu.unit);
        const std::string k = unit_key(hu.unit) + ":" + hu.cls;
        if (!lu) { if (!(hu.unit.kind == proto::ActorKind::Enemy && hu.dead)) item(k, "missing", "-", "present"); continue; }
        if (hu.unit.kind == proto::ActorKind::Enemy && hu.dead && lu->dead) continue;   // ennemi mort des deux côtés : hors hash
        if (std::llround(lu->hp) != std::llround(hu.hp)) item(k, "hp", num(lu->hp), num(hu.hp));
        if (std::llround(lu->ap) != std::llround(hu.ap)) item(k, "ap", num(lu->ap), num(hu.ap));
        if (lu->shield != hu.shield) item(k, "shield", std::to_string(lu->shield), std::to_string(hu.shield));
        if (lu->break_bar != hu.break_bar) item(k, "break", std::to_string(lu->break_bar), std::to_string(hu.break_bar));
        if (lu->dead != hu.dead) item(k, "dead", lu->dead ? "1" : "0", hu.dead ? "1" : "0");
        bool buffs_equal = lu->buffs.size() == hu.buffs.size();
        for (size_t i = 0; buffs_equal && i < hu.buffs.size(); ++i) buffs_equal = same_buff(lu->buffs[i], hu.buffs[i]);
        if (!buffs_equal) item(k, "buffs", buffs_str(lu->buffs), buffs_str(hu.buffs));
        else if (local.details_known && host.details_known && !same_details(lu->buffs, hu.buffs)) item(k, "buff_details", details_str(lu->buffs, hu.buffs), details_str(hu.buffs, lu->buffs));
        if (local.initiative_known && host.initiative_known && !same_initiative(*lu, hu)) item(k, "initiative", num(lu->initiative), num(hu.initiative));
        if (local.details_known && host.details_known && lu->engage_bonus != hu.engage_bonus) item(k, "engage_bonus", lu->engage_bonus ? "1" : "0", hu.engage_bonus ? "1" : "0");
        if (mech_compared(*lu, hu) && !same_mech(lu->mech, hu.mech)) item(k, "mech", mech_str(lu->mech, hu.mech), mech_str(hu.mech, lu->mech));
        if (local.parts_known && host.parts_known && hu.unit.kind == proto::ActorKind::Enemy && !same_parts(lu->parts, hu.parts))
            item(k, "parts", proto::parts_str(lu->parts), proto::parts_str(hu.parts));
    }
    for (auto& lu : local.units)
        if (!find(host, lu.unit) && !(lu.unit.kind == proto::ActorKind::Enemy && lu.dead)) item(unit_key(lu.unit) + ":" + lu.cls, "extra", "present", "-");
    if (local.gradient_charges != host.gradient_charges || std::llround(local.gradient_progress * 1000) != std::llround(host.gradient_progress * 1000))
        item("gradient", "gauge", std::to_string(local.gradient_charges) + "/" + num(local.gradient_progress),
             std::to_string(host.gradient_charges) + "/" + num(host.gradient_progress));
    return out + "]";
}

namespace {

// Héros expulsé du combat d'un seul côté (Renoir en « efface » un ; il quitte les listes du jeu sans être mort). Même
// opération que le jeu ici : expulsion ou réintégration. Avant ce correctif l'écart restait jusqu'à la fin du combat.
bool repair_party(const proto::StateSync& local, const proto::StateSync& host, RepairStats& r)
{
    auto heroes = [](const proto::StateSync& st) { return std::count_if(st.units.begin(), st.units.end(), [](const proto::UnitState& u) { return u.unit.kind == proto::ActorKind::Hero; }); };
    if (heroes(host) == 0 || heroes(local) == 0) return false;   // combat en train de finir d'un côté
    bool changed = false;
    auto apply = [&](const proto::UnitState& u, bool kick) {
        std::string how;
        const bool ok = kick ? game::kick_hero(game::find_unit(true, u.unit.spot), how) : game::reintegrate_hero(u.unit.spot, u.cls, how);
        log().write("coop_repair_party", JsonObj().add("unit", unit_key(u.unit)).add("cls", u.cls).add("what", kick ? "kick" : "reintegrate").add("ok", ok).add("how", how), host.turn);
        ++r.party;
        if (kick && !ok) ++r.failed;   // absent ici : compté plus bas
        changed = true;
    };
    // Retours d'abord : le jeu finit le combat s'il ne reste plus personne.
    for (auto& hu : host.units) if (hu.unit.kind == proto::ActorKind::Hero && !find(local, hu.unit)) apply(hu, false);
    for (auto& lu : local.units) if (lu.unit.kind == proto::ActorKind::Hero && !find(host, lu.unit)) apply(lu, true);
    return changed;
}

}

RepairStats repair(const proto::StateSync& before, const proto::StateSync& host, bool values_only)
{
    for (auto& [c, p] : host.class_paths) game::note_class_path(c, p);   // classes de buff à charger si absentes ici
    RepairStats r;
    const proto::StateSync local = !values_only && repair_party(before, host, r) ? snapshot(before.battle_id, before.turn) : before;
    for (auto& hu : host.units) {
        const auto* lu = find(local, hu.unit);
        UObject* ch = game::find_unit(hu.unit.kind == proto::ActorKind::Hero, hu.unit.spot);
        UObject* st = game::stats(ch);
        if (!lu && hu.unit.kind == proto::ActorKind::Enemy && hu.dead) continue;   // déjà retiré ici : rien à faire
        if (!lu || !st) { ++r.failed; continue; }
        if (hu.unit.kind == proto::ActorKind::Enemy && hu.dead && lu->dead) continue;
        if (lu->dead != hu.dead && !values_only) {
            ++r.death;
            if (hu.dead) {
                ue::Call c(st, STR("SetDead"));
                if (!c || !c.invoke()) ++r.failed;
            } else {
                ue::Call c(st, STR("Resurrect"));
                if (!c) ++r.failed;
                else c.set_double(STR("HP Amount"), hu.hp).set_object(STR("SourceCharacter"), nullptr).invoke();
            }
        }
        if (std::llround(lu->hp) != std::llround(hu.hp)) { ++r.hp; ue::set_double(st, STR("CurrentHP"), hu.hp); }
        if (std::llround(lu->ap) != std::llround(hu.ap)) { ++r.ap; ue::set_double(st, STR("CurrentAP"), hu.ap); }
        if (local.initiative_known && host.initiative_known && !same_initiative(*lu, hu)) { ++r.initiative; ue::set_double(st, STR("CurrentInitiative"), hu.initiative); }
        if (local.details_known && host.details_known && lu->engage_bonus != hu.engage_bonus) { ++r.initiative; ue::set_bool(st, STR("HasEngagementBonus"), hu.engage_bonus); }
        if (lu->shield != hu.shield) {
            ++r.shield;
            ue::Call c(st, STR("SetCurrentShieldPoints"));
            if (c) c.set_int(STR("NewValue"), hu.shield).set_string(STR("DebugReason"), STR("E33Coop resync")).invoke();
            else ue::set_int(st, STR("CurrentShieldPoints"), hu.shield);
        }
        if (mech_compared(*lu, hu) && !same_mech(lu->mech, hu.mech)) {
            const bool hero = hu.unit.kind == proto::ActorKind::Hero;
            std::vector<std::pair<std::string, int64_t>> want;
            for (auto& f : hu.mech) if (!hero_skills::is_shared(f.name)) want.emplace_back(f.name, f.value);
            if (!hero_skills::same_shared(lu->mech, hu.mech)) {
                ++r.shared;
                std::vector<std::pair<std::string, int64_t>> ours;
                for (auto& f : hero_skills::shared_only(hu.mech)) ours.emplace_back(f.name, f.value);
                hero_skills::set_shared(ch, ours);
            }
            int failed = 0;
            // Ennemi : la réparation des PV ne déclenche pas le changement de phase du jeu (il part d'un coup reçu) ; sans
            // ces champs, un boss changeait d'attaques sur un seul PC (Sakapatate ultime, 2 coups d'un côté, 7 de l'autre).
            if (hero) r.mech += game::set_mechanic_fields(ch, want, failed);
            else r.enemy += game::set_enemy_fields(ch, want, failed);
            r.failed += failed;
        }
        if (!values_only && local.parts_known && host.parts_known && hu.unit.kind == proto::ActorKind::Enemy && !hu.dead && !same_parts(lu->parts, hu.parts))
            repair_parts(ch, *lu, hu, r);
        if (lu->break_bar != hu.break_bar) {
            ++r.breakbar;
            ue::Call c(st, STR("SetCurrentBreakBarDamage"));
            if (c) c.set_int(STR("NewValue"), hu.break_bar).set_object(STR("SourceCharacter"), nullptr).set_string(STR("Reason"), STR("E33Coop resync")).invoke();
            else ue::set_int(st, STR("StunBreakBarCurrent"), hu.break_bar);
        }
        // Buffs : par classe, on apparie les instances (triées), on corrige piles et durées, on retire les
        // instances en trop et on crée celles qui manquent.
        bool buffs_equal = lu->buffs.size() == hu.buffs.size();
        for (size_t i = 0; buffs_equal && i < hu.buffs.size(); ++i) buffs_equal = same_buff(lu->buffs[i], hu.buffs[i]);
        const bool details = local.details_known && host.details_known;
        if (buffs_equal && (!details || same_details(lu->buffs, hu.buffs))) continue;
        struct Mine { game::Buff buff; proto::BuffState state; };
        std::map<std::string, std::vector<Mine>> mine;
        for (auto& b : game::buffs(st)) if (!game::is_helper_buff(b)) mine[b.cls].push_back({b, buff_state(b)});
        auto source_stats = [](const proto::BuffState& b) -> UObject* {
            return b.source.spot == proto::kAutoSpot ? nullptr : game::stats(game::find_unit(b.source.kind == proto::ActorKind::Hero, b.source.spot));
        };
        auto set_fields = [&](UObject* inst, const proto::BuffState& w) {
            if (w.cls == kForetell) return;   // not sent (buff_state)
            if (w.fields.size() >= proto::kMaxBuffFields) return;   // liste coupée : un champ absent n'est pas forcément à sa valeur par défaut
            std::vector<std::pair<std::string, int64_t>> fields;
            for (auto& f : w.fields) fields.emplace_back(f.name, f.value);
            r.details += game::set_buff_fields(inst, fields, r.failed);
        };
        std::map<std::string, std::vector<proto::BuffState>> want;
        for (auto& b : hu.buffs) want[b.cls].push_back(b);
        for (auto& [cls, list] : mine) {
            auto& w = want[cls];
            std::sort(list.begin(), list.end(), [](const Mine& a, const Mine& b) { return buff_less(a.state, b.state); });
            for (size_t i = 0; i < list.size(); ++i) {
                UObject* inst = list[i].buff.instance;
                const proto::BuffState& m = list[i].state;
                if (i < w.size()) {
                    if (m.stacks != w[i].stacks) { ue::set_int(inst, STR("StackCount"), w[i].stacks); ++r.buffs; }
                    if (m.turns != w[i].turns) { ue::set_int(inst, STR("TurnDuration"), w[i].turns); ++r.buffs; }
                    if (m.permanent != w[i].permanent) { ue::set_bool(inst, STR("IsPermanent"), w[i].permanent); ++r.buffs; }
                    if (details && !same_source(m, w[i])) if (UObject* src = source_stats(w[i])) { game::set_buff_source(inst, src); ++r.details; }
                    if (details && !same_fields(m.fields, w[i].fields)) set_fields(inst, w[i]);
                } else {
                    ++r.buffs;
                    if (!game::remove_buff(st, inst)) ++r.failed;
                }
            }
        }
        for (auto& [cls, w] : want) {
            const size_t have = mine.count(cls) ? mine[cls].size() : 0;
            for (size_t i = have; i < w.size(); ++i) {
                ++r.buffs;
                std::string err;
                UObject* made = nullptr;
                if (!game::add_buff(st, cls, w[i].stacks, w[i].turns, w[i].permanent, err, details ? source_stats(w[i]) : nullptr, &made)) {
                    ++r.failed;
                    log().write("coop_repair_error", JsonObj().add("what", err).add("unit", unit_key(hu.unit)));
                } else if (details) set_fields(made, w[i]);
            }
        }
    }
    // Ennemi vivant ici, absent chez l'hôte : l'hôte l'a tué (le jeu retire les morts de BM.Enemies). Mis à mort ici aussi,
    // sinon le combat continue ici après la victoire de l'hôte (Lancelier, essai à deux PC du 2026-10-22). Réparation
    // faite au début d'un tour, comme celle des morts de héros (SetDead). Héros : voir repair_party.
    if (!values_only) for (auto& lu : local.units) {
        if (lu.unit.kind != proto::ActorKind::Enemy || lu.dead || find(host, lu.unit)) continue;
        ++r.death;
        if (!game::kill_unit(game::find_unit(false, lu.unit.spot))) ++r.failed;
    }
    // Ordre des tours affiché : recalculé par le jeu depuis les initiatives remises (et la vitesse : Slow, Rush…).
    if (r.initiative || r.party || r.buffs) {
        ue::Call c(game::battle_manager(), STR("UpdateCharacterNextTurns"));
        if (c) c.invoke();
    }
    if (local.gradient_charges != host.gradient_charges || std::llround(local.gradient_progress * 1000) != std::llround(host.gradient_progress * 1000)) {
        ++r.gradient;
        ue::Call c(game::gradient_gauge(), STR("SetCurrentGradientGauge"));
        if (!c) ++r.failed;
        else c.set_int(STR("NewCharges"), host.gradient_charges).set_double(STR("NewProgress"), host.gradient_progress).set_string(STR("Reason"), STR("E33Coop resync")).invoke();
    }
    return r;
}

std::string repair_json(const RepairStats& r)
{
    return JsonObj().add("hp", r.hp).add("ap", r.ap).add("shield", r.shield).add("break", r.breakbar).add("death", r.death)
        .add("buffs", r.buffs).add("details", r.details).add("mech", r.mech).add("shared", r.shared).add("enemy", r.enemy).add("gradient", r.gradient).add("parts", r.parts).add("party", r.party).add("initiative", r.initiative).add("failed", r.failed).str();
}

} // namespace e33::sync
