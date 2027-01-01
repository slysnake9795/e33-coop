#include "builds.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "../common/jsonlog.hpp"
#include "../common/prof.hpp"
#include "../hooks/game.hpp"
#include "../hooks/log.hpp"
#include "../hooks/ue.hpp"
#include "../ui/ui.hpp"
#include "coop_internal.hpp"
#include "explore.hpp"

using RC::Unreal::UObject;

namespace e33::builds {

namespace {

constexpr double kCheckPeriod = 2.0;
constexpr const wchar_t* kOutSlot = L"e33coop/build_out";
constexpr const wchar_t* kInSlot = L"e33coop/build_in";

uint64_t fnv64(const std::vector<uint8_t>& b)
{
    uint64_t h = 1469598103934665603ull;
    for (uint8_t x : b) { h ^= x; h *= 1099511628211ull; }
    return h;
}

struct Inbound {
    proto::BuildOffer offer;
    uint8_t from = 0;
    std::vector<uint8_t> data;
    uint32_t received = 0;
};

struct S {
    bool host = false;
    bool active = false;
    Net net;
    uint8_t me = 0;
    double now = 0;
    double next_check = 0;
    std::map<std::string, uint64_t> baseline;     // empreinte connue (dernier état accepté) par personnage
    bool have_baseline = false;
    std::map<std::string, game::Worn> worn;       // what each hero wears in that accepted state
    std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> kept;   // each hero's accepted state, to undo a change
    bool menu = false, menu_seen = false;         // a menu is open now / was open since the last check
    bool check_now = false;                       // a menu was just closed: what changed goes out at once
    double menu_at = -100, next_menu_look = 0, last_check = -1;
    bool fought = false;                          // a fight since the last check: points of a new level are no change made in a menu
    uint32_t next_xfer = 1;
    std::map<uint32_t, Inbound> inbound;
} s;

void bump(const char* c, int n = 1) { if (s.net.bump) s.net.bump(c, n); }

bool can_check()
{
    return game::controller() && !game::in_battle() && !game::map_change_in_progress() && game::explore_pawn() && !menu_open();
}

struct Now { uint64_t hash = 0; game::Worn worn; };

std::map<std::string, Now> current_builds()
{
    std::map<std::string, Now> out;
    for (const auto& n : game::character_names()) {
        Now b;
        if (game::character_build(n, b.hash, nullptr, &b.worn)) out[n] = std::move(b);
    }
    return out;
}

std::string owner_name(const std::string& hero) { return s.net.name_of ? s.net.name_of(s.net.owner_of(hero)) : std::string(); }

// Envoie un état (blob de tous les personnages, noms à appliquer) : hôte -> to (0xFF = tous), client -> hôte.
void send_offer(const std::vector<uint8_t>& blob, const std::vector<std::string>& names, bool authoritative, const std::string& reason, uint8_t to = 0xFF)
{
    proto::BuildOffer o;
    o.xfer = (static_cast<uint32_t>(s.me) << 24) | s.next_xfer++;
    o.origin = s.me;
    o.authoritative = authoritative;
    o.size = static_cast<uint32_t>(blob.size());
    o.hash = fnv64(blob);
    o.reason = reason;
    for (auto& n : names) { uint64_t h = 0; game::character_build(n, h); o.names.push_back({n, h}); }
    std::vector<proto::Message> msgs{o};
    for (uint32_t off = 0; off < blob.size(); off += proto::kMaxChunk) {
        proto::BuildChunk c;
        c.xfer = o.xfer;
        c.offset = off;
        c.data.assign(blob.begin() + off, blob.begin() + off + std::min<size_t>(proto::kMaxChunk, blob.size() - off));
        msgs.push_back(c);
    }
    for (auto& m : msgs) {
        if (!s.host) s.net.publish(m);
        else if (to == 0xFF) s.net.publish(m);
        else s.net.send_to(to, m);
    }
    // Copie dans le dossier du run (données de test, jamais versionnées).
    if (!launch_args().run_dir.empty()) {
        std::ofstream f(std::filesystem::path(launch_args().run_dir) / (L"build-" + std::to_wstring(o.xfer) + L".sav"), std::ios::binary);
        f.write(reinterpret_cast<const char*>(blob.data()), static_cast<std::streamsize>(blob.size()));
    }
    std::string ns;
    for (auto& n : names) ns += (ns.empty() ? "" : ",") + n;
    bump(authoritative ? "build_offers_authoritative" : "build_offers_sent");
    log().write("coop_build_offer", JsonObj().add("xfer", o.xfer).add("names", ns).add("authoritative", authoritative).add("reason", reason)
                                        .add("size", static_cast<int64_t>(blob.size())).add("to", static_cast<int>(to)));
}

bool make_blob(std::vector<uint8_t>& blob)
{
    std::string err;
    if (game::make_characters_blob(kOutSlot, blob, err)) return true;
    bump("build_errors");
    log().write("coop_build_error", JsonObj().add("what", "make blob: " + err));
    return false;
}

// This is the hero's accepted state from now on.
void accept(const std::string& name, const Now& now, const std::shared_ptr<const std::vector<uint8_t>>& blob)
{
    s.baseline[name] = now.hash;
    s.worn[name] = now.worn;
    if (blob) s.kept[name] = blob;
}

void accept_all(const std::vector<std::string>& names, const std::map<std::string, Now>& cur)
{
    std::vector<uint8_t> blob;
    std::shared_ptr<const std::vector<uint8_t>> kept;
    if (!names.empty() && make_blob(blob)) kept = std::make_shared<const std::vector<uint8_t>>(std::move(blob));
    for (auto& n : names) if (auto it = cur.find(n); it != cur.end()) accept(n, it->second, kept);
}

// Applique les personnages nommés d'un blob ; met à jour la référence.
std::vector<std::string> apply(const std::vector<uint8_t>& blob, const std::vector<proto::BuildName>& names)
{
    std::vector<std::string> want, applied;
    for (auto& n : names) want.push_back(n.name);
    std::string err;
    if (!game::apply_characters_blob(kInSlot, blob, want, applied, err)) {
        bump("build_errors");
        log().write("coop_build_error", JsonObj().add("what", "apply: " + err));
        return applied;
    }
    const auto kept = std::make_shared<const std::vector<uint8_t>>(blob);
    for (auto& n : names) {
        if (std::find(applied.begin(), applied.end(), n.name) == applied.end()) continue;
        Now now;
        if (!game::character_build(n.name, now.hash, nullptr, &now.worn)) continue;
        accept(n.name, now, kept);
        const uint64_t h = now.hash;
        if (n.hash && h != n.hash) {
            // État appliqué mais empreinte différente de l'émetteur : à surveiller (champ recalculé localement ?).
            bump("build_hash_mismatches");
            log().write("coop_build_hash_mismatch", JsonObj().add("name", n.name).add("mine", static_cast<int64_t>(h)).add("theirs", static_cast<int64_t>(n.hash)));
        }
    }
    bump("builds_applied", static_cast<int>(applied.size()));
    return applied;
}

// Back to the accepted state. false: there is none, or the game took it only in part.
using Kept = std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>>;
bool undo(const std::string& hero, const Kept& kept)
{
    const auto it = kept.find(hero);
    if (it == kept.end() || !it->second) return false;
    const auto blob = it->second;
    const uint64_t want = s.baseline[hero];
    apply(*blob, {{hero, 0}});
    const bool ok = s.baseline[hero] == want;
    bump("builds_reverted");
    log().write("coop_build_undone", JsonObj().add("name", hero).add("ok", ok));
    return ok;
}

// A weapon or a picto can be on one hero only, and the game takes it off the one who had it. So a player who puts on what the other player's hero
// wears would change that hero too. `keep`: heroes that wear afterwards what is given here. `guests`: heroes that give it back and wear in that
// place what they wore before (kept: their states from then). seen: what the guests wore when the change was found, if it has been undone in part
// since. true: something had to be given back.
bool give_back(const std::map<std::string, game::Worn>& keep, const std::map<std::string, game::Worn>& guests, const Kept& kept,
               const std::map<std::string, Now>* seen = nullptr)
{
    std::map<std::string, std::string> held;   // item -> who keeps it
    for (auto& [hero, worn] : keep) for (auto& [place, item] : worn) held[item] = hero;
    bool any = false;
    for (auto& [guest, before] : guests) {
        Now now;
        if (!game::character_build(guest, now.hash, nullptr, &now.worn)) continue;
        if (seen) if (const auto it = seen->find(guest); it != seen->end()) now.worn = it->second.worn;
        game::Worn want = now.worn;
        std::string what, whose;
        for (auto& [place, item] : now.worn) {
            const auto h = held.find(item);
            if (h == held.end()) continue;
            what = item;
            whose = h->second;
            want.erase(place);
            const auto old = before.find(place);
            if (old == before.end() || held.count(old->second)) continue;
            bool elsewhere = false;   // moved to another place in the meantime
            for (auto& [p, i] : want) if (i == old->second) elsewhere = true;
            if (!elsewhere) want[place] = old->second;
        }
        if (what.empty()) continue;
        any = true;
        bool ok = game::dress(guest, want);
        if (!ok) ok = undo(guest, kept);   // the whole change of that hero then
        bump("build_items_given_back");
        ui::toast("build_item_worn", {coop::detail::shown_hero(whose), coop::detail::shown_hero(guest)});
        log().write("coop_build_item_worn", JsonObj().add("guest", guest).add("item", what).add("worn_by", whose).add("ok", ok));
    }
    for (auto& [hero, worn] : keep) {
        Now now;
        if (game::character_build(hero, now.hash, nullptr, &now.worn) && now.worn != worn) {
            const bool ok = game::dress(hero, worn);
            log().write("coop_build_dressed_again", JsonObj().add("name", hero).add("ok", ok));
        }
    }
    return any;
}

void on_complete(Inbound& in)
{
    const auto& o = in.offer;
    if (fnv64(in.data) != o.hash) {
        bump("build_errors");
        log().write("coop_build_error", JsonObj().add("what", "hash").add("xfer", o.xfer));
        return;
    }
    std::string ns;
    for (auto& n : o.names) ns += (ns.empty() ? "" : ",") + n.name;
    if (!s.host) {
        // De l'hôte : appliqué tel quel (changement d'un autre joueur, ou annulation d'une modification d'ici).
        const auto applied = apply(in.data, o.names);
        log().write("coop_build_applied", JsonObj().add("xfer", o.xfer).add("names", ns).add("reason", o.reason).add("applied", static_cast<int64_t>(applied.size())));
        if (o.reason == "worn")
            for (auto& n : o.names) ui::toast("build_item_taken", {coop::detail::shown_hero(n.name)});
        if (o.reason == "not yours")
            for (auto& n : o.names) ui::toast("build_not_yours", {coop::detail::shown_hero(n.name), owner_name(n.name)});
        return;
    }
    // Hôte : proposition d'un client. Seuls ses propres personnages sont acceptés.
    std::vector<proto::BuildName> mine, foreign;
    for (auto& n : o.names) (s.net.owner_of(n.name) == in.from ? mine : foreign).push_back(n);
    if (!mine.empty()) {
        std::map<std::string, game::Worn> others, before;   // as they are now, not as last accepted: the host may be in a menu
        for (auto& [n, b] : current_builds()) (s.net.owner_of(n) == in.from ? before : others)[n] = b.worn;
        for (auto it = before.begin(); it != before.end();) {
            const bool changed = std::any_of(mine.begin(), mine.end(), [&](const proto::BuildName& n) { return n.name == it->first; });
            it = changed ? std::next(it) : before.erase(it);
        }
        const Kept kept = s.kept;
        const auto applied = apply(in.data, mine);
        std::vector<std::string> names(applied.begin(), applied.end());
        log().write("coop_build_accepted", JsonObj().add("from", static_cast<int>(in.from)).add("names", ns).add("applied", static_cast<int64_t>(applied.size())));
        if (!applied.empty() && give_back(others, before, kept)) {
            // Both players took the same free picto at about the same time: the host's hero keeps it. Everyone gets the result.
            accept_all(names, current_builds());
            std::vector<uint8_t> blob;
            if (make_blob(blob)) send_offer(blob, names, true, "worn");
        } else if (!applied.empty()) {
            // Rediffusé aux autres (mêmes octets), état de référence de l'hôte rafraîchi.
            proto::BuildOffer fwd = o;
            fwd.authoritative = true;
            fwd.names = mine;
            s.net.relay(fwd, in.from);
            for (uint32_t off = 0; off < in.data.size(); off += proto::kMaxChunk) {
                proto::BuildChunk c;
                c.xfer = o.xfer;
                c.offset = off;
                c.data.assign(in.data.begin() + off, in.data.begin() + off + std::min<size_t>(proto::kMaxChunk, in.data.size() - off));
                s.net.relay(c, in.from);
            }
        }
    }
    if (!foreign.empty()) {
        // Personnages d'un autre joueur : refusé, l'auteur reçoit l'état de l'hôte (sa modification est annulée).
        bump("builds_rejected", static_cast<int>(foreign.size()));
        std::vector<std::string> names;
        for (auto& n : foreign) names.push_back(n.name);
        log().write("coop_build_rejected", JsonObj().add("from", static_cast<int>(in.from)).add("count", static_cast<int64_t>(names.size())));
        std::vector<uint8_t> blob;
        if (make_blob(blob)) send_offer(blob, names, true, "not yours", in.from);
    }
}

// What changed here since the last look? Each player's changes to their own heroes go out, changes to the other player's heroes are undone.
void check_builds()
{
    auto cur = current_builds();
    if (cur.empty()) return;
    std::vector<std::string> all;
    for (auto& [n, b] : cur) all.push_back(n);
    // Points of a new level, gifts of the story: they change every hero on both PCs, nobody made them in a menu.
    const double quiet_for = s.net.last_event_age ? s.net.last_event_age() : 1e9;
    const bool by_hand = s.menu_seen || !(s.fought || (s.last_check >= 0 && quiet_for < s.now - s.last_check));
    s.menu_seen = s.menu;
    s.fought = false;
    s.last_check = s.now;
    if (!s.have_baseline) {
        accept_all(all, cur);
        s.have_baseline = true;
        log().write("coop_build_baseline", JsonObj().add("characters", static_cast<int64_t>(cur.size())));
        return;
    }
    auto changed_now = [&] {
        std::vector<std::string> out;
        for (auto& [n, b] : cur) {
            auto it = s.baseline.find(n);
            if (it == s.baseline.end() || it->second != b.hash) out.push_back(n);
        }
        return out;
    };
    std::vector<std::string> changed = changed_now();
    if (changed.empty()) return;
    bump("build_changes_detected", static_cast<int>(changed.size()));
    if (!s.net.sharing || !s.net.sharing()) {   // seul : la nouvelle référence, rien à envoyer
        accept_all(changed, cur);
        return;
    }
    std::vector<std::string> mine, foreign;
    // Un personnage qui vient de rejoindre l'équipe n'a pas d'état accepté auquel revenir, même s'il va à un autre joueur : chez l'hôte il part
    // d'ici comme état de départ.
    for (auto& n : changed) (s.net.owner_of(n) == s.me || (s.host && !s.baseline.count(n)) ? mine : foreign).push_back(n);
    std::vector<std::string> met;   // second player: a hero of the host's seen for the first time
    std::erase_if(foreign, [&](const std::string& n) { return !s.baseline.count(n) && (met.push_back(n), true); });
    accept_all(met, cur);
    // Both heroes with the same item: the game's own functions allow it (build 116 test), so the other hero shows no change then.
    bool twice = false;
    for (auto& n : mine)
        for (auto& [place, item] : cur.at(n).worn)
            for (auto& [other, b] : cur)
                if (s.net.owner_of(other) != s.me) for (auto& [p, i] : b.worn) twice = twice || i == item;
    if ((!foreign.empty() || twice) && by_hand) {
        // The other player's hero, changed in a menu here: undone at once, on both sides alike. Up to build 112 the second player kept such a change
        // on that PC alone.
        std::map<std::string, game::Worn> keep, guests;
        for (auto& [n, b] : cur) if (s.net.owner_of(n) != s.me && s.worn.count(n)) keep[n] = s.worn[n];
        for (auto& n : mine) guests[n] = s.worn.count(n) ? s.worn[n] : game::Worn{};
        int undone = 0;
        for (auto& n : foreign) undone += undo(n, Kept(s.kept)) ? 1 : 0;
        const bool item = give_back(keep, guests, Kept(s.kept), &cur);
        if (!item) for (auto& n : foreign) ui::toast("build_not_yours", {coop::detail::shown_hero(n), owner_name(n)});
        log().write("coop_build_reverted", JsonObj().add("count", undone).add("item", item).add("menu", true));
        cur = current_builds();
        mine.clear();
        std::vector<std::string> left;   // could not be undone: not tried again every two seconds
        for (auto& n : changed_now()) (s.net.owner_of(n) == s.me ? mine : left).push_back(n);
        if (!left.empty()) {
            bump("build_errors");
            log().write("coop_build_error", JsonObj().add("what", "undo: " + left.front()));
            accept_all(left, cur);
        }
    } else if (!foreign.empty()) {
        accept_all(foreign, cur);   // the same happens on the other PC, and its player's own state follows from there
        log().write("coop_build_foreign_change", JsonObj().add("count", static_cast<int64_t>(foreign.size())));
    }
    if (mine.empty()) return;
    std::vector<uint8_t> blob;
    if (!make_blob(blob)) return;
    const auto kept = std::make_shared<const std::vector<uint8_t>>(blob);
    for (auto& n : mine) accept(n, cur.at(n), kept);
    send_offer(blob, mine, s.host, "menu");
}

// Opened: what happened before counts as not made in the menu. Closed: what was changed goes out right away, before somebody starts a fight.
void menu_tick()
{
    if (game::in_battle()) s.fought = true;
    if (s.now < s.next_menu_look) return;
    s.next_menu_look = s.now + 0.2;
    if (!game::controller() || game::in_battle() || game::map_change_in_progress() || !game::explore_pawn()) { s.check_now = false; return; }
    const bool open = menu_open();
    if (open == s.menu) return;
    s.menu = open;
    s.menu_at = s.now;
    log().write("coop_unspent_points", JsonObj().add("menu", open).add("points", game::unspent_points()));   // the gold markers at a flag stay on (2027-01-01)
    if (open) {
        if (s.have_baseline && s.net.sharing && s.net.sharing()) check_builds();
        s.menu_seen = true;
    } else s.check_now = true;
}

// --- Ressources communes (D13, option 1) ---------------------------------------------------------
// Or, objets et niveaux d'équipement relevés au calme (aucun événement rejoué depuis 2 s, hors combat). Une variation
// entre deux relevés sans événement entre les deux vient d'ici (achat, amélioration, objet utilisé dans un menu) : elle
// part en EconomyDelta. L'hôte vérifie qu'elle est possible chez lui, l'applique avec les fonctions du jeu et la relaie.

struct Econ {
    std::map<std::string, int64_t> prev;
    double prev_at = -1;
    uint32_t seq = 0;
    double next = 0;
};
Econ e;

std::map<std::string, int64_t> econ_diff(const std::map<std::string, int64_t>& cur, const std::map<std::string, int64_t>& prev)
{
    std::map<std::string, int64_t> d;
    for (auto& [k, v] : cur) { auto it = prev.find(k); const int64_t p = it == prev.end() ? 0 : it->second; if (v != p) d[k] = v - p; }
    for (auto& [k, v] : prev) if (!cur.count(k) && v != 0) d[k] = -v;
    return d;
}

// Objets utilisés hors combat (élixir de chroma, objet donné à un personnage depuis le menu) : la quantité seule ne
// suffit pas, l'effet (soin) doit aussi avoir lieu chez les autres. Vu le 2026-10-25 : élixir de J2, soin absent chez
// l'hôte. L'utilisation part en clé « use:<quoi> » (au lieu de « item:<objet> » = -1) ; les autres appellent la même
// fonction du jeu, qui dépense l'objet elle-même.
struct Use { std::string what, item; double at; bool refused = false; };
std::vector<Use> g_uses;                       // utilisations d'ici dont la dépense n'est pas encore partie
std::map<std::string, int64_t> g_expect;       // dépenses attendues ici après un rejeu (dépense différée par le jeu)
double g_expect_at = -1;
std::map<std::string, int64_t> g_expect_had;   // how many there were right after the replay
constexpr double kSpendWait = 4.0;             // HealParty heals, but the game's menu takes the item, not that function: after this the mod takes it here

std::string use_item_of(const std::string& what)
{
    if (what == "heal_party") return "PartyHealConsumable";
    return what.substr(0, what.find('@'));
}

// Remplace dans d la dépense d'un objet utilisé ici par sa clé « use: ».
void convert_uses(std::map<std::string, int64_t>& d)
{
    for (auto it = g_uses.begin(); it != g_uses.end();) {
        if (s.now - it->at > 15.0) { it = g_uses.erase(it); continue; }
        auto f = d.find("item:" + it->item);
        if (f == d.end() || f->second >= 0) { ++it; continue; }
        if (++f->second == 0) d.erase(f);
        if (it->refused) {   // spent on the other player's hero: the change is undone (check_builds), the item comes back
            std::string err;
            const std::string key = "item:" + it->item;
            const bool ok = game::economy_apply(key, 1, err);
            if (ok) e.prev[key] += 1;
            log().write("coop_item_given_back", JsonObj().add("item", it->item).add("ok", ok).add("err", err));
        } else d["use:" + it->what] += 1;
        it = g_uses.erase(it);
    }
}

// Retire de d les dépenses faites ici par un rejeu (pas à renvoyer).
void drop_expected(std::map<std::string, int64_t>& d)
{
    for (auto it = g_expect.begin(); it != g_expect.end();) {
        auto f = d.find(it->first);
        if (f != d.end() && f->second < 0) {
            const int64_t take = std::max(f->second, it->second);   // deux négatifs : le plus proche de 0
            f->second -= take;
            it->second -= take;
            if (f->second == 0) d.erase(f);
        }
        if (it->second == 0) it = g_expect.erase(it); else ++it;
    }
    if (g_expect.empty() || g_expect_at < 0 || s.now - g_expect_at < kSpendWait) return;
    for (auto& [k, v] : g_expect) {
        const int64_t have = e.prev.count(k) ? e.prev[k] : 0;
        std::string err = "already gone";
        const bool ok = have >= g_expect_had[k] && have + v >= 0 && game::economy_apply(k, v, err);
        if (ok) e.prev[k] += v;
        log().write("coop_item_use_settled", JsonObj().add("item", k).add("taken", -v).add("ok", ok).add("err", err));
    }
    g_expect.clear();
    g_expect_had.clear();
}

// A rest at an expedition flag counts for both (D67). It comes as the part "rest" of an EconomyDelta, so it keeps its place among used items. Health and items
// have to wait for the end of a fight here, the enemies of the area for the end of a talk or a cutscene too.
struct Rest { bool team = false, area = false; double at = 0, ready_at = -1; uint8_t by = 0; };
Rest g_rest;

void rest_tick()
{
    if (!g_rest.team && !g_rest.area) return;
    if (!game::controller() || game::in_battle() || game::map_change_in_progress() || !game::explore_pawn()) { g_rest.ready_at = -1; return; }
    if (g_rest.ready_at < 0) g_rest.ready_at = s.now + (s.now - g_rest.at > 0.5 ? 1.0 : 0);   // after a fight or a loading screen the game may still be writing
    if (s.now < g_rest.ready_at) return;
    std::string err;
    if (g_rest.team) {
        g_rest.team = false;
        std::map<std::string, int64_t> before, after;
        game::economy_sample(before);
        const std::string was = game::team_health();
        const bool ok = game::rest_team(err);
        game::economy_sample(after);
        std::string got;
        for (auto& [k, v] : econ_diff(after, before)) got += (got.empty() ? "" : ",") + k + "=" + std::to_string(v);
        e.prev_at = -1;              // the refill is no change of this player's to send
        explore::note_event();
        bump(ok ? "rests_applied" : "rest_errors");
        log().write("coop_rest_team", JsonObj().add("by", static_cast<int>(g_rest.by)).add("waited_s", s.now - g_rest.at).add("ok", ok).add("health_before", was)
                                          .add("health", game::team_health()).add("items", got).add("err", err));
        return;
    }
    if (game::in_dialogue() || game::playing_cinematic()) return;
    g_rest.area = false;
    const int beaten = game::beaten_until_rest();
    const bool ok = game::rest_area(err);
    if (explore::shared() && !explore::enemies_here()) game::passive_world_enemies();   // the ones that are back must not hunt here either
    explore::note_event();
    if (!ok) bump("rest_errors");
    log().write("coop_rest_area", JsonObj().add("by", static_cast<int>(g_rest.by)).add("waited_s", s.now - g_rest.at).add("ok", ok).add("beaten_before", beaten)
                                      .add("beaten", game::beaten_until_rest()).add("err", err));
    ui::toast("rested", {s.net.name_of ? s.net.name_of(g_rest.by) : std::string()});
}

bool econ_apply(const proto::EconomyDelta& m, std::string& err)
{
    bool ok = true;
    for (auto& p : m.parts) {
        std::string e1;
        if (p.key == "rest") { g_rest = {true, true, s.now, -1, m.origin}; continue; }
        if (p.key.rfind("use:", 0) == 0) {
            const std::string what = p.key.substr(4), item = "item:" + use_item_of(what);
            std::map<std::string, int64_t> before, after;
            game::economy_sample(before);
            bool one = true;
            for (int64_t i = 0; i < p.delta; ++i) one = game::replay_item_use(what, e1) && one;
            game::economy_sample(after);
            const int64_t spent = (before.count(item) ? before[item] : 0) - (after.count(item) ? after[item] : 0);
            // Dépense pas encore faite par le jeu (animation ?) : à ne pas renvoyer quand elle arrivera.
            if (spent < p.delta) { g_expect[item] -= p.delta - spent; g_expect_at = s.now; g_expect_had[item] = after.count(item) ? after[item] : 0; }
            log().write("coop_item_use_replayed", JsonObj().add("what", what).add("count", p.delta).add("ok", one).add("spent", spent).add("err", e1));
            if (!one) { ok = false; err += (err.empty() ? "" : "; ") + p.key + ": " + e1; }
            continue;
        }
        if (!game::economy_apply(p.key, p.delta, e1)) { ok = false; err += (err.empty() ? "" : "; ") + p.key + ": " + e1; }
    }
    return ok;
}

void econ_resample()
{
    game::economy_sample(e.prev);
    e.prev_at = s.now;
}

// Amélioration d'arme faite ici (Curateur du camp, pendant son dialogue) : le relevé périodique ne la voit pas (un
// dialogue est un « événement », la référence est reprise après lui, amélioration comprise). Vu le 2026-10-25 : armes
// améliorées des deux côtés, aucun delta envoyé, niveau 3 chez l'hôte et 4 chez le client. On mesure donc l'économie
// juste avant et juste après la fonction du jeu, et l'écart (niveau + matériaux dépensés) part aussitôt.
std::map<std::string, int64_t> g_upgrade_before;
bool g_upgrade_open = false;

void econ_send(const std::map<std::string, int64_t>& d, const char* why)
{
    proto::EconomyDelta m;
    m.seq = ++e.seq;
    m.origin = s.me;
    m.authoritative = s.host;
    std::string ks;
    for (auto& [k, v] : d) { m.parts.push_back({k, v}); ks += (ks.empty() ? "" : ",") + k + "=" + std::to_string(v); }
    s.net.publish(m);
    bump("economy_deltas_sent");
    log().write("coop_economy_delta", JsonObj().add("seq", m.seq).add("parts", ks).add("authoritative", m.authoritative).add("why", why));
}

void econ_tick()
{
    if (s.now < e.next) return;
    if (!prof::claim_heavy("economy")) return;   // pas dans la même image qu'une autre tâche lourde
    prof::Scope p("economy");
    e.next = s.now + 2.0;
    if (!game::controller() || game::in_battle() || game::map_change_in_progress() || !game::explore_pawn()) { e.prev_at = -1; return; }
    const double age = s.net.last_event_age ? s.net.last_event_age() : 1e9;
    if (age < 2.0) { e.prev_at = -1; return; }
    std::map<std::string, int64_t> cur;
    game::economy_sample(cur);
    // Premier relevé, ou un événement (coffre, combat, butin…) depuis le précédent : nouvelle référence, rien à envoyer.
    // An event in the very frame of the last reading counts too: a chest opened then was sent as well as opened on the other PC, and the host had its item
    // twice (two PCs, 2027-01-01).
    if (e.prev_at < 0 || age < s.now - e.prev_at + 0.25) { e.prev = cur; e.prev_at = s.now; return; }
    auto d = econ_diff(cur, e.prev);
    e.prev = cur;
    e.prev_at = s.now;
    drop_expected(d);
    convert_uses(d);
    if (d.empty() || !s.net.sharing || !s.net.sharing()) return;
    econ_send(d, "sample");
}

void econ_receive(uint8_t from, const proto::EconomyDelta& m)
{
    std::string err;
    if (!s.host) {
        if (m.rejected) {
            // L'hôte n'a pas pu appliquer notre dépense (or ou objets épuisés chez lui) : on reprend son état.
            bump("economy_rejected");
            ui::toast("economy_rejected");
            log().write("coop_economy_rejected", JsonObj().add("seq", m.seq));
            if (s.net.request_resync) s.net.request_resync("economy rejected");
            return;
        }
        const bool ok = econ_apply(m, err);
        econ_resample();
        bump(ok ? "economy_deltas_applied" : "economy_errors");
        log().write("coop_economy_applied", JsonObj().add("seq", m.seq).add("origin", static_cast<int>(m.origin)).add("ok", ok).add("err", err));
        return;
    }
    // Hôte : possible chez lui ? (dépenses : assez d'or et d'objets)
    std::map<std::string, int64_t> have;
    game::economy_sample(have);
    bool affordable = true;
    for (auto& p : m.parts)
        if (p.delta < 0 && p.key.rfind("level:", 0) != 0 && (have.count(p.key) ? have[p.key] : 0) + p.delta < 0) affordable = false;
    if (!affordable) {
        proto::EconomyDelta r = m;
        r.rejected = true;
        s.net.send_to(from, r);
        bump("economy_rejected");
        log().write("coop_economy_reject", JsonObj().add("from", static_cast<int>(from)).add("seq", m.seq));
        return;
    }
    const bool ok = econ_apply(m, err);
    econ_resample();
    proto::EconomyDelta fwd = m;
    fwd.authoritative = true;
    s.net.relay(fwd, from);
    bump(ok ? "economy_deltas_applied" : "economy_errors");
    log().write("coop_economy_applied", JsonObj().add("seq", m.seq).add("origin", static_cast<int>(from)).add("ok", ok).add("err", err));
}
} // namespace

void reset() { s = S{}; g_rest = {}; }

void on_upgrade_pre()
{
    if (!s.active || game::in_battle() || game::mod_call_depth() > 0) return;
    game::economy_sample(g_upgrade_before);
    g_upgrade_open = true;
}

// Écart mesuré autour d'une fonction du jeu appelée ici : envoyé aussitôt, et référence du relevé périodique décalée
// d'autant (l'écart ne repart pas une seconde fois).
void send_measured(std::map<std::string, int64_t> d, const char* why)
{
    if (e.prev_at >= 0) for (auto& [k, v] : d) e.prev[k] += v;
    convert_uses(d);
    log().write("coop_economy_measured", JsonObj().add("why", why).add("changes", static_cast<int64_t>(d.size())).add("sharing", s.net.sharing && s.net.sharing()));
    if (d.empty() || !s.net.sharing || !s.net.sharing()) return;
    econ_send(d, why);
}

void on_upgrade_post()
{
    if (!g_upgrade_open) return;
    g_upgrade_open = false;
    std::map<std::string, int64_t> after;
    game::economy_sample(after);
    bump("economy_upgrades_sent");
    send_measured(econ_diff(after, g_upgrade_before), "upgrade");
}

std::map<std::string, int64_t> g_use_before;
std::string g_use_on;            // the other player's hero that this item is used on, and that hero's build before
uint64_t g_use_build = 0;
bool g_use_open = false;
int g_use_depth = 0;   // appels imbriqués (HealParty peut passer par UseItemOnCharacter) : seul le premier compte

void on_item_use_pre(const std::string& what)
{
    if (g_use_depth++ > 0) return;
    if (!s.active || game::in_battle() || game::mod_call_depth() > 0) return;
    g_uses.push_back({what, use_item_of(what), s.now});
    const auto at = what.find('@');
    g_use_on = at == std::string::npos ? std::string() : what.substr(at + 1);
    if (!g_use_on.empty() && (!s.net.sharing || !s.net.sharing() || s.net.owner_of(g_use_on) == s.me || !game::character_build(g_use_on, g_use_build))) g_use_on.clear();
    game::economy_sample(g_use_before);
    g_use_open = true;
    log().write("coop_item_use_local", JsonObj().add("what", what));
}

void on_item_use_post()
{
    if (g_use_depth > 0) --g_use_depth;
    if (g_use_depth > 0 || !g_use_open) return;
    g_use_open = false;
    // Healing the other one's hero is fine. An item that makes the hero stronger for good is not.
    if (uint64_t h = 0; !g_use_on.empty() && game::character_build(g_use_on, h) && h != g_use_build && !g_uses.empty()) g_uses.back().refused = true;
    std::map<std::string, int64_t> after;
    game::economy_sample(after);
    auto d = econ_diff(after, g_use_before);
    // Dépense pas encore faite (le jeu la fait plus tard) : le relevé périodique la convertira (g_uses).
    if (d.empty()) return;
    bump("economy_item_uses_sent");
    send_measured(std::move(d), "use");
}

// The game refills the items, resets the area and heals, all within a second. The others do the same with their own game, so the refilled items aren't sent.
void on_rest()
{
    if (!s.active || game::mod_call_depth() > 0) return;
    g_rest = {};
    e.prev_at = -1;
    explore::note_event();
    const bool sharing = s.net.sharing && s.net.sharing();
    log().write("coop_rest_local", JsonObj().add("sharing", sharing));
    if (sharing) econ_send({{"rest", 1}}, "rest");
}

void init(bool host, const Net& net)
{
    s.host = host;
    s.net = net;
    s.active = true;
    for (const char* c : {"build_items_given_back", "build_offers_sent", "build_offers_authoritative", "builds_applied", "builds_rejected", "builds_reverted", "build_errors",
                          "build_hash_mismatches", "build_changes_detected",
                          "economy_deltas_sent", "economy_deltas_applied", "economy_rejected", "economy_errors", "economy_upgrades_sent", "economy_item_uses_sent", "rests_applied", "rest_errors"})
        bump(c, 0);
}

void set_player_id(uint8_t id) { s.me = id; }

double menu_age() { return s.now - s.menu_at; }

bool menu_open()
{
    ue::Call c(game::controller(), STR("IsAnyMenuVisible"));
    return c && c.invoke() && c.out_bool(STR("ReturnValue"));
}

bool handle(uint8_t from, const proto::Message& m)
{
    if (!s.active) return false;
    if (auto* o = std::get_if<proto::BuildOffer>(&m)) {
        if (!s.host && !o->authoritative) return true;   // un client n'accepte que les états de l'hôte
        Inbound in;
        in.offer = *o;
        in.from = from;
        in.data.assign(o->size, 0);
        s.inbound[o->xfer] = std::move(in);
        if (o->size == 0) { on_complete(s.inbound[o->xfer]); s.inbound.erase(o->xfer); }
        return true;
    }
    if (auto* ed = std::get_if<proto::EconomyDelta>(&m)) { econ_receive(from, *ed); return true; }
    if (auto* c = std::get_if<proto::BuildChunk>(&m)) {
        auto it = s.inbound.find(c->xfer);
        if (it == s.inbound.end() || c->offset != it->second.received || c->offset + c->data.size() > it->second.offer.size) {
            bump("build_errors");
            log().write("coop_build_error", JsonObj().add("what", "chunk").add("xfer", c->xfer).add("offset", c->offset));
            return true;
        }
        std::copy(c->data.begin(), c->data.end(), it->second.data.begin() + c->offset);
        it->second.received += static_cast<uint32_t>(c->data.size());
        if (it->second.received == it->second.offer.size) {
            on_complete(it->second);
            s.inbound.erase(it);
        }
        return true;
    }
    return false;
}

void tick(double now)
{
    if (!s.active) return;
    s.now = now;
    rest_tick();
    econ_tick();
    menu_tick();
    if (g_rest.team) return;   // a hero sent now would take the old health along
    if (now < s.next_check && !s.check_now) return;
    if (s.check_now && now - s.menu_at < 0.3) return;   // the game may still be writing
    // Empreinte des builds : SaveCharacterState + réflexion de chaque personnage, coûteux. Seule tâche lourde de son
    // image, et pas pendant que le pion court (les builds ne changent que dans les menus, pion arrêté) sauf toutes
    // les 20 s au plus (2026-10-22 : à-coups en exploration quand l'hôte court).
    static double last_done = -1000;
    if (!s.check_now && explore::local_moving() && now - last_done < 20.0) { s.next_check = now + 0.5; return; }
    if (!prof::claim_heavy("builds")) return;   // réessai à l'image suivante
    s.next_check = now + kCheckPeriod;
    if (!can_check()) return;
    last_done = now;
    s.check_now = false;
    prof::Scope p("build_check");
    check_builds();
}

void rebaseline()
{
    e.prev_at = -1;
    g_rest = {};   // the game just loaded has it
    s.have_baseline = false;
    s.baseline.clear();
    s.worn.clear();
    s.kept.clear();
    s.next_check = s.now + 3.0;
}

} // namespace e33::builds
