// fakepeer — faux pair hors jeu qui parle le protocole E33Coop.
//
//   fakepeer client --connect 127.0.0.1:7777 [--script s.json] [--log f.jsonl] [--record r.jsonl] [--timeout 900]
//     Faux client scripté face au vrai jeu hôte : se présente (Hello), joue les tours de ses héros
//     (ActionCommand) et répond aux coups (DefenseResult) selon le script ; renvoie les hash d'état reçus.
//     --turn-lag 1.0 : chaque tour ennemi commence ici (StateHash du tour renvoyé) 1 s après sa réception, comme un vrai
//     client qui rejoue avec retard les actions des héros de l'hôte ; un coup n'est résolu qu'au même moment de ce tour
//     ici (DefenseRequest.turn_ms après ce début), pas avant.
//     --missing-hits N : seuls les N premiers coups de chaque tour ennemi existent ici ; au coup suivant, pas de réponse,
//     un menu du tour suivant est envoyé (client déjà passé au tour suivant, vu le 2026-10-25 : 3 coups chez lui, 5 chez l'hôte).
//     --done-hits N : seuls les N premiers coups de chaque tour ennemi existent ici ; au coup suivant, pas de réponse, la fin
//     de l'action ici est annoncée (EnemyActionDone, D36), sans aucun signe du tour suivant (client encore dans le tour).
//
//   fakepeer host --port 7777 --replay r.jsonl [--log f.jsonl] [--timeout 900]
//     Faux hôte face au vrai jeu client : rejoue les messages hôte->client d'un enregistrement, en attendant
//     les messages du client aux mêmes endroits ; compare les hash d'état du client à ceux de l'hôte enregistré.
//     --pilot-rate 20 : positions du pilote rejouées à 20/s (l'enregistrement n'en garde que 5/s), interpolées.
//     --turn-lag 5.5 : chaque tour ennemi (TurnStart) envoyé au plus tôt 5,5 s après le dernier message attendu du
//     client (son action) : hôte en retard sur le client, qui rejoue l'action du héros du client avec décalage.
//
//   Options communes : --net "lag=60,jitter=25,loss=0.01,spike=0.02:200,reorder=0" : réseau simulé sur les
//     datagrammes envoyés (latence, gigue, pertes, pointes de latence), comme une liaison Steam réelle.
//
//   fakepeer slice --in rec.jsonl --out tranche.jsonl --xfer N [--to T] [--snapshot snapshot-N.sav]
//     Tranche d'un enregistrement réel : session ouverte (Hello, Welcome, Roster), instantané n° N (SaveOffer) et
//     tout ce qui suit jusqu'au temps T (temps de l'enregistrement). Noms des joueurs anonymisés ("Host", "Client").
//     --no-resync 1 : resynchros du client retirées (session continue). --pilot-clock 0 (hôte) : PilotState sans t_ms.
//
// Code de sortie : 0 = scénario déroulé sans erreur ni désync ; 1 = échec ; 2 = usage.

#include <algorithm>
#include <chrono>
#include <memory>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <cmath>
#include <deque>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "version_name.hpp"
#include "jsonlog.hpp"
#include "link.hpp"
#include "messages.hpp"
#include "recorder.hpp"
#include "minijson.hpp"
#include "transport.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <timeapi.h>

using namespace e33;

namespace {

uint64_t fnv64(const std::vector<uint8_t>& b)
{
    uint64_t h = 1469598103934665603ull;
    for (uint8_t x : b) { h ^= x; h *= 1099511628211ull; }
    return h;
}

// Attente d'un compteur : "any", "N", ">N", ">=N", "<N", "<=N" (même syntaxe que le test runner).
bool satisfies(int v, const std::string& want)
{
    if (want == "any") return true;
    auto num = [](const std::string& x) { return std::atoi(x.c_str()); };
    if (want.rfind(">=", 0) == 0) return v >= num(want.substr(2));
    if (want.rfind("<=", 0) == 0) return v <= num(want.substr(2));
    if (want.rfind(">", 0) == 0) return v > num(want.substr(1));
    if (want.rfind("<", 0) == 0) return v < num(want.substr(1));
    return v == num(want);
}

double now_s()
{
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    return duration<double>(steady_clock::now() - t0).count();
}

struct Args {
    std::string mode, connect, script, log, record, replay;
    std::string snapshot;      // hôte : instantané à envoyer quand l'enregistrement contient un SaveOffer (D12)
    std::string save_out;      // client : où écrire l'instantané reçu
    bool fight_on_request = false;   // host: a person plays the live client. The recorded fight that the client asked for waits until the live one asks
    bool walk_along = false;   // with fight_on_request: the leader walks the live client's own way some steps behind, also into another area
    double echo = 0;           // with walk_along: the leader does everything the live client does, that many seconds later (climbing, jumps)
    bool paced = false;        // hôte : respecter le rythme enregistré (exploration)
    std::string end_mode = "linger";   // hôte, enregistrement fini : "linger" (rester jusqu'au départ du client), "bye", "vanish"
    double end_after = 5;      // délai avant "bye" / "vanish" (s)
    std::string reject;        // hôte : refuse le client (Reject, version du mod) avec ce détail
    int version_reply = 0;     // hôte : répond à tout avec des paquets d'une autre version de protocole
    int stop_after_turn = 0;   // hôte : arrête le rejeu avant le tour suivant (départ de l'hôte en plein combat)
    bool serve = false;             // host without a recording: gives the live client the save in --snapshot and Lune, and follows them (--echo) wherever they go
    bool resync_snapshot = false;   // hôte : renvoie l'instantané (--snapshot) à chaque ResyncRequest du client
    double pilot_rate = 0;     // hôte : positions du pilote rejouées à ce rythme (interpolées entre les lignes)
    double pilot_gap_from = 1e18, pilot_gap_to = 1e18;   // hôte : --pilot-gap a:b, positions retenues entre a et b
    std::string net;           // réseau simulé (voir NetSim)
    double turn_lag = 0;       // client : --turn-lag S, tours ennemis commencés S secondes après l'hôte (voir run_client)
    int missing_hits = 0;      // client : --missing-hits N, coups au-delà du N-ième d'un tour sans réponse (voir run_client)
    int done_hits = 0;         // client : --done-hits N, coups au-delà du N-ième sans réponse, fin d'action annoncée (D36)
    std::string in, out;       // slice : enregistrement source, tranche écrite
    int xfer = 0;              // slice : n° de l'instantané de départ
    double to = 1e18;          // slice : fin de la tranche (temps de l'enregistrement)
    bool no_resync = false;    // slice : retire les resynchros du client (ResyncRequest, SaveOffer suivant, JoinReady, PilotChange)
    bool pilot_clock = true;   // hôte --paced : horloge du pilote (PilotState.t_ms) = temps de l'enregistrement
    int port = 7777;
    double timeout = 900;
};

using net::Recorder;
using net::from_hex;
using net::to_hex;

// --- Réseau simulé ---------------------------------------------------------------------------
// Chaque datagramme envoyé part après lag + gigue (loi exponentielle de moyenne "jitter", bornée à 4 fois), parfois
// avec une pointe en plus ("spike=p:ms"), ou se perd ("loss"). Sans "reorder=1", l'ordre d'envoi est conservé (une
// pointe retarde aussi les suivants, comme un relais Steam qui hoquette).
struct NetSim {
    double lag_ms = 0, jitter_ms = 0, loss = 0, spike_p = 0, spike_ms = 0;
    bool reorder = false;
    bool active() const { return lag_ms > 0 || jitter_ms > 0 || loss > 0 || spike_p > 0; }
};

bool parse_netsim(const std::string& s, NetSim& n, std::string& err)
{
    std::stringstream ss(s);
    std::string kv;
    while (std::getline(ss, kv, ',')) {
        const auto eq = kv.find('=');
        if (eq == std::string::npos) { err = "net: " + kv; return false; }
        const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        if (k == "lag") n.lag_ms = std::atof(v.c_str());
        else if (k == "jitter") n.jitter_ms = std::atof(v.c_str());
        else if (k == "loss") n.loss = std::atof(v.c_str());
        else if (k == "reorder") n.reorder = v == "1";
        else if (k == "spike") {
            const auto c = v.find(':');
            n.spike_p = std::atof(v.substr(0, c).c_str());
            n.spike_ms = c == std::string::npos ? 200 : std::atof(v.substr(c + 1).c_str());
        } else { err = "net: unknown key " + k; return false; }
    }
    return true;
}

double now_s();

class SimTransport : public net::Transport {
public:
    SimTransport(std::unique_ptr<net::Transport> inner, NetSim n) : inner_(std::move(inner)), n_(n), rng_(0xE33C0) {}
    bool send(const std::string& peer, const uint8_t* data, size_t len) override
    {
        flush();
        ++sent;
        std::uniform_real_distribution<double> u(0.0, 1.0);
        if (u(rng_) < n_.loss) { ++dropped; return true; }
        double delay = n_.lag_ms;
        if (n_.jitter_ms > 0) delay += std::min(4.0 * n_.jitter_ms, std::exponential_distribution<double>(1.0 / n_.jitter_ms)(rng_));
        if (n_.spike_p > 0 && u(rng_) < n_.spike_p) { delay += n_.spike_ms; ++spikes; }
        double at = now_s() + delay / 1000.0;
        if (!n_.reorder) at = std::max(at, last_at_);
        last_at_ = at;
        Pending p{at, peer, std::vector<uint8_t>(data, data + len)};
        auto it = std::upper_bound(q_.begin(), q_.end(), at, [](double t, const Pending& x) { return t < x.at; });
        q_.insert(it, std::move(p));
        flush();
        return true;
    }
    bool poll(net::Datagram& out) override { flush(); return inner_->poll(out); }
    std::string local_address() const override { return inner_->local_address(); }
    int sent = 0, dropped = 0, spikes = 0;

private:
    void flush()
    {
        const double t = now_s();
        while (!q_.empty() && q_.front().at <= t) { inner_->send(q_.front().peer, q_.front().data.data(), q_.front().data.size()); q_.pop_front(); }
    }
    struct Pending { double at; std::string peer; std::vector<uint8_t> data; };
    std::unique_ptr<net::Transport> inner_;
    NetSim n_;
    std::mt19937_64 rng_;
    std::deque<Pending> q_;
    double last_at_ = 0;
};

// Transport UDP, avec le réseau simulé de --net s'il y en a un.
std::unique_ptr<net::Transport> make_transport(const Args& a, uint16_t port, JsonLog& log, SimTransport*& sim, std::string& err)
{
    sim = nullptr;
    auto t = net::make_udp(port, err);
    if (!t || a.net.empty()) return t;
    NetSim n;
    if (!parse_netsim(a.net, n, err)) return nullptr;
    log.write("netsim", JsonObj().add("lag_ms", n.lag_ms).add("jitter_ms", n.jitter_ms).add("loss", n.loss).add("spike_p", n.spike_p)
                            .add("spike_ms", n.spike_ms).add("reorder", n.reorder));
    auto s = std::make_unique<SimTransport>(std::move(t), n);
    sim = s.get();
    return s;
}

void log_netsim(JsonLog& log, const SimTransport* sim)
{
    if (sim) log.write("netsim_stats", JsonObj().add("sent", sim->sent).add("dropped", sim->dropped).add("spikes", sim->spikes));
}

json::Value load_json(const std::string& path, std::string& err)
{
    json::Value v;
    std::ifstream f(path, std::ios::binary);
    if (!f) { err = "cannot open " + path; return v; }
    std::stringstream ss;
    ss << f.rdbuf();
    json::parse(ss.str(), v, err);
    return v;
}

// --- Faux client ---------------------------------------------------------------------------

// Résultat de QTE scripté : bit0 réussi, bit1 parfait.
uint8_t combo_bits(const std::string& c) { return c == "perfect" ? 3 : c == "success" ? 1 : 0; }

proto::Defense defense_of(const std::string& d, bool jumpable)
{
    if (jumpable) return d == "fail" ? proto::Defense::Fail : proto::Defense::Jump;
    if (d == "parry") return proto::Defense::Parry;
    if (d == "dodge") return proto::Defense::Dodge;
    if (d == "perfect_dodge") return proto::Defense::PerfectDodge;
    return proto::Defense::Fail;
}

// The stand-in in a talk and the fight it begins (D57): "steps" in the script, one after the other, like the ones of "scenes":
//   {"wait":"joined"|"leads"|"talk"|"line"|"question"|"choice"|"turn"|"fight_over"|"talk_over"|"rest", "n":2, "after_s":1, "do":..}
//   "wait" looks at the game: in a talk, at its line n or its question n, its answer, the fight's turn n... Without it: since the last step.
//   do: "stand" ("at":[x,y,z],"level":".."), "scene" ("sequence","zone","action"), "narrative"/"narrative_over", "line"/"question" ("n"), "choose" ("index"),
//   "pause"/"resume" (reads a card in the fight)
// "talk_along": {"line_s":0.3,"question_s":4}: sees each line and question of the game that much later, as a player who only watches.
// The stand-in in cutscenes that lead into each other (D60). "scene_along": {"list":[sequence,..],"skip_s":6,"ahead":true}: it is in the same cutscene as the game
// 0.4 s later, and wants to skip it skip_s after that (without it: never). "ahead": once both want to skip, it is in the next one of the list at once, 0.1 s before
// the game, and never says that the one before is over, just as the second PC on 2026-12-31. "do":"go" ("sequence","action") begins one by itself.
struct SceneAlong {
    json::Value cfg;
    std::string cur, theirs, next_key;
    double told_at = -1, at = 0, next_at = -1, their_s = 0, next_pos = 0, over_at = -1;
    bool active = false, asked = false, game_asked = false;
    int count = 0;
    std::map<std::string, int> count_of;
    uint32_t seq = 5000;

    bool on() const { return cfg.is_object(); }
    std::string after(const std::string& key) const
    {
        const json::Value& l = cfg["list"];
        for (size_t i = 0; l.is_array() && i + 1 < l.size(); ++i) if (l[i].as_string("") == key) return l[i + 1].as_string("");
        return "";
    }
    bool behind_me(const std::string& key) const { size_t n = 0; for (std::string k = key; !(k = after(k)).empty() && ++n <= cfg["list"].size();) if (k == cur) return true; return false; }   // n: a scene that leads to itself (TheWorkshop)
    void look(const proto::Message& m, uint8_t me, double now)
    {
        if (!on()) return;
        if (auto* r = std::get_if<proto::Reached>(&m); r && r->player != me && r->what == proto::ReachedWhat::Scene) {
            theirs = r->scene; their_s = 0; over_at = -1;
            if (theirs != cur && !behind_me(theirs)) { next_key = theirs; next_at = now + 0.4; }
        } else if (auto* p = std::get_if<proto::ScenePos>(&m); p && p->player != me) { theirs = p->scene; their_s = p->t_ms / 1000.0; }
        else if (auto* k = std::get_if<proto::SceneSkip>(&m); k && k->player != me && k->scene == cur) game_asked = true;
        else if (auto* n = std::get_if<proto::NarrativeState>(&m); n && n->player != me && !n->active && theirs == cur && !cur.empty()) over_at = now + 0.5;
    }
    template <class Send>
    void go(const std::string& key, uint8_t me, double now, JsonLog& log, Send&& send)
    {
        told_at = now + cfg["late"][key].as_number(0);   // its first picture there: a PC that loads slowly
        cur = key; at = told_at; asked = game_asked = false; over_at = next_at = -1; ++count; ++count_of[key];
        if (!active) { active = true; send(proto::NarrativeState{me, proto::NarrativeKind::Cinematic, true, ++seq}, true); }
        log.write("along_scene", JsonObj().add("scene", key).add("game_is_in", theirs));
    }
    // true: all its scenes are over now.
    template <class Send>
    bool tick(uint8_t me, double now, JsonLog& log, Send&& send)
    {
        if (!on()) return false;
        if (next_at >= 0 && now >= next_at) go(next_key, me, now, log, send);
        if (cur.empty() || now < told_at) return false;
        if (told_at >= 0) { told_at = -1; send(proto::Reached{me, proto::ReachedWhat::Scene, 0, cur}, true); }
        // Gone from one moment to the next, as in a crash, the n-th time that they are in that scene. Nobody hears of it.
        if (const json::Value& q = cfg["quit"]; q.is_object() && q["scene"].as_string("") == cur && count_of[cur] >= q["n"].as_int(1) && now - at >= q["after_s"].as_number(0)) {
            log.write("along_quit", JsonObj().add("scene", cur));
            Sleep(200);
            std::_Exit(0);
        }
        const double stop = cfg["stop"][cur].as_number(-1);   // they pause it there (Esc) and go on only by skipping
        if (now >= next_pos) { next_pos = now + 0.25; send(proto::ScenePos{me, stop >= 0 && theirs == cur && their_s >= stop, static_cast<uint32_t>((theirs == cur ? stop >= 0 ? std::min(stop, their_s) : their_s : 0) * 1000), cur}, false); }
        const double skip = cfg["skip_s"].as_number(-1);
        if (skip >= 0 && !asked && theirs == cur && now - at >= skip) { asked = true; send(proto::SceneSkip{me, ++seq, cur}, true); }
        if (asked && game_asked) {
            const std::string n = after(cur);
            log.write("along_skipped", JsonObj().add("scene", cur).add("next", n));
            if (cfg["ahead"].as_bool(false) && !n.empty()) { go(n, me, now, log, send); return false; }
            asked = game_asked = false; over_at = now + 1.0;
        }
        if (over_at < 0 && theirs != cur && now - at > 90) over_at = now;   // the game never came
        if (over_at < 0 || now < over_at || next_at >= 0) return false;
        log.write("along_over", JsonObj().add("scene", cur));
        cur.clear(); over_at = -1; active = false;
        send(proto::NarrativeState{me, proto::NarrativeKind::Cinematic, false, ++seq}, true);
        return true;
    }
};

struct TalkSteps {
    json::Value steps, along;
    SceneAlong scenes{};
    size_t at = 0;
    double from = -1, next_stand = 0;
    uint32_t seq = 1000, state_seq = 0;
    std::map<std::string, double> seen;
    std::string scene;
    std::optional<proto::PilotState> place;
    std::vector<std::pair<double, proto::Message>> later;

    void saw(const std::string& what, double now) { seen.emplace(what, now); }
    void look(const proto::Message& m, uint8_t me, double now, JsonLog& log)
    {
        scenes.look(m, me, now);
        if (auto* r = std::get_if<proto::Reached>(&m); r && r->player != me && r->what != proto::ReachedWhat::Scene) {
            const bool line = r->what == proto::ReachedWhat::Line;
            if (r->scene != scene && along.is_object()) scene = r->scene;
            saw((line ? "line " : "question ") + std::to_string(r->n), now);
            log.write("talk_seen", JsonObj().add("what", line ? "line" : "question").add("n", static_cast<int>(r->n)).add("scene", r->scene));
            if (!along.is_object() || r->n == 255) return;
            proto::Reached mine = *r;
            mine.player = me;
            later.emplace_back(now + along[line ? "line_s" : "question_s"].as_number(0.3), mine);
        } else if (auto* n = std::get_if<proto::NarrativeState>(&m); n && n->player != me) {
            saw(n->active ? "talk" : "talk_over", now);
            if (along.is_object()) later.emplace_back(now + 0.4, proto::NarrativeState{me, n->kind, n->active, ++seq});
        } else if (auto* p = std::get_if<proto::PilotChange>(&m)) { if (p->pilot == me) saw("leads", now); }
        else if (auto* c = std::get_if<proto::DialogueChoice>(&m)) { if (c->hover == 0) saw("choice", now); }
        else if (auto* t = std::get_if<proto::TurnStart>(&m)) saw("turn " + std::to_string(t->turn), now);
        else if (std::get_if<proto::BattleEnd>(&m)) saw("fight_over", now);
        else if (auto* ed = std::get_if<proto::EconomyDelta>(&m)) { for (const auto& p : ed->parts) if (p.key == "rest") saw("rest", now); }
    }
    template <class Send>
    void tick(double joined, uint8_t me, const std::optional<proto::PilotState>& host, double now, JsonLog& log, Send&& send)
    {
        for (size_t i = 0; i < later.size();) {
            if (now < later[i].first) { ++i; continue; }
            send(later[i].second, true);
            later.erase(later.begin() + static_cast<std::ptrdiff_t>(i));
        }
        if (joined < 0) return;
        if (scenes.tick(me, now, log, send)) { seen.erase("scenes_over"); saw("scenes_over", now); }
        seen.emplace("joined", joined);
        if (from < 0) from = joined;
        if (place && now >= next_stand) {
            next_stand = now + 0.05;
            place->seq = ++state_seq;
            place->t_ms = 1 + static_cast<uint32_t>(std::fmod(now * 1000.0, 4.0e9));
            send(*place, false);
        }
        if (!steps.is_array() || at >= steps.size()) return;
        const json::Value& st = steps[at];
        std::string wait = st["wait"].as_string("");
        if (wait == "line" || wait == "question" || wait == "turn") wait += " " + std::to_string(st["n"].as_int(1));
        double since = from;
        if (!wait.empty()) { const auto it = seen.find(wait); if (it == seen.end()) return; since = std::max(from, it->second); }
        if (now - since < st["after_s"].as_number(0)) return;
        const std::string what = st["do"].as_string("");
        log.write("step", JsonObj().add("n", static_cast<int64_t>(at)).add("wait", wait).add("do", what));
        ++at;
        from = now;
        const auto n = static_cast<uint8_t>(st["n"].as_int(1));
        if (what == "stand") {
            place = host ? *host : proto::PilotState{};
            place->pilot = me; place->chr = "Frey"; place->level = st["level"].as_string(place->level); place->move = 1;
            place->x = st["at"][0].as_number(0); place->y = st["at"][1].as_number(0); place->z = st["at"][2].as_number(0);
            place->vx = place->vy = place->vz = 0;
        } else if (what == "go") {
            proto::SceneStart s;
            s.player = me; s.seq = ++seq; s.kind = proto::NarrativeKind::Cinematic; s.cause = proto::SceneCause::Action; s.scene = "None";
            s.sequence = st["sequence"].as_string(""); s.action = st["action"].as_string("");
            send(s, true);
            scenes.go(s.sequence, me, now, log, send);
        } else if (what == "scene") {
            seen.erase("talk"); seen.erase("talk_over"); seen.erase("fight_over");
            for (auto it = seen.begin(); it != seen.end();) it = it->first.starts_with("line ") || it->first.starts_with("question ") || it->first.starts_with("turn ") ? seen.erase(it) : std::next(it);
            proto::SceneStart s;
            s.player = me; s.seq = ++seq; s.kind = proto::NarrativeKind::Dialogue; s.cause = proto::SceneCause::Zone;
            s.sequence = st["sequence"].as_string(""); s.cause_path = st["zone"].as_string(""); s.action = st["action"].as_string("");
            if (place) { s.x = place->x; s.y = place->y; s.z = place->z; }
            scene = s.sequence.substr(s.sequence.find_last_of("./") + 1);
            while (!scene.empty() && scene.back() >= '0' && scene.back() <= '9') scene.pop_back();
            send(s, true);
        } else if (what == "narrative" || what == "narrative_over") send(proto::NarrativeState{me, proto::NarrativeKind::Dialogue, what == "narrative", ++seq}, true);
        else if (what == "line" || what == "question") send(proto::Reached{me, what == "line" ? proto::ReachedWhat::Line : proto::ReachedWhat::Question, n, scene}, true);
        else if (what == "choose") send(proto::DialogueChoice{++seq, static_cast<int>(st["index"].as_int(0))}, true);
        else if (what == "rest") { proto::EconomyDelta d; d.seq = ++seq; d.origin = me; d.parts.push_back({"rest", 1}); send(d, true); }   // at an expedition flag
        else if (what == "pause" || what == "resume") send(proto::PauseState{me, what == "pause", true}, true);
        else if (!what.empty()) log.write("error", JsonObj().add("what", "unknown step " + what));
    }
};

struct RecLine { std::string dir; proto::Message msg; double t = 0; };

// What a player's game sent for the first talk or cutscene they started: from taking the lead to giving it back.
struct ScenePart { std::vector<RecLine> lines; std::string name; double x = 0, y = 0, z = 0; };

std::string load_scene_part(const std::string& path, bool cutscene, ScenePart& out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return "cannot open " + path;
    const proto::NarrativeKind want = cutscene ? proto::NarrativeKind::Cinematic : proto::NarrativeKind::Dialogue;
    std::string line, err;
    std::vector<RecLine> lines;
    int player = -1;
    double lead_at = -1;   // the lead as this player's game asked for it
    bool found = false;
    while (std::getline(f, line)) {
        json::Value v;
        if (line.empty() || !json::parse(line, v, err) || v["dir"].as_string() != "c2h") continue;
        auto bytes = from_hex(v["hex"].as_string());
        wire::Reader r(bytes.data(), bytes.size());
        auto m = proto::decode(r, err);
        if (!m) continue;   // the last line may be cut
        const double t = v["t"].as_number(0);
        const auto* pr = std::get_if<proto::PilotRequest>(&*m);
        if (pr && pr->player != 0 && !found) { lines.clear(); player = pr->player; lead_at = t; }
        if (const auto* ss = std::get_if<proto::SceneStart>(&*m); ss && ss->kind == want && !found && lead_at >= 0) {
            found = true;
            out.name = ss->scene.empty() || ss->scene == "None" ? ss->sequence : ss->scene;
            out.x = ss->x; out.y = ss->y; out.z = ss->z;
        }
        const bool keep = pr || std::holds_alternative<proto::WorldInteract>(*m) || std::holds_alternative<proto::SceneStart>(*m) || std::holds_alternative<proto::NarrativeState>(*m) ||
                          std::holds_alternative<proto::DialogueChoice>(*m) || std::holds_alternative<proto::SceneSkip>(*m) || std::holds_alternative<proto::FlagSet>(*m);
        if (lead_at >= 0 && keep) lines.push_back({"c2h", std::move(*m), t - lead_at});
        if (lead_at >= 0 && pr && pr->player != player) {
            if (found) break;
            lines.clear(); lead_at = -1;
        }
    }
    if (!found) return std::string("no ") + (cutscene ? "cutscene" : "talk") + " in " + path;
    if (!std::holds_alternative<proto::PilotRequest>(lines.back().msg)) lines.push_back({"c2h", proto::PilotRequest{0}, lines.back().t + 3});   // the game was closed before that
    out.lines = std::move(lines);
    return "";
}

// A hero that does what another one did, some seconds later: climbing, jumps, everything in PilotState. Where the other one stands still it stands beside
// them, or the two would be in one place (build 129 test).
struct Copycat {
    std::deque<std::pair<double, proto::PilotState>> way;
    double at = 0, lag = 0, side[2]{};   // side: how far beside the other's way it is
    void add(double now, const proto::PilotState& p)
    {
        if (!way.empty() && (way.back().second.level != p.level || std::hypot(way.back().second.x - p.x, way.back().second.y - p.y) > 1500)) { way.clear(); lag = 0; }   // put somewhere else: along at once
        way.emplace_back(now, p);
    }
    bool ready(double now) const { return !way.empty() && now - way.back().first < 0.3 && now - at > 0.045; }
    static bool idle(const proto::PilotState& p) { return p.move == 1 && p.montage.empty() && std::hypot(p.vx, p.vy) < 5; }
    proto::PilotState next(double now, double behind)
    {
        const double step = at > 0 ? std::min(0.5, now - at) : 0.05;
        at = now;
        lag = std::max(lag, behind);
        const proto::PilotState& to = way.back().second;
        auto close = [&](const proto::PilotState& p) { return std::hypot(p.x - to.x, p.y - to.y) < 170 && std::fabs(p.z - to.z) < 200; };
        const bool rest = idle(to) && idle(way.front().second) && std::all_of(way.begin(), way.end(), [&](const auto& w) { return w.second.move == 1 && close(w.second); });
        if (rest) lag += step;
        else {
            while (lag > behind && way.size() > 2 && idle(way[0].second) && idle(way[1].second)) { lag -= way[1].first - way[0].first; way.pop_front(); }   // the time they stood still is left out
            while (way.size() > 1 && way[1].first <= now - lag) way.pop_front();
        }
        proto::PilotState st = way.front().second;
        if (!rest && way.size() > 1) {   // between two of them, or it goes in jerks
            const auto& [t0, a] = way[0];
            const auto& [t1, b] = way[1];
            const double k = std::clamp((now - lag - t0) / std::max(1e-3, t1 - t0), 0.0, 1.0);
            auto mid = [&](double x, double y) { return x + (y - x) * k; };
            if (t1 - t0 < 0.3) { st.x = mid(a.x, b.x); st.y = mid(a.y, b.y); st.z = mid(a.z, b.z); st.vx = mid(a.vx, b.vx); st.vy = mid(a.vy, b.vy); st.vz = mid(a.vz, b.vz); st.yaw = a.yaw + std::remainder(b.yaw - a.yaw, 360.0) * k; }
        }
        // Beside the other one while both stand, not inside; it walks there and back.
        const double r = to.yaw / 57.29578, want[2] = {rest ? to.x - 140 * std::sin(r) - st.x : 0, rest ? to.y + 140 * std::cos(r) - st.y : 0};
        const bool there = rest && std::hypot(st.x + side[0] - to.x, st.y + side[1] - to.y) >= 110;
        const double dx = want[0] - side[0], dy = want[1] - side[1], d = std::hypot(dx, dy), go = there ? 0 : std::min(d, 200 * std::min(step, 0.1));
        if (rest) st.vx = st.vy = st.vz = 0;
        if (go > 0.01) { side[0] += dx / d * go; side[1] += dy / d * go; if (std::hypot(st.vx, st.vy) < 5 && st.move == 1) { st.vx = dx / d * 200; st.vy = dy / d * 200; st.yaw = std::atan2(dy, dx) * 57.29578; } }
        st.x += side[0]; st.y += side[1];
        return st;
    }
};

// Enemies walking around (D73). "enemy_walk": {"near":1500,"s":14,"radius":250,"speed":250}: once the host's hero stands closer than that to an enemy which the host runs,
// the stand-in takes that enemy, walks it in circles for s seconds as one that is after its own hero, so that the host can't have it back, and lets go of it. Once.
// With "keep":40 it then stands still for up to that long, looks at the other player's hero and is after nobody: once it sees that hero, the game there has to take it.
// As the host (--serve, --script) the stand-in does the same to the joining game.
struct EnemyWalk {
    json::Value cfg;
    proto::EnemyState e;
    std::string level;
    double began = -1, next = 0, cx = 0, cy = 0, a0 = 0, still_since = -1;
    double hx = 0, hy = 0;
    bool over = false, done = false;
    int refused = 0;
    double kept = -1;   // since when it stands still and is after nobody
    double parked = -1; // "parks": s at the end as if its hero were far away: the enemy lies at the level's zero point, as build 276 told it

    void look(const proto::Message& m, uint8_t me, const std::optional<proto::PilotState>& host, double now, JsonLog& log)
    {
        const auto* es = std::get_if<proto::EnemyStates>(&m);
        if (!es || !cfg.is_object() || es->player == me) return;
        if (began >= 0) {
            for (const auto& x : es->list) if (x.id == e.id) {
                if (over && !done) { done = true; log.write("enemy_walk_back", JsonObj().add("s", now - began).add("n", x.number)); }
                else if (kept >= 0 && !done && x.number > e.number) {
                    over = done = true;
                    log.write("enemy_walk_noticed", JsonObj().add("s", now - kept).add("n", x.number).add("after_them", (x.flags & proto::kEnemyAlert) != 0));
                }
                else if (parked >= 0 && !over && x.number > e.number) { over = done = true; log.write("enemy_walk_back", JsonObj().add("s", now - began).add("n", x.number)); }
                else if (!over && x.number > e.number) { ++refused; e.number = x.number + 1; log.write("enemy_walk_taken", JsonObj().add("n", x.number)); }
            }
            return;
        }
        if (!host || host->level != es->level) return;
        if (std::hypot(host->x - hx, host->y - hy) > 100 || still_since < 0) { hx = host->x; hy = host->y; still_since = now; return; }
        if (now - still_since < 2.5) return;   // the host's hero has just been put there
        double best = cfg["near"].as_number(1500);
        const proto::EnemyState* it = nullptr;
        for (const auto& x : es->list) if (const double d = std::hypot(x.x - host->x, x.y - host->y); !(x.flags & proto::kEnemyLetGo) && d < best) { best = d; it = &x; }
        if (!it) return;
        e = *it;
        e.montage.clear();
        level = es->level;
        began = now;
        a0 = std::atan2(host->y - e.y, host->x - e.x);   // the circle lies behind the enemy, seen from the hero
        const double r = cfg["radius"].as_number(250);
        cx = e.x - r * std::cos(a0); cy = e.y - r * std::sin(a0);
        ++e.number;
        log.write("enemy_walk", JsonObj().add("id", e.id).add("n", e.number).add("off", best).add("x", e.x).add("y", e.y).add("z", e.z));
    }
    template <class Send>
    void tick(uint8_t me, const std::optional<proto::PilotState>& other, double now, JsonLog& log, Send&& send)
    {
        if (began < 0 || over || now < next) return;
        next = now + 0.1;
        const double t = now - began, r = cfg["radius"].as_number(250), v = cfg["speed"].as_number(250), a = a0 + v / r * t;
        const double s = cfg["s"].as_number(14), keep = cfg["keep"].as_number(0);
        const double parks = cfg["parks"].as_number(0);
        over = t > s + keep + parks;
        if (parks > 0 && t > s + keep) {
            if (parked < 0) { parked = now; log.write("enemy_walk_parked", JsonObj().add("s", t).add("refused", refused).add("x", e.x).add("y", e.y)); }
            e.x = e.y = e.z = e.vx = e.vy = e.vz = 0;
            e.flags = over ? proto::kEnemyLetGo : 0;
            say(me, now, over, send);
            if (over) log.write("enemy_walk_over", JsonObj().add("s", t).add("refused", refused));
            return;
        }
        if (keep > 0 && t > s) {
            if (kept < 0) { kept = now; log.write("enemy_walk_stands", JsonObj().add("s", t).add("refused", refused).add("x", e.x).add("y", e.y)); }
            e.vx = e.vy = e.vz = 0;
            if (other) e.yaw = static_cast<float>(std::atan2(other->y - e.y, other->x - e.x) * 57.29578);
            e.flags = over ? proto::kEnemyLetGo : 0;
            say(me, now, over, send);
            if (over) log.write("enemy_walk_over", JsonObj().add("s", t).add("refused", refused).add("x", e.x).add("y", e.y));
            return;
        }
        e.x = static_cast<float>(cx + r * std::cos(a)); e.y = static_cast<float>(cy + r * std::sin(a));
        e.vx = static_cast<float>(-v * std::sin(a)); e.vy = static_cast<float>(v * std::cos(a)); e.vz = 0;
        e.yaw = static_cast<float>(std::remainder(a * 57.29578 + 90, 360.0));
        e.flags = over ? proto::kEnemyLetGo : proto::kEnemyAlert;
        say(me, now, over, send);
        if (over) log.write("enemy_walk_over", JsonObj().add("s", t).add("refused", refused).add("x", e.x).add("y", e.y));
    }
    template <class Send>
    void say(uint8_t me, double now, bool reliable, Send&& send)
    {
        proto::EnemyStates m;
        m.player = me; m.level = level; m.t_ms = 1 + static_cast<uint32_t>(std::fmod(now * 1000.0, 4.0e9)); m.list = {e};
        send(m, reliable);
    }
};

int run_client(const Args& a, JsonLog& log, Recorder& rec)
{
    std::string err;
    json::Value script;
    if (!a.script.empty()) { script = load_json(a.script, err); if (!err.empty()) { log.write("error", JsonObj().add("what", err)); return 1; } }
    SimTransport* sim = nullptr;
    auto t = make_transport(a, 0, log, sim, err);
    if (!t) { log.write("error", JsonObj().add("what", err)); return 1; }
    int invalid = 0;
    std::map<std::string, int> counts;
    std::unique_ptr<net::Link> lp;
    // Nouveau lien (nouvelle époque) : connexion initiale, puis reconnexion simulée (phase 5).
    auto make_link = [&] {
        lp = std::make_unique<net::Link>(*t, a.connect);
        lp->on_invalid = [&](const std::string& why) { ++invalid; log.write("invalid", JsonObj().add("why", why)); };
        lp->on_sent = [&](const proto::Message& m, bool) { rec.write("c2h", m); if (!std::holds_alternative<proto::EnemyStates>(m)) log.write("send", JsonObj().raw("msg", proto::to_json(m))); };
        lp->on_delivered = [&](const proto::Message& m) { rec.write("h2c", m); if (!std::holds_alternative<proto::EnemyStates>(m)) log.write("recv", JsonObj().raw("msg", proto::to_json(m))); };
        lp->on_protocol_mismatch = [&](uint16_t v) { ++counts["protocol_mismatches"]; log.write("protocol_mismatch", JsonObj().add("host_protocol", v)); };
    };
    make_link();

    proto::Hello hello;
    hello.game_build = static_cast<uint32_t>(script["game_build"].as_int(23765773));
    hello.mod_version = script["mod_version"].as_string("current");
    if (hello.mod_version == "current") hello.mod_version = e33::version_name();   // the same GitHub build as this one
    for (size_t i = 0; i < script["gameplay_mods"].size(); ++i) hello.gameplay_mods.push_back(script["gameplay_mods"][i].as_string());
    hello.player_name = script["player_name"].as_string("FakeClient");
    hello.instance_id = 0xFA4E;
    // Session (phase 4) : "join" demande l'instantané de l'hôte ; "session" : le run ne s'arrête pas au premier
    // BattleEnd mais quand l'hôte se tait (jeu fermé), puis vérifie "expect" sur les compteurs ci-dessous.
    hello.join = script["join"].as_bool(false);
    const bool session = script["session"].as_bool(false);
    // "packet_protocol" : se présenter avec une autre version de protocole (paquets d'en-tête seul) : l'hôte doit
    // répondre avec la sienne (refus clair) sans créer de joueur.
    const int fake_proto = static_cast<int>(script["packet_protocol"].as_int(0));
    if (!fake_proto) lp->send(hello);
    // "disconnect" : {"at_turn":N, "mode":"bye"|"vanish", "silence_s":S, "reconnect":true, "join":true}
    // Au début du tour N (avant de jouer), le faux client quitte (Bye) ou se tait (plus aucun paquet) ; il revient
    // ensuite comme un nouveau processus (nouvelle époque, Hello avec "rejoindre").
    const json::Value& dc = script["disconnect"];
    double silent_until = -1, reconnect_at = -1;
    double ready_at = -1;
    struct BuildIn { proto::BuildOffer offer; std::vector<uint8_t> data; uint32_t got = 0; };
    std::optional<BuildIn> build_in;
    std::vector<uint8_t> last_build;
    std::vector<std::vector<uint8_t>> all_builds;
    std::map<std::string, uint8_t> hero_owner;   // the host's map outside fights
    std::map<std::string, int> hero_back;        // how often a hero went to another player and came back to this one
    size_t build_sends = 0;
    size_t econ_sends = 0;
    uint32_t ready_battle = 0;
    int stalled = 0;
    bool disconnected = false;
    struct Inbound { uint32_t xfer = 0, size = 0, got = 0; uint64_t hash = 0; std::string level; std::vector<uint8_t> data; };
    std::optional<Inbound> inbound;
    bool session_errors = false;
    const json::Value& tp = script["take_pilot"];
    //   "own_hero": {"hero":"Lune","behind_s":0.6,"circle":250}   the fake player walks as their own hero: the leader's way,
    //                                       behind_s later; once the leader has stood still for 3 s, circles of that radius (units).
    const json::Value& oh = script["own_hero"];
    std::deque<std::pair<double, proto::PilotState>> host_way;
    Copycat copy;
    double oh_next = 0, oh_last = 0, oh_x = 0, oh_y = 0, oh_moved = 0, oh_angle = 0;
    std::string oh_level;
    uint32_t oh_seq = 0;
    //   "own_hero": {..., "fight_after_still_s": 10}   once, when the leader has stood still that long: takes the lead and asks the host for a fight
    //                                       with the closest enemy, as the mod does when an enemy catches this player (free walking).
    bool oh_fought = false;
    double oh_fight_at = 0, oh_back_at = 0;                // the lead goes back to the host 3 s after that fight (0: not yet, -1: done)
    //   "own_hero": {..., "plan": [{"after_s":15,"at":[x,y,z],"interact":"<actor path>"}, {"after_s":30,"at":[..],"level":"..","spawn":".."}]}
    //                                       things she does by herself, one after the other, counted from joining: she stands at that place, takes the
    //                                       lead and picks up that item or leaves the area, and gives the lead back as the mod does.
    //   or {"replay":"<recording-client.jsonl>","part":"talk"|"cutscene","in_level":"..","after_s":8}   what a real game sent when a person started the
    //                                       first one of that kind, at the same pace and from the same place, once the host has been in that level so long.
    const json::Value& plan = oh["plan"];
    size_t plan_at = 0, bag_asks = 0;
    std::vector<ScenePart> parts(plan.is_array() ? plan.size() : 0);
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!plan[i]["replay"].is_string()) continue;
        const std::string why = load_scene_part(plan[i]["replay"].as_string(), plan[i]["part"].as_string("talk") == "cutscene", parts[i]);
        log.write("plan_part", JsonObj().add("step", static_cast<int64_t>(i)).add("messages", static_cast<int64_t>(parts[i].lines.size())).add("scene", parts[i].name).add("error", why));
        if (!why.empty()) { std::fprintf(stderr, "plan step %zu: %s\n", i, why.c_str()); return 1; }
    }
    //                                       "at_once":true: she waits there until the host touches something, and does hers in the same moment.
    double level_since = 0, host_interact_at = -1;
    std::string level_was;
    double plan_t = 0, plan_acted = 0;
    std::optional<proto::PilotState> last_host_state;
    EnemyWalk enemy_walk;
    enemy_walk.cfg = script["enemy_walk"];
    proto::PilotState pilot_base;
    double joined_at = -1, pilot_t0 = -1, next_pilot_send = 0;
    bool pilot_requested = false;
    double pause_off_at = -1;
    double narr_end_at = -1;
    proto::WorldInteract shot_back{};
    double shot_back_at = 0;
    uint32_t narr_seq = 0;
    proto::NarrativeKind narr_kind = proto::NarrativeKind::Cinematic;
    uint32_t pilot_seq = 0;
    std::vector<std::pair<double, proto::Message>> later;   // envois différés (aperçu de l'action, puis l'action)
    // Attentes de l'hôte (essai à deux PC du 2026-10-22, client figé par la barrière, hôte figé en attente) :
    //   "no_ready": true                    ne jamais envoyer BattleReady (client qui n'entre jamais dans le combat) ;
    //   "narrative": {"on":"welcome"|"battle_notice"|"battle_start","after_s":2,"s":30,"kind":"dialogue"|"cinematic"}
    //                                       scène propre au faux client, after_s après l'événement "on" ;
    //   "ready_after_narrative": true       BattleReady retenu tant que cette scène dure (on ne lance pas un combat en pleine scène) ;
    //   "stuck_at_turn": N                  à partir du tour N : plus rien (ni tour, ni hash, ni défense), lien gardé vivant ;
    //   "defense_delay_ms": D, "defense_delay_every": K   une défense sur K envoyée D ms après la demande (propriétaire en retard).
    //   "reading": {"from_turn": 5, "s": 20, "share": true}   au premier tour ennemi à partir de from_turn, le joueur lit une carte
    //                                       de tutoriel s secondes : plus aucune réponse pendant ce temps (envoyées ensuite) ;
    //                                       share : sa pause est annoncée (PauseState), comme le mod avec -e33tutorialpause=1.
    TalkSteps talk{script["steps"], script["talk_along"], {script["scene_along"]}};
    const json::Value& reading = script["reading"];
    double read_until = -1;   // -1 : pas encore lue
    const bool no_ready = script["no_ready"].as_bool(false);
    const bool ready_after_narr = script["ready_after_narrative"].as_bool(false);
    const json::Value& own_narr = script["narrative"];
    const std::string own_narr_on = own_narr["on"].as_string("welcome");
    double own_narr_from = -1, own_narr_end = -1;   // instant de l'événement "on", fin de la scène
    int own_narr_state = 0;   // 0 pas commencée, 1 en cours, 2 finie
    const int stuck_at = static_cast<int>(script["stuck_at_turn"].as_int(0));
    const bool hash_echo = script["hash_echo"].as_bool(true);
    bool stuck = false;
    const double def_delay_s = script["defense_delay_ms"].as_number(0) / 1000.0;
    const int def_delay_every = std::max<int>(1, static_cast<int>(script["defense_delay_every"].as_int(1)));
    // --turn-lag : tours ennemis (TurnStart reçu) et début de chacun ici (StateHash renvoyé turn_lag s après celui de l'hôte).
    std::map<uint32_t, bool> enemy_turn;
    std::map<uint32_t, proto::Unit> turn_actor;                       // --done-hits : combattant de chaque tour (TurnStart)
    std::map<uint32_t, std::map<uint8_t, uint16_t>> done_answered;    // --done-hits : tour -> emplacement -> coups répondus
    std::set<uint32_t> done_sent;                                     // --done-hits : tours dont la fin d'action est annoncée
    std::map<uint32_t, double> my_turn_at;

    std::vector<std::string> defense;
    for (size_t i = 0; i < script["defense"].size(); ++i) defense.push_back(script["defense"][i].as_string("fail"));
    if (defense.empty()) defense = {"parry"};
    // "defense_turns": [["parry"], ["dodge", "parry"]] : un plan par tour ennemi, un résultat par coup du héros dans ce tour (comme le test
    // runner) ; remplace "defense".
    std::vector<std::vector<std::string>> defense_turns;
    for (size_t i = 0; i < script["defense_turns"].size(); ++i) {
        defense_turns.emplace_back();
        for (size_t k = 0; k < script["defense_turns"][i].size(); ++k) defense_turns.back().push_back(script["defense_turns"][i][k].as_string("fail"));
        if (defense_turns.back().empty()) defense_turns.back().push_back("fail");
    }
    // "hero_low": ["Noah", "Lune", …] : à chaque tour ennemi (cyclique), ce héros prend les coups et les autres esquivent ; tous esquivent si
    // un héros est mort au début du tour (instantané de l'hôte). Même règle que "hero_low" du test runner ; remplace "defense".
    std::vector<std::string> hero_low;
    for (size_t i = 0; i < script["hero_low"].size(); ++i) hero_low.push_back(script["hero_low"][i].as_string(""));
    // "" in hero_low: "defense_turns" decides that turn. "moves_from": part of an enemy's class; on its turns, not counted in the plans, "moves"
    // ([{"Lune": "parry", "Sciel": "fail"}, …]) says what each hero does. The next entry comes once all heroes of "moves_next" were hit in one turn.
    const std::string moves_from = script["moves_from"].as_string("");
    const json::Value& moves = script["moves"];
    const json::Value& moves_next = script["moves_next"];
    std::set<uint32_t> moves_turns;                                    // turns of that enemy
    size_t move = 0;                                                   // current entry
    std::set<std::string> moves_hit;                                   // classes of the heroes hit on that enemy's last turn
    std::map<uint32_t, bool> hero_dead;                                // tour -> un héros mort dans l'instantané
    std::vector<std::pair<uint8_t, uint8_t>> open_parts;              // "parts" : zones touchables des ennemis (emplacement, indice), dernier instantané
    std::map<std::string, size_t> part_shots;
    // Actions : même format que les scénarios du test runner ({hero, type, skill|item, target, combo}).
    const json::Value& actions = script["actions"];
    std::map<std::string, size_t> action_index;
    bool uses_ap = false;
    for (size_t i = 0; i < actions.size(); ++i) uses_ap = uses_ap || actions[i]["ap"].as_int(0) > 0;
    std::map<uint8_t, double> turn_ap;                                // PA de chaque héros au début du tour (instantané de l'hôte)
    std::optional<proto::TurnStart> held;                             // tour d'un héros en attente de son instantané
    std::optional<proto::Message> released;

    // Réponse de ce joueur : retenue jusqu'à la fin de sa lecture ("reading").
    auto reply = [&](const proto::Message& msg) {
        if (now_s() < read_until) { later.emplace_back(read_until, msg); ++counts["replies_held"]; }
        else lp->send(msg);
    };

    uint8_t my_id = 0xFF;
    std::vector<proto::SpotOwner> owners;
    std::vector<proto::Owners> next_owners;
    int defense_index = 0, turns_played = 0;
    bool ended = false, rejected = false;
    double ended_at = -1;
    const double deadline = now_s() + a.timeout;
    auto spot_of_hero = [&](const std::string& name) -> int {
        for (auto& o : owners) if (o.character.find(name) != std::string::npos) return o.spot;
        return -1;
    };
    auto hero_of_spot = [&](uint8_t spot) -> std::string {
        for (auto& o : owners) if (o.spot == spot) return o.character;
        return {};
    };
    while ((ended_at < 0 || now_s() < ended_at + 3.0) && now_s() < deadline) {
        net::Datagram d;
        // Déconnecté (silence simulé) : comme un processus mort, rien n'est lu ni envoyé.
        if (disconnected) {
            while (t->poll(d)) {}
            if (reconnect_at > 0 && now_s() >= reconnect_at) {
                reconnect_at = -1;
                disconnected = false;
                make_link();
                proto::Hello h2 = hello;
                h2.join = dc["join"].as_bool(true);
                h2.instance_id = 0xFA4F;
                lp->send(h2);
                ++counts["reconnects"];
                log.write("reconnect", JsonObj().add("join", h2.join));
            } else if (reconnect_at < 0 && silent_until > 0 && now_s() >= silent_until) {
                ended = true;                 // pas de retour prévu : fin du faux client
                ended_at = now_s() - 3.0;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        if (fake_proto) {
            // Paquet d'en-tête seul d'une autre version, toutes les 0,5 s ; l'hôte répond avec sa version.
            static double next_probe = 0;
            if (now_s() >= next_probe) {
                next_probe = now_s() + 0.5;
                auto pkt = net::Link::version_packet(0xBEEF);
                pkt[4] = static_cast<uint8_t>(fake_proto); pkt[5] = static_cast<uint8_t>(fake_proto >> 8);
                t->send(a.connect, pkt.data(), pkt.size());
                ++counts["version_probes"];
            }
            while (t->poll(d)) {
                if (d.peer != a.connect) continue;
                const uint16_t pv = net::Link::packet_protocol(d.data.data(), d.data.size());
                ++counts[pv == proto::kProtocolVersion ? "version_replies" : "other_replies"];
                proto::Message ignored;
                lp->on_datagram(d.data.data(), d.data.size(), now_s());
                while (lp->pop(ignored)) ++counts["messages_while_mismatched"];
            }
            if (ended_at < 0 && (counts["version_replies"] >= 1 || counts["version_probes"] >= 240)) { ended = true; ended_at = now_s() - 2.0; }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        while (t->poll(d)) if (d.peer == a.connect) lp->on_datagram(d.data.data(), d.data.size(), now_s());
        proto::Message m;
        // Actions avec "ap" : le début du tour de nos héros attend l'instantané du même tour (il porte leurs PA). Son contenu suffit
        // pour choisir, l'instantané lui-même n'est pas utilisé ailleurs ici.
        auto next_message = [&]() -> bool {
            if (released) { m = *released; released.reset(); return true; }
            if (!lp->pop(m)) return false;
            if (auto* ow = std::get_if<proto::Owners>(&m); ow && ow->battle_id != 0) next_owners.push_back(*ow);
            if (auto* t0 = std::get_if<proto::TurnStart>(&m))
                for (auto it = next_owners.begin(); it != next_owners.end();) {   // heroes who changed hands in the fight
                    if (it->from_turn > t0->turn) { ++it; continue; }
                    for (auto& o : it->owners) {
                        const auto was = std::find_if(owners.begin(), owners.end(), [&](const proto::SpotOwner& x) { return x.spot == o.spot; });
                        if (was != owners.end()) was->player_id = o.player_id; else owners.push_back(o);
                    }
                    ++counts["fight_owner_changes"];
                    it = next_owners.erase(it);
                }
            if (auto* st = std::get_if<proto::StateSync>(&m)) {
                open_parts.clear();
                for (auto& u : st->units) {
                    if (u.unit.kind == proto::ActorKind::Hero) { if (u.dead) hero_dead[st->turn] = true; continue; }
                    for (size_t i = 0; !u.dead && i < u.parts.size(); ++i)
                        if (u.parts[i].present && std::any_of(u.parts[i].coll.begin(), u.parts[i].coll.end(), [](uint8_t v) { return v != 0; }))
                            open_parts.emplace_back(u.unit.spot, static_cast<uint8_t>(i));
                }
                std::sort(open_parts.begin(), open_parts.end());
            }
            if (!uses_ap) return true;
            if (auto* st = std::get_if<proto::StateSync>(&m)) {
                for (auto& u : st->units) if (u.unit.kind == proto::ActorKind::Hero) turn_ap[u.unit.spot] = u.ap;
                if (held && held->turn <= st->turn) { released = *held; held.reset(); }
            } else if (auto* ts = std::get_if<proto::TurnStart>(&m); ts && ts->kind == proto::ActorKind::Hero) {
                held = *ts;
                m = proto::Ping{};
            }
            return true;
        };
        while (next_message()) {
            talk.look(m, my_id, now_s(), log);
            enemy_walk.look(m, my_id, last_host_state, now_s(), log);
            if (auto* w = std::get_if<proto::Welcome>(&m)) {
                my_id = w->player_id;
                if (own_narr_on == "welcome" && own_narr_from < 0) own_narr_from = now_s();
                ++counts["welcomes"];
            } else if (auto* r = std::get_if<proto::Reject>(&m)) {
                log.write("rejected", JsonObj().add("detail", r->detail).add("reason", static_cast<int>(r->reason)));
                ++counts["rejects"];
                // "expect_reject" : refus attendu (test de version), avec ce texte dans le détail.
                const std::string want = script["expect_reject"].as_string("");
                rejected = want.empty() || r->detail.find(want) == std::string::npos;
                ended = true;
                ended_at = now_s() - 3.0;
            } else if (auto* fa = std::get_if<proto::ActionCommand>(&m); fa && fa->forced) {
                ++counts["forced_actions"];
            } else if (auto* bo = std::get_if<proto::BuildOffer>(&m)) {
                build_in = BuildIn{*bo, std::vector<uint8_t>(bo->size), 0};
                ++counts["build_offers"];
                if (bo->reason == "not yours") ++counts["build_rejections"];
            } else if (auto* bc = std::get_if<proto::BuildChunk>(&m)) {
                if (!build_in || bc->xfer != build_in->offer.xfer || bc->offset != build_in->got || bc->offset + bc->data.size() > build_in->offer.size) { session_errors = true; continue; }
                std::copy(bc->data.begin(), bc->data.end(), build_in->data.begin() + bc->offset);
                build_in->got += static_cast<uint32_t>(bc->data.size());
                if (build_in->got == build_in->offer.size) {
                    if (fnv64(build_in->data) != build_in->offer.hash) session_errors = true;
                    else { ++counts["builds_received_ok"]; last_build = build_in->data; all_builds.push_back(last_build); }
                    build_in.reset();
                }
            } else if (auto* ed = std::get_if<proto::EconomyDelta>(&m)) {
                ++counts[ed->rejected ? "economy_rejections" : "economy_received"];
                for (const auto& p : ed->parts) if (p.key == "rest") log.write("rest_received", JsonObj().add("from", static_cast<int>(ed->origin)));
            } else if (std::get_if<proto::WorldHash>(&m)) {
                ++counts["world_hashes"];
            } else if (std::get_if<proto::FlagSet>(&m)) {
                ++counts["flags_received"];   // D38 : drapeaux du pilote (rien à écrire ici)
            } else if (std::get_if<proto::WorldLeaves>(&m)) {
                ++counts["world_leaves_received"];
            } else if (std::get_if<proto::JoinWait>(&m)) {
                ++counts["join_waits"];
            } else if (auto* om = std::get_if<proto::Owners>(&m)) {
                ++counts["owner_updates"];
                for (auto& o : om->owners) {
                    if (o.player_id == my_id && hero_owner.count(o.character) && hero_owner[o.character] != my_id) ++hero_back[o.character];
                    hero_owner[o.character] = o.player_id;
                }
            } else if (auto* notice = std::get_if<proto::BattleStart>(&m); notice && notice->battle_id == 0) {
                ++counts["battle_notices"];   // avis précoce de l'hôte : le vrai BattleStart suit
                if (own_narr_on == "battle_notice" && own_narr_from < 0) own_narr_from = now_s();
            } else if (auto* bs = std::get_if<proto::BattleStart>(&m)) {
                owners = bs->owners;
                ++counts["battle_starts"];
                if (own_narr_on == "battle_start" && own_narr_from < 0) own_narr_from = now_s();
                // Démarrage coordonné : le faux client est « dans » le combat (ou un peu plus tard : "ready_delay_s").
                ready_at = no_ready ? -1 : now_s() + script["ready_delay_s"].as_number(0);
                if (no_ready) ++counts["ready_withheld"];
                ready_battle = bs->battle_id;
                if (!bs->world_enemy.empty()) ++counts["world_battles"];
            } else if (auto* ts = std::get_if<proto::TurnStart>(&m)) {
                enemy_turn[ts->turn] = ts->kind == proto::ActorKind::Enemy;
                if (!moves_from.empty() && moves.size() > 0 && ts->kind == proto::ActorKind::Enemy && ts->actor.find(moves_from) != std::string::npos
                    && moves_turns.insert(ts->turn).second) {
                    bool all = moves_next.size() > 0;
                    for (size_t i = 0; i < moves_next.size(); ++i)
                        all = all && std::any_of(moves_hit.begin(), moves_hit.end(), [&](const std::string& c) { return c.find(moves_next[i].as_string("?")) != std::string::npos; });
                    if (all) ++move;
                    moves_hit.clear();
                    log.write("moves", JsonObj().add("turn", ts->turn).add("entry", static_cast<int64_t>(move % moves.size())));
                }
                turn_actor[ts->turn] = {ts->kind, ts->index};
                if (reading.is_object() && read_until < 0 && ts->kind == proto::ActorKind::Enemy && ts->turn >= static_cast<uint32_t>(reading["from_turn"].as_int(5))) {
                    const bool share = reading["share"].as_bool(true);
                    read_until = now_s() + reading["s"].as_number(20);
                    if (share) {
                        lp->send(proto::PauseState{my_id, true, true});
                        later.emplace_back(read_until, proto::PauseState{my_id, false, true});
                    }
                    ++counts["readings"];
                    log.write("reading", JsonObj().add("turn", ts->turn).add("s", reading["s"].as_number(20)).add("share", share));
                }
                bool my_hero_turn = false;
                for (auto& o : owners) if (ts->kind == proto::ActorKind::Hero && o.spot == ts->index && o.player_id == my_id) my_hero_turn = true;
                if (dc.is_object() && !disconnected && counts["disconnects"] == 0 && ts->turn >= static_cast<uint32_t>(dc["at_turn"].as_int(3)) &&
                    (!dc["on_my_turn"].as_bool(false) || my_hero_turn)) {
                    const std::string mode = dc["mode"].as_string("vanish");
                    if (mode == "bye") {
                        lp->send(proto::Bye{"fake client leaves"});
                        for (int i = 0; i < 10; ++i) { lp->update(now_s() + 0.3 * i); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
                    }
                    disconnected = true;
                    ++counts["disconnects"];
                    silent_until = now_s() + dc["silence_s"].as_number(25);
                    if (dc["reconnect"].as_bool(false)) reconnect_at = silent_until;
                    log.write("disconnect", JsonObj().add("mode", mode).add("turn", ts->turn).add("silence_s", dc["silence_s"].as_number(25)));
                    break;
                }
                if (script["pause_in_battle"].is_object() && pause_off_at < 0 && ts->turn == static_cast<uint32_t>(script["pause_in_battle"]["turn"].as_int(3))) {
                    lp->send(proto::PauseState{my_id, true, true});
                    pause_off_at = now_s() + script["pause_in_battle"]["s"].as_number(3);
                    ++counts["pauses_sent"];
                }
                if (stuck_at > 0 && !stuck && ts->turn >= static_cast<uint32_t>(stuck_at)) {
                    stuck = true;
                    ++counts["stuck"];
                    log.write("stuck", JsonObj().add("turn", ts->turn));
                }
                if (stuck) continue;
                bool mine = false;
                for (auto& o : owners) if (ts->kind == proto::ActorKind::Hero && o.spot == ts->index && o.player_id == my_id) mine = true;
                if (!mine) continue;
                // "stall" : N premiers tours de ses héros sans jouer (minuteur de tour de l'hôte).
                if (stalled < script["stall"].as_int(0)) { ++stalled; ++counts["turns_stalled"]; continue; }
                const std::string cls = hero_of_spot(ts->index);
                // Prochaine action scriptée pour ce héros ("hero" absent = tout héros).
                std::vector<size_t> candidates;
                for (size_t i = 0; i < actions.size(); ++i) {
                    const std::string h = actions[i]["hero"].as_string("");
                    if (h.empty() || cls.find(h) != std::string::npos) candidates.push_back(i);
                }
                proto::ActionCommand ac;
                ac.battle_id = ts->battle_id;
                ac.turn = ts->turn;
                ac.actor_spot = ts->index;
                ac.action_type = 1;
                ac.targets = {{proto::ActorKind::Enemy, proto::kAutoSpot}};
                // "intent_preview" : {"delay_s":3} : aperçu de l'action (choix sans cible, puis avec cible) envoyé avant
                // elle, l'action partant delay_s plus tard (affichage « X prépare … » chez l'hôte).
                const json::Value& ip = script["intent_preview"];
                const double act_at = ip.is_object() ? now_s() + ip["delay_s"].as_number(3) : 0;
                uint16_t intent_seq = 0;
                auto preview = [&](double at, uint8_t type, const std::string& secondary, bool aiming, std::vector<proto::Unit> targets) {
                    if (!ip.is_object()) return;
                    proto::IntentPreview p;
                    p.battle_id = ts->battle_id; p.turn = ts->turn; p.spot = ts->index; p.seq = ++intent_seq;
                    p.action_type = type; p.secondary = secondary; p.aiming = aiming; p.targets = std::move(targets);
                    later.emplace_back(at, p);
                    ++counts["intent_previews_sent"];
                };
                // "intent_preview": {"menus": true | {"targets": ["enemy:0", …], "item_targets": ["hero:Lune", …]}} : état des menus (MenuState)
                // comme un joueur qui fouille la roue avant d'agir (miroir des menus chez l'hôte).
                const json::Value& mv = ip.is_object() ? ip["menus"] : json::Value();
                const bool menus = mv.is_object() || mv.as_bool(false);
                uint16_t menu_seq = 0;
                auto menu = [&](double at, proto::MenuPage page, uint8_t col, int8_t hover, uint8_t type, const std::string& sec, bool tgt,
                                std::vector<proto::Unit> targets) {
                    if (!menus) return;
                    proto::MenuState s;
                    s.battle_id = ts->battle_id; s.turn = ts->turn; s.spot = ts->index; s.seq = ++menu_seq;
                    s.page = page; s.column = col; s.hover = hover; s.action_type = type; s.secondary = sec; s.targeting = tgt;
                    s.targeting_type = tgt ? (targets.empty() || targets[0].kind == proto::ActorKind::Enemy ? 1 : 4) : 0;
                    s.targets = std::move(targets);
                    later.emplace_back(at, s);
                    ++counts["menu_states_sent"];
                };
                auto unit_of = [&](const std::string& t) -> std::optional<proto::Unit> {
                    if (t.rfind("enemy:", 0) == 0) return proto::Unit{proto::ActorKind::Enemy, static_cast<uint8_t>(std::atoi(t.c_str() + 6))};
                    if (t.rfind("hero:", 0) == 0) { const int sp = spot_of_hero(t.substr(5)); if (sp >= 0) return proto::Unit{proto::ActorKind::Hero, static_cast<uint8_t>(sp)}; }
                    return std::nullopt;
                };
                if (!candidates.empty()) {
                    const json::Value* actp = &actions[candidates[action_index[cls]++ % candidates.size()]];
                    // "ap" : PA voulus au début du tour, sinon "else" (attaque par défaut), comme le test runner.
                    static const json::Value plain;
                    while ((*actp)["ap"].as_int(0) > 0 && turn_ap[ts->index] + 0.01 < static_cast<double>((*actp)["ap"].as_int(0))) {
                        log.write("action_else", JsonObj().add("turn", ts->turn).add("ap", turn_ap[ts->index]).add("wanted", (*actp)["ap"].as_int(0)));
                        actp = (*actp)["else"].is_object() ? &(*actp)["else"] : &plain;
                    }
                    // Visée libre : même chronologie que le test runner (tirs à 1,5 s puis toutes les 1,2 s sur le premier
                    // ennemi, à 1 m du sol ; annulation 1,2 s après le dernier), puis l'action "then".
                    if ((*actp)["type"].as_string("") == "freeaim") {
                        const int shots = static_cast<int>((*actp)["shots"].as_int(1));
                        auto ev = [&](proto::FreeAimKind k, uint16_t seq, uint32_t t) {
                            proto::FreeAimEvent e;
                            e.battle_id = ts->battle_id; e.turn = ts->turn; e.spot = ts->index; e.kind = k; e.seq = seq; e.t_ms = t;
                            if (k == proto::FreeAimKind::Shot) {
                                e.z = 100.0; e.target = {proto::ActorKind::Enemy, 0};
                                if ((*actp)["parts"].as_bool(false) && !open_parts.empty()) {
                                    const auto& [sp, part] = open_parts[part_shots[cls]++ % open_parts.size()];
                                    e.target.spot = sp; e.part = part;
                                } else if ((*actp)["parts"].as_bool(false)) e.z = 42.0;   // tour 1 : même hauteur que le test runner (à 1 m : point faible du Portier touché ici seulement, 2026-12-29)
                            }
                            lp->send(e);
                        };
                        ev(proto::FreeAimKind::Start, 0, 0);
                        preview(now_s(), 0, "", true, {});
                        menu(now_s(), proto::MenuPage::FreeAim, 0, -1, 0, "", false, {});
                        const uint32_t end_ms = 1500 + static_cast<uint32_t>(shots) * 1200;
                        // "aim_points" : point visé (relatif au premier ennemi) toutes les 250 ms, qui balaie autour de lui.
                        if ((*actp)["aim_points"].as_bool(false)) {
                            for (uint32_t t = 250; t < end_ms; t += 250) {
                                proto::FreeAimEvent e;
                                e.battle_id = ts->battle_id; e.turn = ts->turn; e.spot = ts->index; e.kind = proto::FreeAimKind::Aim; e.t_ms = t;
                                e.y = 60.0 * ((t / 250) % 5) - 120.0; e.z = 100.0; e.target = {proto::ActorKind::Enemy, 0};
                                lp->send(e, false);
                                ++counts["aim_points_sent"];
                            }
                        }
                        for (int i = 1; i <= shots; ++i) {
                            const uint32_t t = 1500 + static_cast<uint32_t>(i - 1) * 1200;
                            ev(proto::FreeAimKind::Fire, static_cast<uint16_t>(i), t);
                            ev(proto::FreeAimKind::Shot, static_cast<uint16_t>(i), t);
                        }
                        ev(proto::FreeAimKind::Cancel, 0, end_ms);
                        static const json::Value attack;   // "then" absent : attaque
                        actp = (*actp)["then"].is_object() ? &(*actp)["then"] : &attack;
                    }
                    const json::Value& act = *actp;
                    const std::string type = act["type"].as_string("attack");
                    ac.action_type = static_cast<uint8_t>(type == "skill" ? 5 : type == "item" ? 3 : type == "skip" ? 6 : type == "flee" ? 4 : 1);
                    ac.secondary = act["skill"].is_string() ? act["skill"].as_string() : act["item"].as_string();
                    const std::string target = act["target"].as_string("auto");
                    if (target.rfind("hero:", 0) == 0) {
                        const int sp = spot_of_hero(target.substr(5));
                        if (sp >= 0) ac.targets = {{proto::ActorKind::Hero, static_cast<uint8_t>(sp)}};
                    }
                    const json::Value& combo = act["combo"];
                    for (size_t k = 0; combo.size() > 0 && k < 16; ++k) ac.combo.push_back(combo_bits(combo[k % combo.size()].as_string("success")));
                }
                if (ac.combo.empty()) ac.combo.assign(16, 1);   // par défaut : QTE réussis (comme DEBUG_ComboAutoSuccessCount)
                if (ip.is_object()) {
                    // Cible affichée : celle de l'action, sinon le premier ennemi (cible automatique résolue par l'hôte).
                    std::vector<proto::Unit> shown;
                    for (auto& u : ac.targets) shown.push_back(u.spot == proto::kAutoSpot ? proto::Unit{u.kind, 0} : u);
                    const double d = act_at - now_s();
                    preview(now_s() + d * 0.3, ac.action_type, ac.secondary, false, {});
                    preview(now_s() + d * 0.6, ac.action_type, ac.secondary, false, shown);
                    if (menus && ac.action_type != 6 && ac.action_type != 4) {
                        // Fouille de la roue : compétences (deux colonnes, survol), objets, gradient, retours ; puis le choix
                        // de l'action, son ciblage (annulé une fois, puis repris), le curseur sur chaque cible de "targets",
                        // et enfin la cible de l'action (l'action part à act_at par ActionCommand).
                        using P = proto::MenuPage;
                        const double t0 = now_s();
                        auto at = [&](double f) { return t0 + d * f; };
                        menu(at(0.02), P::Actions, 0, -1, 0, "", false, {});
                        menu(at(0.08), P::Skills, 0, -1, 5, "", false, {});
                        menu(at(0.14), P::Skills, 0, 1, 5, "", false, {});
                        menu(at(0.20), P::Skills, 1, -1, 5, "", false, {});
                        menu(at(0.26), P::Skills, 0, -1, 5, "", false, {});
                        menu(at(0.31), P::Actions, 0, -1, 0, "", false, {});
                        menu(at(0.36), P::Items, 0, -1, 3, "", false, {});
                        menu(at(0.41), P::Actions, 0, -1, 0, "", false, {});
                        menu(at(0.46), P::Gradient, 0, -1, 0, "", false, {});
                        menu(at(0.51), P::Actions, 0, -1, 0, "", false, {});
                        const P page = ac.action_type == 5 ? P::Skills : ac.action_type == 3 ? P::Items : P::Actions;
                        std::vector<proto::Unit> cursor;
                        if (mv.is_object()) {
                            const json::Value& list = ac.action_type == 3 && mv["item_targets"].size() > 0 ? mv["item_targets"] : mv["targets"];
                            for (size_t k = 0; k < list.size(); ++k) if (auto u = unit_of(list[k].as_string(""))) cursor.push_back(*u);
                        }
                        if (cursor.empty()) cursor = shown;
                        if (cursor.empty()) cursor = {{proto::ActorKind::Enemy, 0}};
                        if (page != P::Actions) menu(at(0.55), page, 0, -1, ac.action_type, "", false, {});
                        menu(at(0.60), page, 0, -1, ac.action_type, ac.secondary, true, {cursor.front()});
                        menu(at(0.65), page, 0, -1, ac.action_type, "", false, {});   // retour : ciblage annulé
                        menu(at(0.70), page, 0, -1, ac.action_type, ac.secondary, true, {cursor.front()});
                        for (size_t k = 0; k < cursor.size(); ++k)
                            menu(at(0.74 + 0.16 * static_cast<double>(k) / static_cast<double>(cursor.size())), page, 0, -1, ac.action_type, ac.secondary, true, {cursor[k]});
                        menu(at(0.93), page, 0, -1, ac.action_type, ac.secondary, true, shown.empty() ? std::vector<proto::Unit>{cursor.front()} : shown);
                    }
                    later.emplace_back(act_at, ac);
                } else {
                    reply(ac);
                }
                ++turns_played;
            } else if (auto* dq = std::get_if<proto::DefenseRequest>(&m)) {
                if (stuck) continue;
                if (a.done_hits > 0) {
                    // Action finie ici après N coups : fin d'action annoncée (une fois par tour), coups suivants sans réponse.
                    if (done_sent.count(dq->turn)) { ++counts["hits_after_done"]; continue; }
                    auto& answered = done_answered[dq->turn];
                    if (dq->hit > a.done_hits) {
                        proto::EnemyActionDone d;
                        d.battle_id = dq->battle_id;
                        d.turn = dq->turn;
                        if (auto it = turn_actor.find(dq->turn); it != turn_actor.end()) d.actor = it->second;
                        d.player = my_id;
                        for (auto& o : owners) if (o.player_id == my_id && d.hits.size() < 8) d.hits.push_back({o.spot, answered[o.spot]});
                        lp->send(d);
                        done_sent.insert(dq->turn);
                        ++counts["hits_missing"];
                        ++counts["enemy_done_sent"];
                        continue;
                    }
                    answered[dq->spot] = std::max<uint16_t>(answered[dq->spot], dq->hit);
                }
                if (a.missing_hits > 0 && dq->hit > a.missing_hits) {
                    // Coup absent ici : on est déjà au tour suivant (menu du héros ouvert), une seule fois par tour.
                    static std::set<uint32_t> ahead_sent;
                    ++counts["hits_missing"];
                    if (ahead_sent.insert(dq->turn).second) {
                        proto::MenuState ms;
                        ms.battle_id = dq->battle_id;
                        ms.turn = dq->turn + 1;
                        ms.spot = dq->spot;
                        ms.seq = 1;
                        lp->send(ms);
                        ++counts["ahead_menus"];
                    }
                    continue;
                }
                proto::DefenseResult dr;
                dr.battle_id = dq->battle_id;
                dr.turn = dq->turn;
                dr.spot = dq->spot;
                dr.hit = dq->hit;
                const int idx = defense_index++;
                std::string want = defense[static_cast<size_t>(idx) % defense.size()];
                size_t nth = 0;   // tours ennemis commencés jusqu'à celui-ci compris
                for (auto& [t, enemy] : enemy_turn) if (enemy && t <= dq->turn && !moves_turns.count(t)) ++nth;
                nth = std::max<size_t>(1, nth) - 1;
                if (!defense_turns.empty()) {
                    const auto& p = defense_turns[nth % defense_turns.size()];
                    want = p[static_cast<size_t>(std::max<int>(1, dq->hit) - 1) % p.size()];
                }
                if (const std::string low = hero_low.empty() ? "" : hero_low[nth % hero_low.size()]; !low.empty())
                    want = !hero_dead.count(dq->turn) && hero_of_spot(dq->spot).find(low) != std::string::npos ? "fail" : "dodge";
                if (moves_turns.count(dq->turn)) {
                    const std::string cls = hero_of_spot(dq->spot);
                    if (!dq->jumpable) moves_hit.insert(cls);   // as in the test runner: a jump attack tries neither parry nor dodge
                    want = "fail";
                    for (const auto& [hero, m] : moves[move % moves.size()].obj) if (cls.find(hero) != std::string::npos) want = m.as_string("fail");
                }
                dr.result = defense_of(want, dq->jumpable != 0);
                double at = now_s();
                if (def_delay_s > 0 && idx % def_delay_every == 0) { at += def_delay_s; ++counts["defenses_delayed"]; }
                // --turn-lag : le coup arrive ici au même moment de notre tour que chez l'hôte (turn_ms après le début de
                // son tour), donc pas avant notre propre début de tour + turn_ms.
                if (auto it = my_turn_at.find(dq->turn); a.turn_lag > 0 && it != my_turn_at.end()) {
                    const double hit_here = it->second + (dq->turn_ms == 0xFFFF ? 0.0 : dq->turn_ms / 1000.0);
                    if (hit_here > at) {
                        log.write("defense_lag", JsonObj().add("turn", dq->turn).add("spot", static_cast<int>(dq->spot)).add("hit", static_cast<int>(dq->hit))
                                                     .add("turn_ms", static_cast<int>(dq->turn_ms)).add("hold_ms", static_cast<int>((hit_here - at) * 1000.0)));
                        at = hit_here;
                        ++counts["defenses_lagged"];
                    }
                }
                if (at > now_s()) later.emplace_back(at, dr);
                else reply(dr);
            } else if (auto* sh = std::get_if<proto::StateHash>(&m)) {
                // Le faux client n'a pas d'état propre : il renvoie le hash de l'hôte ("hash_echo": false : jamais, pour
                // tester que ses menus et aperçus suffisent à prouver qu'il est dans son tour).
                if (!stuck && hash_echo) {
                    // --turn-lag : tour ennemi commencé ici turn_lag s plus tard (le StateHash renvoyé = notre début de tour).
                    if (a.turn_lag > 0 && enemy_turn[sh->turn] && !my_turn_at.count(sh->turn)) {
                        my_turn_at[sh->turn] = now_s() + a.turn_lag;
                        later.emplace_back(now_s() + a.turn_lag, *sh);
                        ++counts["turns_lagged"];
                    } else reply(*sh);
                }
            } else if (std::get_if<proto::BattleEnd>(&m)) {
                ++counts["battle_ends"];
                if (!session) {
                    ended = true;
                    ended_at = now_s();   // quelques secondes de plus pour les récompenses
                }
            } else if (std::get_if<proto::EnemyActionDone>(&m)) {
                ++counts["enemy_done_received"];   // fin d'action de l'hôte (D36) : rien à attendre ici
            } else if (auto* dc = std::get_if<proto::DefeatChoice>(&m)) {
                // Défaite (D33) : comme le vrai client, rien à choisir (il suit l'hôte chez lui ; ici, rien à faire).
                ++counts[dc->prompt == 1 ? (dc->yes ? "defeat_reserve_yes" : "defeat_reserve_no") : (dc->yes ? "defeat_retries" : "defeat_abandons")];
            } else if (auto* o = std::get_if<proto::SaveOffer>(&m)) {
                inbound = Inbound{o->xfer, o->size, 0, o->hash, o->level, std::vector<uint8_t>(o->size)};
                ++counts["save_offers"];
            } else if (auto* c = std::get_if<proto::SaveChunk>(&m)) {
                if (!inbound || c->xfer != inbound->xfer || c->offset != inbound->got || c->offset + c->data.size() > inbound->size) {
                    log.write("error", JsonObj().add("what", "bad save chunk").add("offset", c->offset));
                    session_errors = true;
                    continue;
                }
                std::copy(c->data.begin(), c->data.end(), inbound->data.begin() + c->offset);
                inbound->got += static_cast<uint32_t>(c->data.size());
                if (inbound->got == inbound->size) {
                    const uint64_t h = fnv64(inbound->data);
                    const bool gvas = inbound->size >= 4 && std::equal(inbound->data.begin(), inbound->data.begin() + 4, "GVAS");
                    log.write("snapshot", JsonObj().add("size", inbound->size).add("hash_ok", h == inbound->hash).add("gvas", gvas).add("level", inbound->level));
                    if (h != inbound->hash || !gvas) session_errors = true;
                    if (!a.save_out.empty()) {
                        std::ofstream f(a.save_out, std::ios::binary);
                        f.write(reinterpret_cast<const char*>(inbound->data.data()), static_cast<std::streamsize>(inbound->data.size()));
                    }
                    ++counts["snapshots"];
                    lp->send(proto::JoinReady{inbound->xfer, inbound->level});
                    joined_at = now_s();
                    inbound.reset();
                }
            } else if (auto* ps = std::get_if<proto::PilotState>(&m)) {
                ++counts["pilot_states"];
                last_host_state = *ps;
                if (oh["copy_s"].is_number()) copy.add(now_s(), *ps);
                else
                if (oh.is_object()) {
                    if (std::hypot(ps->vx, ps->vy) > 20) oh_moved = now_s();
                    if (!host_way.empty() && host_way.back().second.level != ps->level) host_way.clear();
                    host_way.emplace_back(now_s(), *ps);
                }
            } else if (std::get_if<proto::MapChange>(&m)) {
                ++counts["map_changes"];
            } else if (auto* wi = std::get_if<proto::WorldInteract>(&m)) {
                host_interact_at = now_s();
                if (script["shoot_back"].is_number()) {   // hits the same target that many seconds later (D78)
                    shot_back = *wi;
                    shot_back_at = now_s() + script["shoot_back"].as_number(3);
                    log.write("shot_heard", JsonObj().add("actor", wi->actor));
                }
                ++counts["interactions"];
            } else if (std::get_if<proto::DialogueChoice>(&m)) {
                ++counts["choices"];
            } else if (auto* ns = std::get_if<proto::NarrativeState>(&m)) {
                ++counts[ns->active ? "narratives_started" : "narratives_finished"];
                // "narrative_echo" : le faux client « regarde » la même cinématique et la finit hold_s s après l'hôte (barrière).
                if (script["narrative_echo"].is_object() && ns->player != my_id) {
                    if (ns->active) { lp->send(proto::NarrativeState{my_id, ns->kind, true, ++narr_seq}); narr_kind = ns->kind; ++counts["narratives_echoed"]; }
                    else narr_end_at = now_s() + script["narrative_echo"]["hold_s"].as_number(10);
                }
            } else if (std::get_if<proto::PauseState>(&m)) {
                ++counts["pauses"];
            } else if (std::get_if<proto::IntentPreview>(&m)) {
                ++counts["intent_previews_received"];   // aperçu des actions des héros de l'hôte
            } else if (std::get_if<proto::MenuState>(&m)) {
                ++counts["menu_states_received"];
            } else if (std::get_if<proto::AimView>(&m)) {
                ++counts["aim_views_received"];
            } else if (auto* pc = std::get_if<proto::PilotChange>(&m)) {
                ++counts["pilot_changes"];
                if (pc->pilot == my_id && my_id != 0xFF && last_host_state && pilot_t0 < 0) { pilot_t0 = now_s(); pilot_base = *last_host_state; }
                if (pc->pilot != my_id) pilot_t0 = -1;
            } else if (auto* bye = std::get_if<proto::Bye>(&m)) {
                log.write("bye", JsonObj().add("reason", bye->reason));
                if (session) { ended = true; ended_at = now_s() - 2.0; }
            } else if (auto* p = std::get_if<proto::Ping>(&m)) {
                lp->send(proto::Pong{p->t_us}, false);
            }
        }
        if (disconnected) continue;   // vient de se déconnecter : plus rien n'est envoyé
        // Envois différés arrivés à échéance, dans l'ordre de programmation.
        for (size_t i = 0; i < later.size();) {
            if (now_s() >= later[i].first) { lp->send(later[i].second); later.erase(later.begin() + static_cast<std::ptrdiff_t>(i)); }
            else ++i;
        }
        // "build_send" : [{"after_ok":1,"names":["Lune"]}, …] : renvoie le dernier état reçu comme proposition de ce joueur.
        // "from":1 the first state received instead; "back":"Lune" only once that hero was somebody else's and is this player's again.
        if (script["build_send"].is_array() && build_sends < script["build_send"].size() && !last_build.empty() &&
            counts["builds_received_ok"] >= script["build_send"][build_sends]["after_ok"].as_int(1) &&
            (!script["build_send"][build_sends]["back"].is_string() || hero_back[script["build_send"][build_sends]["back"].as_string("")] > 0)) {
            const json::Value& bs = script["build_send"][build_sends++];
            const size_t from = static_cast<size_t>(bs["from"].as_int(0));
            const std::vector<uint8_t> offered = from >= 1 && from <= all_builds.size() ? all_builds[from - 1] : last_build;
            proto::BuildOffer o;
            o.xfer = 0xF0000000u + static_cast<uint32_t>(build_sends);
            o.origin = my_id;
            o.size = static_cast<uint32_t>(offered.size());
            o.hash = fnv64(offered);
            o.reason = "fake client";
            for (size_t i = 0; i < bs["names"].size(); ++i) o.names.push_back({bs["names"][i].as_string(), 0});
            lp->send(o);
            for (uint32_t off = 0; off < offered.size(); off += proto::kMaxChunk) {
                proto::BuildChunk c;
                c.xfer = o.xfer;
                c.offset = off;
                c.data.assign(offered.begin() + off, offered.begin() + off + std::min<size_t>(proto::kMaxChunk, offered.size() - off));
                lp->send(c);
            }
            ++counts["builds_sent"];
        }
        // "economy_send" : [{"after_s":10,"parts":{"gold":-100}}, …] : dépenses de ce joueur (après l'entrée dans la partie).
        if (script["economy_send"].is_array() && joined_at >= 0 && econ_sends < script["economy_send"].size() &&
            now_s() - joined_at > script["economy_send"][econ_sends]["after_s"].as_number(10)) {
            const json::Value& es = script["economy_send"][econ_sends++];
            proto::EconomyDelta d;
            d.seq = static_cast<uint32_t>(econ_sends);
            d.origin = my_id;
            for (const auto& [k, v] : es["parts"].obj) d.parts.push_back({k, v.as_int()});
            lp->send(d);
            ++counts["economy_sent"];
        }
        // Scène propre au faux client ("narrative"), comme un dialogue ou une cinématique que l'hôte n'a pas.
        if (own_narr.is_object() && own_narr_from >= 0 && my_id != 0xFF) {
            const auto kind = own_narr["kind"].as_string("dialogue") == "cinematic" ? proto::NarrativeKind::Cinematic : proto::NarrativeKind::Dialogue;
            if (own_narr_state == 0 && now_s() - own_narr_from >= own_narr["after_s"].as_number(0)) {
                lp->send(proto::NarrativeState{my_id, kind, true, ++narr_seq});
                own_narr_state = 1;
                own_narr_end = now_s() + own_narr["s"].as_number(30);
                ++counts["own_narratives"];
            } else if (own_narr_state == 1 && now_s() >= own_narr_end) {
                lp->send(proto::NarrativeState{my_id, kind, false, ++narr_seq});
                own_narr_state = 2;
            }
        }
        if (ready_at >= 0 && now_s() >= ready_at && !(ready_after_narr && own_narr_state == 1)) {
            lp->send(proto::BattleReady{ready_battle, my_id}); ready_at = -1; ++counts["ready_sent"];
        }
        // "resync_after_s" : une fois entré, demande un nouvel instantané (désync d'exploration simulée).
        if (joined_at >= 0 && counts["resyncs_sent"] == 0 &&
            ((script["resync_after_s"].is_number() && now_s() - joined_at > script["resync_after_s"].as_number(10)) ||
             (script["resync_after_hashes"].is_number() && counts["world_hashes"] >= script["resync_after_hashes"].as_int(2)))) {
            lp->send(proto::ResyncRequest{"fake client test"});
            ++counts["resyncs_sent"];
        }
        if (shot_back_at > 0 && now_s() >= shot_back_at) { lp->send(shot_back); shot_back_at = 0; log.write("shot_back", JsonObj().add("actor", shot_back.actor)); }
        if (narr_end_at > 0 && now_s() >= narr_end_at) { lp->send(proto::NarrativeState{my_id, narr_kind, false, ++narr_seq}); narr_end_at = 0; ++counts["narratives_echoed"]; }
        if (pause_off_at > 0 && now_s() >= pause_off_at) { lp->send(proto::PauseState{my_id, false, true}); pause_off_at = 0; ++counts["pauses_sent"]; }
        if (oh["copy_s"].is_number() && joined_at >= 0) {   // "own_hero": {"hero":"Lune","copy_s":4}: does everything the host's hero did, that much later
            if (copy.ready(now_s())) {
                proto::PilotState st = copy.next(now_s(), oh["copy_s"].as_number(4));
                st.pilot = my_id; st.chr = oh["hero"].as_string("Lune"); st.seq = ++oh_seq;
                st.t_ms = 1 + static_cast<uint32_t>(std::fmod(now_s() * 1000.0, 4.0e9));
                lp->send(st, false);
                ++counts["own_states_sent"];
            }
        } else if (oh.is_object() && joined_at >= 0 && !host_way.empty() && now_s() >= oh_next && now_s() - host_way.back().first < 2.0) {
            const double t_now = now_s(), step = std::clamp(t_now - oh_last, 0.0, 0.2), circle = oh["circle"].as_number(0);
            oh_next = t_now + 0.05;
            if (oh_fought && oh_back_at == 0 && (t_now - oh_last > 5 || t_now - oh_fight_at > 20)) oh_back_at = t_now + 3;   // the host walks again
            if (oh_back_at > 0 && t_now >= oh_back_at) { oh_back_at = -1; lp->send(proto::PilotRequest{0}); ++counts["lead_given_back"]; }
            oh_last = t_now;
            while (host_way.size() > 1 && host_way[1].first <= t_now - oh["behind_s"].as_number(0.6)) host_way.pop_front();
            proto::PilotState st = host_way.front().second;
            double tx = st.x, ty = st.y;
            const bool circling = circle > 0 && t_now - oh_moved > 3.0;
            if (circling) {
                oh_angle += 250.0 / circle * step;
                tx += circle * std::cos(oh_angle);
                ty += circle * std::sin(oh_angle);
            }
            if (oh_level != st.level || std::hypot(tx - oh_x, ty - oh_y) > 900) { oh_level = st.level; oh_x = tx; oh_y = ty; }   // new place, or the leader was put elsewhere
            const double dx = tx - oh_x, dy = ty - oh_y, d = std::hypot(dx, dy);
            const double sp = std::min(step > 0 ? d / step : 0.0, d > 150 ? 700.0 : std::max(350.0, std::hypot(st.vx, st.vy) * 1.05));
            if (d > 1) {
                oh_x += dx / d * sp * step; oh_y += dy / d * sp * step;
                st.vx = dx / d * sp; st.vy = dy / d * sp; st.yaw = std::atan2(dy, dx) * 57.29578;
            } else st.vx = st.vy = 0;
            if (st.level != level_was || level_since == 0) { level_was = st.level; level_since = t_now; }
            if (plan.is_array() && plan_at < plan.size() && plan[plan_at]["replay"].is_string()) {
                const ScenePart& part = parts[plan_at];
                if (st.level == plan[plan_at]["in_level"].as_string("") && (plan_t > 0 || t_now - level_since >= plan[plan_at]["after_s"].as_number(5))) {
                    const bool at_once = plan[plan_at]["at_once"].as_bool(false);
                    if (plan_t == 0) { plan_t = t_now; plan_acted = 0; if (at_once) log.write("plan_waits", JsonObj().add("step", static_cast<int64_t>(plan_at))); }
                    if (at_once && plan_acted == 0) { if (host_interact_at > plan_t) plan_t = host_interact_at - 2.0; else plan_t = std::max(plan_t, t_now - 1.0); }
                    oh_x = part.x; oh_y = part.y; st.z = part.z; st.vx = st.vy = st.vz = 0; st.move = 1;
                    size_t next = static_cast<size_t>(plan_acted);
                    while (next < part.lines.size() && t_now - plan_t - 2.0 >= part.lines[next].t) {   // 2 s: she is seen there first
                        lp->send(part.lines[next].msg);
                        log.write("plan_sent", JsonObj().add("step", static_cast<int64_t>(plan_at)).add("type", proto::type_name(proto::type_of(part.lines[next].msg))).add("t", part.lines[next].t));
                        ++next;
                    }
                    plan_acted = static_cast<double>(next);
                    if (next >= part.lines.size()) {
                        log.write("plan_lead_back", JsonObj().add("step", static_cast<int64_t>(plan_at)));
                        ++plan_at; plan_t = plan_acted = 0; level_since = t_now;
                    }
                }
            } else if (plan.is_array() && plan_at < plan.size() && t_now - joined_at >= plan[plan_at]["after_s"].as_number(0)) {
                const json::Value& todo = plan[plan_at];
                const auto ask_bag = [&] { lp->send(proto::WorldLeavesRequest{static_cast<uint32_t>(++bag_asks), {"inventory2", "gold"}}); };   // what the host's bag holds
                if (plan_t == 0) { plan_t = t_now; ask_bag(); }
                const std::string away = todo["level"].as_string("");
                const bool there = !away.empty() && host_way.back().second.level == away;
                if (!there) { oh_x = todo["at"][0].as_number(0); oh_y = todo["at"][1].as_number(0); st.z = todo["at"][2].as_number(0); st.vx = st.vy = st.vz = 0; st.move = 1; }
                if (plan_acted == 0 && t_now - plan_t > 2) {
                    plan_acted = t_now;
                    lp->send(proto::PilotRequest{my_id});
                    if (away.empty()) lp->send(proto::WorldInteract{static_cast<uint32_t>(plan_at + 1), todo["interact"].as_string(""), false});
                    else lp->send(proto::MapChange{static_cast<uint32_t>(plan_at + 1), away, todo["spawn"].as_string("")});
                    log.write("plan_done", JsonObj().add("step", static_cast<int64_t>(plan_at)).add("what", away.empty() ? todo["interact"].as_string("") : away));
                } else if (plan_acted > 0 && (away.empty() ? t_now - plan_acted > 3 : there)) {
                    lp->send(proto::PilotRequest{0});
                    if (away.empty()) ask_bag();
                    log.write("plan_lead_back", JsonObj().add("step", static_cast<int64_t>(plan_at)));
                    ++plan_at; plan_t = plan_acted = 0;
                }
            }
            st.x = oh_x; st.y = oh_y;
            if (circling) { st.vz = 0; st.move = 1; }
            st.pilot = my_id;
            st.seq = ++oh_seq;
            st.chr = oh["hero"].as_string("Lune");
            st.t_ms = 1 + static_cast<uint32_t>(std::fmod(t_now * 1000.0, 4.0e9));
            lp->send(st, false);
            ++counts["own_states_sent"];
            if (const double after = oh["fight_after_still_s"].as_number(0); after > 0 && !oh_fought && oh_moved > 0 && t_now - oh_moved > after) {
                oh_fought = true; oh_fight_at = t_now;
                lp->send(proto::PilotRequest{my_id});
                proto::BattleStart rq;   // no number: a request
                rq.engage = 0;
                lp->send(rq);
                ++counts["fights_asked"];
                log.write("fight_asked", JsonObj().add("s", t_now));
            }
        }
        // "take_pilot" : après l'entrée, le faux client prend la main et marche en ligne droite depuis la dernière position
        // du pilote ({"after_s":8,"dir":[1,0],"speed":250,"s":5}), puis reste immobile.
        if (tp.is_object() && joined_at >= 0) {
            if (!pilot_requested && now_s() - joined_at > tp["after_s"].as_number(8) && last_host_state) {
                lp->send(proto::PilotRequest{my_id});
                pilot_requested = true;
                ++counts["pilot_requests"];
            }
            if (pilot_t0 >= 0 && now_s() >= next_pilot_send) {
                next_pilot_send = now_s() + 0.05;
                const double el = std::min(now_s() - pilot_t0, tp["s"].as_number(5));
                const double sp = tp["speed"].as_number(250), dx = tp["dir"][0].as_number(1), dy = tp["dir"][1].as_number(0);
                const bool moving = now_s() - pilot_t0 < tp["s"].as_number(5);
                proto::PilotState st = pilot_base;
                st.pilot = my_id;
                st.seq = ++pilot_seq;
                st.x = pilot_base.x + dx * sp * el;
                st.y = pilot_base.y + dy * sp * el;
                st.vx = moving ? dx * sp : 0; st.vy = moving ? dy * sp : 0; st.vz = 0;
                lp->send(st, false);
                ++counts["pilot_states_sent"];
            }
        }
        if (joined_at >= 0) enemy_walk.tick(my_id, last_host_state, now_s(), log, [&](const proto::Message& x, bool reliable) { lp->send(x, reliable); });
        talk.tick(joined_at, my_id, last_host_state, now_s(), log, [&](const proto::Message& x, bool reliable) { lp->send(x, reliable); });
        lp->update(now_s());
        // L'hôte ne répond pas pendant ses chargements de niveau (30 à 60 s) : marge large en session.
        if (lp->timed_out(now_s(), session ? 150.0 : 20.0)) { log.write("error", JsonObj().add("what", "host timed out")); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    // vider les acquittements
    for (int i = 0; i < 20; ++i) { lp->update(now_s() + i); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    bool expect_ok = true;
    std::string counts_json = "{";
    for (auto& [k, v] : counts) { if (counts_json.size() > 1) counts_json += ","; counts_json += "\"" + json_escape(k) + "\":" + std::to_string(v); }
    counts_json += "}";
    if (script["expect"].is_object())
        for (const auto& [k, v] : script["expect"].obj) {
            const std::string want = v.is_string() ? v.as_string() : std::to_string(v.as_int());
            if (!satisfies(counts[k], want)) { expect_ok = false; log.write("expect_failed", JsonObj().add("name", k).add("want", want).add("got", counts[k])); }
        }
    // Messages invalides attendus en test de version (l'hôte répond dans sa version).
    if (fake_proto) invalid = 0;
    const bool ok = ended && !rejected && invalid == 0 && !session_errors && expect_ok;
    log_netsim(log, sim);
    log.write("done", JsonObj().add("ok", ok).raw("counts", counts_json).add("turns_played", turns_played).add("defenses", defense_index).add("invalid", invalid).add("rejected", rejected));
    return ok ? 0 : 1;
}

// --- Faux hôte (rejeu) -------------------------------------------------------------------------


// Champs qui doivent être identiques entre un message client enregistré et celui du client rejoué
// (sinon l'hôte enregistré a appliqué autre chose : le rejeu ne compare plus la même partie).
std::string c2h_key(const proto::Message& m)
{
    if (auto* ac = std::get_if<proto::ActionCommand>(&m))
        return "action t" + std::to_string(ac->turn) + " s" + std::to_string(ac->actor_spot) + " a" + std::to_string(ac->action_type) + " " + ac->secondary;
    if (auto* dr = std::get_if<proto::DefenseResult>(&m))
        return "defense t" + std::to_string(dr->turn) + " s" + std::to_string(dr->spot) + " h" + std::to_string(dr->hit) + " r" + std::to_string(static_cast<int>(dr->result));
    if (auto* cr = std::get_if<proto::ComboResult>(&m))
        return "combo t" + std::to_string(cr->turn) + " s" + std::to_string(cr->spot) + " q" + std::to_string(cr->seq) + " " + std::to_string(cr->success) + std::to_string(cr->perfect);
    return {};
}

int run_host(const Args& a, JsonLog& log, Recorder& rec)
{
    std::string err;
    std::vector<RecLine> lines;
    if (a.serve) {
        std::ifstream sf(a.snapshot, std::ios::binary);
        const std::vector<uint8_t> save((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
        if (save.empty() || save.size() > proto::kMaxSaveSize) { log.write("error", JsonObj().add("what", "cannot use the save " + a.snapshot)); return 1; }
        lines.push_back({"c2h", proto::Hello{}, 0});
        lines.push_back({"h2c", proto::Welcome{1, static_cast<uint32_t>(fnv64(save)) | 1u}, 0});
        lines.push_back({"h2c", proto::Roster{{{0, "Gustave (stand-in)"}, {1, "Lune"}}}, 0});
        lines.push_back({"h2c", proto::Owners{0, {{0, "Lune", 1}}}, 0});
        lines.push_back({"h2c", proto::SaveOffer{1, static_cast<uint32_t>(save.size()), fnv64(save), "own save"}, 0});
        lines.push_back({"c2h", proto::JoinReady{}, 0});
        lines.push_back({"h2c", proto::PilotChange{0}, 0});
    } else {
        std::ifstream f(a.replay, std::ios::binary);
        if (!f) { log.write("error", JsonObj().add("what", "cannot open replay " + a.replay)); return 1; }
        std::string line;
        while (std::getline(f, line)) {
            json::Value v;
            if (line.empty() || !json::parse(line, v, err)) continue;
            auto bytes = from_hex(v["hex"].as_string());
            wire::Reader r(bytes.data(), bytes.size());
            auto m = proto::decode(r, err);
            if (!m) { log.write("error", JsonObj().add("what", "bad recording line: " + err)); return 1; }
            lines.push_back({v["dir"].as_string(), std::move(*m), v["t"].as_number(0)});
        }
    }
    SimTransport* sim = nullptr;
    auto t = make_transport(a, static_cast<uint16_t>(a.port), log, sim, err);
    if (!t) { log.write("error", JsonObj().add("what", err)); return 1; }
    log.write("listening", JsonObj().add("port", a.port).add("lines", static_cast<int64_t>(lines.size())));

    std::unique_ptr<net::Link> link;
    int invalid = 0, desyncs = 0, hashes = 0, mismatches = 0;
    std::map<uint64_t, uint64_t> host_hash;   // (battle<<32|turn) -> hash enregistré
    // Actions the recorded game never carried out: a stunned hero's turn is over within about a second and without a single random draw.
    // The live client sends nothing for such a turn, so waiting for its action would stop the replay for good (Goblu test, 2026-12-29).
    std::set<uint64_t> maybe_skipped;
    {
        std::map<uint64_t, double> began;
        std::set<uint64_t> asked, drew;
        auto id = [](uint32_t b, uint32_t tn) { return (static_cast<uint64_t>(b) << 32) | tn; };
        for (const auto& l : lines) {
            if (auto* ts = std::get_if<proto::TurnStart>(&l.msg)) began.emplace(id(ts->battle_id, ts->turn), l.t);
            else if (auto* dw = std::get_if<proto::Draws>(&l.msg)) drew.insert(id(dw->battle_id, dw->turn));
            else if (auto* ac = std::get_if<proto::ActionCommand>(&l.msg); ac && l.dir == "c2h") asked.insert(id(ac->battle_id, ac->turn));
        }
        for (const uint64_t k : asked) {
            const auto from = began.find(k), to = began.find(k + 1);
            if (!drew.count(k) && from != began.end() && to != began.end() && to->second - from->second < 2.0) maybe_skipped.insert(k);
        }
    }
    constexpr double kSkippedAfter = 4.0;   // s after the live client has begun that turn
    std::map<uint64_t, double> client_turn_at;
    size_t cursor = 0;
    std::vector<proto::Message> client_msgs;
    const double deadline = now_s() + a.timeout;
    double finished_at = -1;
    double pace_rec = 0, pace_now = -1;   // --paced : dernier point de synchro (temps enregistré, temps réel)

    auto key =[](uint32_t b, uint32_t tn) { return (static_cast<uint64_t>(b) << 32) | tn; };

    bool client_left = false;
    int resyncs = 0;
    int64_t own_states = 0;
    // --fight-on-request: from `ask_line` (the recorded client's lead for its fight) nothing is replayed until the live client asks for a fight, however
    // long that takes or however early it comes. Until then the leader stands where it stopped, and the lead is given to whoever asks, as the mod does.
    size_t ask_line = lines.size(), asked_line = lines.size();
    if (a.fight_on_request) {
        for (size_t i = 0; i < lines.size() && asked_line == lines.size(); ++i) {
            if (lines[i].dir != "c2h") continue;
            if (std::holds_alternative<proto::PilotRequest>(lines[i].msg)) ask_line = i;
            else if (auto* bs = std::get_if<proto::BattleStart>(&lines[i].msg); bs && bs->battle_id == 0) asked_line = i;
        }
        if (asked_line == lines.size() || ask_line > asked_line) { log.write("error", JsonObj().add("what", "--fight-on-request: the recording has no fight that the client asked for")); return 1; }
    }
    bool holding = a.fight_on_request;
    // --walk-along: the recorded walk is left out, and after the recorded fight (its rewards) nothing more is replayed: the person goes on alone with a
    // leader who walks behind, for as long as the live client stays.
    size_t last_line = lines.size();
    if (a.serve) last_line = lines.size() - 1;
    else if (a.walk_along)
        for (size_t i = lines.size(); i-- > asked_line;) if (std::holds_alternative<proto::BattleRewards>(lines[i].msg)) last_line = i;
    auto alone = [&] { return a.walk_along && cursor > last_line; };
    std::deque<std::pair<double, proto::PilotState>> way;   // where the live client's hero was
    double along_at = 0;
    Copycat copy;   // --echo
    EnemyWalk enemy_walk;
    std::optional<proto::PilotState> client_state;
    if (!a.script.empty()) { enemy_walk.cfg = load_json(a.script, err)["enemy_walk"]; if (!err.empty()) { log.write("error", JsonObj().add("what", err)); return 1; } }
    uint32_t state_seq = 0;
    double state_t0 = 0, state_at = 0;
    std::optional<proto::PilotState> stood;
    // --serve: only the leader walks on the world map, so the live client keeps the lead there, and gives it back in the next level.
    bool on_map = false, map_lead = false;
    double off_map_at = 0;
    auto send_state = [&](proto::PilotState st) {   // while a person plays, the leader's numbers and clock are those of now, not the recording's
        if (a.fight_on_request || a.serve) {
            const double t_now = now_s();
            if (!state_seq) state_t0 = t_now;
            st.seq = ++state_seq;
            st.t_ms = 1000 + static_cast<uint32_t>((t_now - state_t0) * 1000.0);
            state_at = t_now;
            stood = st;
        }
        link->send(st, false);
    };
    // --pilot-rate : interpolation entre la position enregistrée envoyée (a) et la suivante (b).
    std::optional<proto::PilotState> up_a, up_b;
    double up_a_t = 0, up_b_t = 0, up_next = 0;
    uint32_t up_last_seq = 0;
    int interpolated = 0, pilot_gapped = 0, lagged_turns = 0;
    // Fin de l'enregistrement : "linger" reste en ligne jusqu'au départ du client (Bye de fin de test), "bye" / "vanish"
    // simulent le départ de l'hôte (message de fin, ou silence complet) end_after secondes plus tard (phase 5).
    auto running = [&] {
        if (now_s() >= deadline) return false;
        if (finished_at < 0) return true;
        if (a.end_mode == "linger") return !client_left;
        return now_s() < finished_at + a.end_after;
    };
    while (running()) {
        net::Datagram d;
        while (a.version_reply && t->poll(d)) {
            // Hôte d'une autre version : chaque paquet reçoit un en-tête de cette version (le client doit refuser).
            auto pkt = net::Link::version_packet(0xBEEF);
            pkt[4] = static_cast<uint8_t>(a.version_reply); pkt[5] = static_cast<uint8_t>(a.version_reply >> 8);
            t->send(d.peer, pkt.data(), pkt.size());
            if (finished_at < 0) { finished_at = now_s(); log.write("version_reply", JsonObj().add("protocol", a.version_reply)); }
        }
        while (t->poll(d)) {
            if (!link) {
                link = std::make_unique<net::Link>(*t, d.peer);
                link->on_invalid = [&](const std::string& why) { ++invalid; log.write("invalid", JsonObj().add("why", why)); };
                link->on_sent = [&](const proto::Message& m, bool) { rec.write("h2c", m); if (!std::holds_alternative<proto::EnemyStates>(m)) log.write("send", JsonObj().raw("msg", proto::to_json(m))); };
                link->on_delivered = [&](const proto::Message& m) { rec.write("c2h", m); if (!std::holds_alternative<proto::EnemyStates>(m)) log.write("recv", JsonObj().raw("msg", proto::to_json(m))); };
                log.write("client", JsonObj().add("peer", d.peer));
                pace_now = now_s();
                pace_rec = cursor < lines.size() ? lines[cursor].t : 0;
            }
            if (d.peer == link->peer()) link->on_datagram(d.data.data(), d.data.size(), now_s());
        }
        if (link) {
            proto::Message m;
            while (link->pop(m)) {
                if (auto* sh = std::get_if<proto::StateHash>(&m)) {
                    ++hashes;
                    client_turn_at.emplace(key(sh->battle_id, sh->turn), now_s());
                    auto it = host_hash.find(key(sh->battle_id, sh->turn));
                    if (it != host_hash.end() && it->second != sh->hash) {
                        ++desyncs;
                        log.write("desync", JsonObj().add("battle", sh->battle_id).add("turn", sh->turn));
                    }
                }
                if (std::holds_alternative<proto::EnemyStates>(m)) { enemy_walk.look(m, 0, client_state, now_s(), log); continue; }
                if (auto* p = std::get_if<proto::Ping>(&m)) { link->send(proto::Pong{p->t_us}, false); continue; }
                if (std::get_if<proto::Bye>(&m)) { client_left = true; log.write("client_bye", JsonObj()); continue; }
                if (a.resync_snapshot && std::get_if<proto::ResyncRequest>(&m)) {
                    std::ifstream sf(a.snapshot, std::ios::binary);
                    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
                    const uint32_t xfer = 1000 + static_cast<uint32_t>(++resyncs);
                    link->send(proto::SaveOffer{xfer, static_cast<uint32_t>(bytes.size()), fnv64(bytes), "resync"});
                    for (uint32_t off = 0; off < bytes.size(); off += proto::kMaxChunk) {
                        proto::SaveChunk c;
                        c.xfer = xfer;
                        c.offset = off;
                        c.data.assign(bytes.begin() + off, bytes.begin() + off + std::min<size_t>(proto::kMaxChunk, bytes.size() - off));
                        link->send(c);
                    }
                    log.write("resync_snapshot_sent", JsonObj().add("size", static_cast<int64_t>(bytes.size())));
                    continue;
                }
                if (!a.reject.empty() && std::get_if<proto::Hello>(&m)) {
                    link->send(proto::Reject{proto::RejectReason::ModVersionMismatch, a.reject});
                    log.write("rejecting", JsonObj().add("detail", a.reject));
                    cursor = lines.size();
                    continue;
                }
                if (holding || alone() || (!a.fight_on_request && a.end_mode == "linger" && cursor >= lines.size())) {   // the recording is over: the person goes on alone
                    if (auto* pr = std::get_if<proto::PilotRequest>(&m)) {
                        const uint8_t to = a.serve && on_map ? uint8_t{1} : pr->player;
                        map_lead = a.serve && on_map;
                        link->send(proto::PilotChange{to});
                        log.write("lead", JsonObj().add("asked", static_cast<int>(pr->player)).add("player", static_cast<int>(to)));
                        continue;
                    }
                    if (auto* bs = std::get_if<proto::BattleStart>(&m); bs && bs->battle_id == 0 && !holding) {
                        log.write("fight_requested_again", JsonObj().add("enemy", bs->world_enemy));   // only one is recorded
                        continue;
                    }
                    if (auto* bs = std::get_if<proto::BattleStart>(&m); bs && bs->battle_id == 0) {
                        holding = false;
                        log.write("fight_requested", JsonObj().add("enemy", bs->world_enemy).add("engage", static_cast<int>(bs->engage)));
                        for (; cursor <= asked_line; ++cursor)   // too early for the recording: only the leader's walk is left out
                            if (lines[cursor].dir == "h2c" && !std::holds_alternative<proto::PilotState>(lines[cursor].msg)) link->send(lines[cursor].msg);
                        up_a.reset();
                        up_b.reset();
                        pace_rec = lines[asked_line].t;
                        pace_now = now_s();
                        continue;
                    }
                }
                if (auto* ps = std::get_if<proto::PilotState>(&m)) {   // the game walks as its own hero: nothing waits for that
                    client_state = *ps;
                    if (a.serve) {
                        const bool map = ps->flags & (proto::kPilotWorldMap | proto::kPilotMount);
                        if (map || !map_lead) off_map_at = now_s();
                        on_map = map;
                        if (map_lead && now_s() - off_map_at > 5) { map_lead = false; link->send(proto::PilotChange{0}); log.write("lead", JsonObj().add("player", 0).add("why", "in a level again")); }
                        if (!stood) { stood = *ps; stood->pilot = 0; stood->chr = "Frey"; }
                        if (map) { copy = {}; continue; }
                    }
                    if (a.echo > 0) copy.add(now_s(), *ps);
                    else if (a.walk_along) way.emplace_back(now_s(), *ps);
                    if (++own_states % 100 == 1) log.write("client_position", JsonObj().add("n", own_states).add("hero", ps->chr).add("level", ps->level).add("x", std::round(ps->x)).add("y", std::round(ps->y)));
                    continue;
                }
                if (auto* re = std::get_if<proto::Reached>(&m); re && re->what == proto::ReachedWhat::Line) continue;   // nothing waits for a line
                client_msgs.push_back(std::move(m));
            }
            // Avancer dans l'enregistrement : envoyer les h2c ; pour un c2h, attendre un message client du même type.
            while (cursor < lines.size()) {
                if ((holding && cursor >= ask_line) || alone()) break;
                const auto& l = lines[cursor];
                if (a.walk_along && l.dir == "h2c" && std::holds_alternative<proto::PilotState>(l.msg)) {
                    if (!stood) stood = std::get<proto::PilotState>(l.msg);
                    ++cursor;
                    continue;
                }
                if (a.stop_after_turn > 0) {
                    const auto* ts = std::get_if<proto::TurnStart>(&l.msg);
                    if (ts && ts->turn > static_cast<uint32_t>(a.stop_after_turn)) { log.write("replay_stopped", JsonObj().add("turn", ts->turn)); cursor = lines.size(); break; }
                }
                if (l.dir == "h2c") {
                    // Rythme enregistré (exploration) : chaque message part au même délai après le dernier point de synchro.
                    if (a.paced && now_s() - pace_now < l.t - pace_rec) break;
                    // --turn-lag S : tour ennemi commencé ici au moins S s après le dernier message attendu du client (son
                    // action), comme un vrai hôte qui rejoue l'action d'un héros du client avec retard (action_delay_s).
                    if (auto* ts = std::get_if<proto::TurnStart>(&l.msg); ts && a.turn_lag > 0 && ts->kind == proto::ActorKind::Enemy && ts->turn > 1) {
                        if (now_s() < pace_now + a.turn_lag) break;
                        ++lagged_turns;
                    }
                    if (auto* sh = std::get_if<proto::StateHash>(&l.msg)) host_hash[key(sh->battle_id, sh->turn)] = sh->hash;
                    if (auto* ps = std::get_if<proto::PilotState>(&l.msg)) {
                        // --pilot-gap a:b : positions retenues entre a et b (temps de l'enregistrement) : le suiveur reste en
                        // arrière, comme chez le vrai client qui n'a pas déclenché le dialogue de l'hôte (duel du prologue).
                        if (l.t >= a.pilot_gap_from && l.t < a.pilot_gap_to) { up_a.reset(); up_b.reset(); ++pilot_gapped; ++cursor; continue; }
                        // Comme le vrai mod : positions non fiables (une perte n'est pas renvoyée). Horloge du pilote
                        // (t_ms) = temps de l'enregistrement, comme le vrai pilote qui la note à l'envoi.
                        proto::PilotState out = *ps;
                        if (a.paced && a.pilot_clock) out.t_ms = 1000 + static_cast<uint32_t>(l.t * 1000.0);
                        else if (!a.pilot_clock) out.t_ms = 0;
                        send_state(out);
                        up_a.reset();
                        up_b.reset();
                        if (a.pilot_rate > 0 && a.paced) {
                            // Position enregistrée suivante (même pilote, même niveau, < 0,6 s) : on interpolera jusqu'à elle.
                            for (size_t j = cursor + 1; j < lines.size() && j < cursor + 60; ++j) {
                                auto* nb = std::get_if<proto::PilotState>(&lines[j].msg);
                                if (!nb || lines[j].dir != "h2c") continue;
                                if (nb->pilot == ps->pilot && nb->level == ps->level && nb->seq > ps->seq + 1 && lines[j].t - l.t < 0.6) {
                                    up_a = *ps; up_a_t = l.t; up_b = *nb; up_b_t = lines[j].t; up_last_seq = ps->seq; up_next = l.t;
                                }
                                break;
                            }
                        }
                        ++cursor;
                        continue;
                    }
                    link->send(l.msg);
                    // Instantané : les octets ne sont pas dans l'enregistrement, ils viennent du fichier local (même hash) :
                    // --snapshot, ou <nom>_<xfer>.sav quand la session en contient plusieurs (resynchro).
                    if (auto* bo = std::get_if<proto::BuildOffer>(&l.msg)) {
                        std::string stem = a.snapshot;
                        if (stem.size() > 4 && stem.substr(stem.size() - 4) == ".sav") stem = stem.substr(0, stem.size() - 4);
                        std::ifstream bf(stem + "_build-" + std::to_string(bo->xfer) + ".sav", std::ios::binary);
                        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(bf)), std::istreambuf_iterator<char>());
                        if (bytes.size() != bo->size || fnv64(bytes) != bo->hash) {
                            log.write("error", JsonObj().add("what", "build file does not match the recorded BuildOffer").add("xfer", bo->xfer));
                            return 1;
                        }
                        for (uint32_t off = 0; off < bytes.size(); off += proto::kMaxChunk) {
                            proto::BuildChunk c;
                            c.xfer = bo->xfer;
                            c.offset = off;
                            c.data.assign(bytes.begin() + off, bytes.begin() + off + std::min<size_t>(proto::kMaxChunk, bytes.size() - off));
                            link->send(c);
                        }
                    }
                    if (auto* so = std::get_if<proto::SaveOffer>(&l.msg)) {
                        auto read_file = [](const std::string& p) { std::ifstream sf(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>()); };
                        std::vector<uint8_t> bytes = read_file(a.snapshot);
                        if (bytes.size() != so->size || fnv64(bytes) != so->hash) {
                            std::string alt = a.snapshot;
                            if (alt.size() > 4 && alt.substr(alt.size() - 4) == ".sav") alt = alt.substr(0, alt.size() - 4);
                            bytes = read_file(alt + "_" + std::to_string(so->xfer) + ".sav");
                        }
                        if (bytes.size() != so->size || fnv64(bytes) != so->hash) {
                            log.write("error", JsonObj().add("what", "snapshot file does not match the recorded SaveOffer").add("file", a.snapshot)
                                                   .add("size", static_cast<int64_t>(bytes.size())).add("want_size", so->size));
                            return 1;
                        }
                        for (uint32_t off = 0; off < bytes.size(); off += proto::kMaxChunk) {
                            proto::SaveChunk c;
                            c.xfer = so->xfer;
                            c.offset = off;
                            c.data.assign(bytes.begin() + off, bytes.begin() + off + std::min<size_t>(proto::kMaxChunk, bytes.size() - off));
                            link->send(c);
                        }
                        log.write("snapshot_sent", JsonObj().add("size", static_cast<int64_t>(bytes.size())));
                    }
                    ++cursor;
                } else if (const auto* re = std::get_if<proto::Reached>(&l.msg); (re && re->what == proto::ReachedWhat::Line) || std::holds_alternative<proto::PilotState>(l.msg) || std::holds_alternative<proto::NarrativeState>(l.msg) || std::holds_alternative<proto::PauseState>(l.msg) ||
                           std::holds_alternative<proto::BattleReady>(l.msg) || std::holds_alternative<proto::Pong>(l.msg) ||
                           std::holds_alternative<proto::BuildOffer>(l.msg) || std::holds_alternative<proto::BuildChunk>(l.msg) || std::holds_alternative<proto::EconomyDelta>(l.msg) ||
                           std::holds_alternative<proto::IntentPreview>(l.msg) || std::holds_alternative<proto::AimView>(l.msg) ||
                           std::holds_alternative<proto::MenuState>(l.msg) || std::holds_alternative<proto::SceneStart>(l.msg) ||
                           std::holds_alternative<proto::SceneSkip>(l.msg) || std::holds_alternative<proto::EnemyActionDone>(l.msg) ||
                           std::holds_alternative<proto::FlagSet>(l.msg) || std::holds_alternative<proto::WorldLeavesRequest>(l.msg)) {
                    // Messages informatifs du client enregistré (écho de cinématique, pause…) : le client rejoué peut ne pas
                    // les envoyer (il n'a pas vu la cinématique de l'hôte) ; ils ne rythment pas le rejeu.
                    ++cursor;
                } else {
                    const auto want = proto::type_of(l.msg);
                    if (auto* ac = std::get_if<proto::ActionCommand>(&l.msg)) {
                        std::erase_if(client_msgs, [&](const proto::Message& c) { auto* o = std::get_if<proto::ActionCommand>(&c); return o && o->battle_id == ac->battle_id && o->turn < ac->turn; });
                        const uint64_t k = key(ac->battle_id, ac->turn);
                        const auto at = client_turn_at.find(k);
                        const bool sent = std::any_of(client_msgs.begin(), client_msgs.end(), [&](const proto::Message& c) { return proto::type_of(c) == want; });
                        if (!sent && maybe_skipped.count(k) && at != client_turn_at.end() && now_s() - at->second > kSkippedAfter) {
                            log.write("action_skipped", JsonObj().add("battle", ac->battle_id).add("turn", ac->turn).add("spot", static_cast<int64_t>(ac->actor_spot)));
                            pace_rec = l.t;
                            pace_now = now_s();
                            ++cursor;
                            continue;
                        }
                    }
                    auto it = std::find_if(client_msgs.begin(), client_msgs.end(), [&](const proto::Message& c) { return proto::type_of(c) == want; });
                    if (it == client_msgs.end()) break;   // barrière
                    const std::string k_rec = c2h_key(l.msg), k_live = c2h_key(*it);
                    if (k_rec != k_live) {
                        ++mismatches;
                        log.write("c2h_mismatch", JsonObj().add("recorded", k_rec).add("live", k_live));
                    }
                    client_msgs.erase(it);
                    pace_rec = l.t;
                    pace_now = now_s();
                    ++cursor;
                }
            }
            // Positions intermédiaires (--pilot-rate) : courbe d'Hermite entre deux positions enregistrées (vitesses aux
            // extrémités), au rythme du vrai pilote ; n° de séquence strictement croissants, sous celui de la suivante.
            if (up_a && up_b) {
                const double rec_now = pace_rec + (now_s() - pace_now);
                const double step = 1.0 / a.pilot_rate;
                if (rec_now >= up_b_t) { up_a.reset(); up_b.reset(); }
                else if (rec_now >= up_next + step) {
                    up_next = rec_now;
                    const double h = up_b_t - up_a_t, f = std::clamp((rec_now - up_a_t) / h, 0.0, 1.0);
                    const double h00 = 2 * f * f * f - 3 * f * f + 1, h10 = f * f * f - 2 * f * f + f, h01 = -2 * f * f * f + 3 * f * f, h11 = f * f * f - f * f;
                    proto::PilotState st = *up_a;
                    auto herm = [&](double pa, double va, double pb, double vb) { return h00 * pa + h10 * h * va + h01 * pb + h11 * h * vb; };
                    st.x = herm(up_a->x, up_a->vx, up_b->x, up_b->vx);
                    st.y = herm(up_a->y, up_a->vy, up_b->y, up_b->vy);
                    st.z = herm(up_a->z, up_a->vz, up_b->z, up_b->vz);
                    st.vx = up_a->vx + (up_b->vx - up_a->vx) * f;
                    st.vy = up_a->vy + (up_b->vy - up_a->vy) * f;
                    st.vz = up_a->vz + (up_b->vz - up_a->vz) * f;
                    double dyaw = std::fmod(up_b->yaw - up_a->yaw + 540.0, 360.0) - 180.0;
                    st.yaw = up_a->yaw + dyaw * f;
                    const uint32_t seq = up_a->seq + 1 + static_cast<uint32_t>(f * (up_b->seq - up_a->seq - 1));
                    if (seq > up_last_seq && seq < up_b->seq) {
                        st.seq = seq;
                        st.t_ms = a.pilot_clock ? 1000 + static_cast<uint32_t>(rec_now * 1000.0) : 0;
                        up_last_seq = seq;
                        send_state(st);
                        ++interpolated;
                    }
                }
            }
            if (a.echo > 0 && (holding || alone()) && stood && copy.ready(now_s())) {
                proto::PilotState st = copy.next(now_s(), a.echo);
                st.pilot = stood->pilot; st.chr = stood->chr;
                send_state(st);
            } else if (a.echo <= 0 && a.walk_along && (holding || alone()) && stood && !way.empty() && now_s() - way.back().first < 0.3 && now_s() - along_at > 0.05) {
                along_at = now_s();
                const proto::PilotState her = way.back().second;
                proto::PilotState st = *stood;
                st.vx = st.vy = st.vz = 0;
                auto take = [&](const proto::PilotState& p) {
                    st = p;
                    st.pilot = stood->pilot; st.chr = stood->chr; st.pawn = stood->pawn;
                };
                if (st.level != her.level || std::hypot(st.x - her.x, st.y - her.y) > 3000) { take(her); way.erase(way.begin(), way.end() - 1); log.write("came_along", JsonObj().add("level", her.level)); }
                while (way.size() > 1 && now_s() - way.front().first > 1.2 && std::hypot(way.front().second.x - her.x, way.front().second.y - her.y) > 200) {
                    take(way.front().second);
                    way.pop_front();
                }
                while (way.size() > 2 && now_s() - way.front().first > 1.2) {   // she stands or turned back: the old way is of no use any more
                    if (std::hypot(way.front().second.x - her.x, way.front().second.y - her.y) > 200) break;
                    way.pop_front();
                }
                send_state(st);
            }
            enemy_walk.tick(0, client_state, now_s(), log, [&](const proto::Message& x, bool reliable) { link->send(x, reliable); });
            if (a.walk_along && client_left && finished_at < 0) finished_at = now_s();
            if (!a.walk_along && holding && cursor >= ask_line && stood && now_s() - state_at > 0.1) {
                proto::PilotState st = *stood;
                st.vx = st.vy = st.vz = 0;
                send_state(st);
            }
            if (cursor >= lines.size() && finished_at < 0) finished_at = now_s();
            link->update(now_s());
            // Le client ne répond pas pendant un chargement de niveau (thread de jeu bloqué) : marge large.
            if (link->timed_out(now_s(), 120.0)) { log.write("error", JsonObj().add("what", "client timed out")); break; }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (link && finished_at >= 0 && a.end_mode == "bye") {
        link->send(proto::Bye{"host quit"});
        log.write("host_bye", JsonObj());
    }
    if (a.end_mode != "vanish")
        for (int i = 0; i < 40 && link; ++i) { link->update(now_s() + i); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    const bool ok = finished_at >= 0 && invalid == 0 && desyncs == 0 && mismatches == 0;
    log_netsim(log, sim);
    log.write("pilot_interpolated", JsonObj().add("count", interpolated).add("gapped", pilot_gapped));
    log.write("done", JsonObj().add("ok", ok).add("replayed", static_cast<int64_t>(cursor)).add("of", static_cast<int64_t>(lines.size())).add("hashes", hashes)
                          .add("desyncs", desyncs).add("c2h_mismatches", mismatches).add("invalid", invalid).add("lagged_turns", lagged_turns));
    return ok ? 0 : 1;
}

// --- A second player in the cutscenes of a new game (scenes) --------------------------------------
// fakepeer scenes --connect ip:port | --port P   --script steps.json
// Stands in for the other PC, as the joining player (--connect) or as the host (--port): loads late, pauses, skips, ends at another time. Its cutscene has a
// clock of its own that does what the mod does: it starts once the game is there too, and waits when it is ahead (D49).
// Steps, one after the other: {"wait":"new_game"|"reached"|"paused"|"playing"|"skip"|"over"|"rejected","scene":"..","after_s":5,"do":"new_game"|"narrative"|"reached"|"pause"|
// "resume"|"skip"|"over","scene":".."}. "wait" counts from the last step on; "reached" also counts if it was before.
// "mod_version" in the script: the version it says it has (else the one of this build).
int run_scenes(const Args& a, JsonLog& log, Recorder& rec)
{
    std::string err;
    const json::Value script = load_json(a.script, err);
    if (!err.empty()) { log.write("error", JsonObj().add("what", err)); return 1; }
    const json::Value& steps = script["steps"];
    const bool host = a.connect.empty();
    const uint8_t me = host ? 0 : 1, game = host ? 1 : 0;
    SimTransport* sim = nullptr;
    auto t = make_transport(a, host ? static_cast<uint16_t>(a.port) : uint16_t{0}, log, sim, err);
    if (!t) { log.write("error", JsonObj().add("what", err)); return 1; }
    std::unique_ptr<net::Link> link;
    int invalid = 0;
    auto open = [&](const std::string& peer) {
        link = std::make_unique<net::Link>(*t, peer);
        link->on_invalid = [&](const std::string& why) { ++invalid; log.write("invalid", JsonObj().add("why", why)); };
        link->on_sent = [&](const proto::Message& m, bool) { rec.write(host ? "h2c" : "c2h", m); log.write("send", JsonObj().raw("msg", proto::to_json(m))); };
        link->on_delivered = [&](const proto::Message& m) { rec.write(host ? "c2h" : "h2c", m); log.write("recv", JsonObj().raw("msg", proto::to_json(m))); };
    };
    if (!host) {
        open(a.connect);
        proto::Hello h;
        h.game_build = 23765773;
        h.mod_version = script["mod_version"].as_string(e33::version_name());
        h.player_name = "Stand-in";
        h.instance_id = 0xFA4E;
        h.join = true;
        link->send(h);
    }
    size_t at = 0;
    double from = host ? 1e18 : now_s(), event_at = -1, last = now_s(), next_place = 0;
    uint32_t seq = 0;
    std::map<std::string, double> seen;        // scenes of the game, and what it said since the last step
    std::string scene, theirs;                 // this player's cutscene, the game's
    double pos = 0, their_pos = -1, their_at = 0;
    double game_ahead = 0, game_behind = 0;    // s, the most that the two pictures were apart
    bool paused = false, left = false;
    std::string skip_theirs, skip_mine;
    auto agreed = [&](bool game_says) {        // both want to skip it: it is over here
        (game_says ? skip_theirs : skip_mine) = scene;
        if (!scene.empty() && skip_theirs == scene && skip_mine == scene) { scene.clear(); their_pos = -1; }
    };
    const double deadline = now_s() + a.timeout;
    while (now_s() < deadline && !left && at < steps.size()) {
        net::Datagram d;
        while (t->poll(d)) {
            if (!link) open(d.peer);
            if (d.peer == link->peer()) link->on_datagram(d.data.data(), d.data.size(), now_s());
        }
        const double t_now = now_s(), dt = t_now - last;
        last = t_now;
        proto::Message m;
        while (link && link->pop(m)) {
            if (auto* p = std::get_if<proto::Ping>(&m)) link->send(proto::Pong{p->t_us}, false);
            else if (std::get_if<proto::Hello>(&m)) {
                link->send(proto::Welcome{1, 0x5CE4E});
                link->send(proto::Roster{{{0, "Stand-in"}, {1, "Player"}}});
                link->send(proto::Owners{0, {{1, "Frey", 1}}});
                from = t_now;
            } else if (auto* w = std::get_if<proto::JoinWait>(&m)) { if (w->reason == "new_game") seen["new_game"] = t_now; }
            else if (std::get_if<proto::Bye>(&m)) left = true;
            else if (std::get_if<proto::Reject>(&m)) seen["rejected"] = t_now;
            else if (auto* r = std::get_if<proto::Reached>(&m)) { if (r->player == game && r->what == proto::ReachedWhat::Scene) { theirs = r->scene; seen["reached " + r->scene] = t_now; } }
            else if (auto* k = std::get_if<proto::SceneSkip>(&m)) { if (k->player == game) { seen["skip"] = t_now; if (k->scene == scene) agreed(true); } }
            else if (auto* n = std::get_if<proto::NarrativeState>(&m)) { if (n->player == game && !n->active) { seen["over"] = t_now; theirs.clear(); } }
            else if (auto* s = std::get_if<proto::ScenePos>(&m)) {
                if (s->player != game) continue;
                their_pos = s->scene == scene ? s->t_ms / 1000.0 : -1;
                their_at = t_now;
                seen[s->paused ? "paused" : "playing"] = t_now;
                if (their_pos >= 0) { game_ahead = std::max(game_ahead, their_pos - pos); game_behind = std::max(game_behind, pos - their_pos); }
            }
        }
        // The cutscene here
        if (!scene.empty()) {
            const bool started = pos > 0 || theirs == scene;
            const bool ahead = their_pos >= 0 && t_now - their_at < 5 && pos - their_pos > 1.0;
            if (started && !paused && !ahead) pos += dt;
            if (t_now >= next_place && link) { next_place = t_now + 0.25; link->send(proto::ScenePos{me, paused, static_cast<uint32_t>(pos * 1000), scene}); }
        }
        // The next step
        const json::Value& st = steps[at];
        const std::string wait = st["wait"].as_string(""), what = st["do"].as_string("");
        if (event_at < 0) {
            if (wait.empty()) event_at = from < 1e17 ? from : -1;
            else if (wait == "reached") { if (seen.count("reached " + st["scene"].as_string(""))) event_at = std::max(from, seen["reached " + st["scene"].as_string("")]); }
            else if (seen.count(wait) && seen[wait] > from) event_at = seen[wait];
        }
        if (link && event_at >= 0 && t_now - event_at >= st["after_s"].as_number(0)) {
            log.write("step", JsonObj().add("n", static_cast<int64_t>(at)).add("do", what).add("scene", scene).add("pos", pos).add("their_pos", their_pos));
            if (what == "new_game") link->send(proto::JoinWait{"new_game"});
            else if (what == "narrative") link->send(proto::NarrativeState{me, proto::NarrativeKind::Cinematic, true, ++seq});
            else if (what == "reached") { scene = st["scene"].as_string(""); pos = 0; their_pos = -1; paused = false; link->send(proto::Reached{me, proto::ReachedWhat::Scene, 0, scene}); }
            else if (what == "pause" || what == "resume") paused = what == "pause";
            else if (what == "skip") { link->send(proto::SceneSkip{me, ++seq, scene}); agreed(false); }
            else if (what == "over") { scene.clear(); link->send(proto::NarrativeState{me, proto::NarrativeKind::Cinematic, false, ++seq}); }
            else if (!what.empty()) { log.write("error", JsonObj().add("what", "unknown step " + what)); return 1; }
            ++at;
            from = t_now;
            event_at = -1;
        }
        if (link) link->update(t_now);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const bool ok = at >= steps.size() && !invalid;
    log.write("done", JsonObj().add("ok", ok).add("steps", static_cast<int64_t>(at)).add("of", static_cast<int64_t>(steps.size())).add("invalid", invalid)
                          .add("game_ahead_s", game_ahead).add("game_behind_s", game_behind));
    const double stay = now_s() + a.end_after;
    while (link && now_s() < stay) {   // the last messages arrive
        net::Datagram d;
        while (t->poll(d)) if (d.peer == link->peer()) link->on_datagram(d.data.data(), d.data.size(), now_s());
        link->update(now_s());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return ok ? 0 : 1;
}

// --- Tranche d'un enregistrement réel (slice) -------------------------------------------------

int run_slice(const Args& a)
{
    std::ifstream f(a.in, std::ios::binary);
    if (!f) { std::fprintf(stderr, "cannot open %s\n", a.in.c_str()); return 1; }
    std::string line, err;
    std::vector<RecLine> lines;
    while (std::getline(f, line)) {
        json::Value v;
        if (line.empty() || !json::parse(line, v, err)) continue;
        auto bytes = from_hex(v["hex"].as_string());
        wire::Reader r(bytes.data(), bytes.size());
        auto m = proto::decode(r, err);
        if (!m) { std::fprintf(stderr, "bad line: %s\n", err.c_str()); return 1; }
        lines.push_back({v["dir"].as_string(), std::move(*m), v["t"].as_number(0)});
    }
    // Instantané de départ : SaveOffer n° xfer.
    size_t start = lines.size();
    for (size_t i = 0; i < lines.size(); ++i)
        if (auto* so = std::get_if<proto::SaveOffer>(&lines[i].msg); so && lines[i].dir == "h2c" && so->xfer == static_cast<uint32_t>(a.xfer)) { start = i; break; }
    if (start == lines.size()) { std::fprintf(stderr, "SaveOffer xfer %d not found\n", a.xfer); return 1; }
    const auto& offer = std::get<proto::SaveOffer>(lines[start].msg);
    if (!a.snapshot.empty()) {
        std::ifstream sf(a.snapshot, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
        const bool ok = bytes.size() == offer.size && fnv64(bytes) == offer.hash;
        std::printf("snapshot %s : %s (size %zu, want %u)\n", a.snapshot.c_str(), ok ? "matches" : "DOES NOT MATCH", bytes.size(), offer.size);
        if (!ok) return 1;
    }
    // Ouverture de session (le client se présente, l'hôte l'accueille), sans les noms des joueurs.
    std::vector<RecLine> out;
    auto anon = [](proto::Message m) {
        if (auto* h = std::get_if<proto::Hello>(&m)) h->player_name = "Client";
        if (auto* r = std::get_if<proto::Roster>(&m)) for (auto& e : r->players) e.name = e.player == 0 ? "Host" : "Client" + std::to_string(e.player);
        return m;
    };
    const double t0 = lines[start].t - 1.0;
    bool hello = false, welcome = false, roster = false;
    for (size_t i = 0; i < start; ++i) {
        const auto& l = lines[i];
        if (!hello && l.dir == "c2h" && std::holds_alternative<proto::Hello>(l.msg)) { out.push_back({l.dir, anon(l.msg), 0.0}); hello = true; }
        else if (hello && !welcome && std::holds_alternative<proto::Welcome>(l.msg)) { out.push_back({l.dir, l.msg, 0.0}); welcome = true; }
        else if (welcome && !roster && std::holds_alternative<proto::Roster>(l.msg)) { out.push_back({l.dir, anon(l.msg), 0.0}); roster = true; }
    }
    std::map<std::string, int> counts;
    // --no-resync 1 : resynchros du client retirées (ResyncRequest, instantané suivant, JoinReady et PilotChange qui
    // le suivent) : le rejeu reste une seule session continue. Pendant le rechargement réel, l'hôte n'envoyait pas de
    // positions : le trou reste (le pilote « saute » à la reprise).
    uint32_t dropped_xfer = 0;
    for (size_t i = start; i < lines.size() && lines[i].t <= a.to; ++i) {
        if (a.no_resync && i > start) {
            const auto& m = lines[i].msg;
            bool drop = false;
            if (std::holds_alternative<proto::ResyncRequest>(m) && lines[i].dir == "c2h") drop = true;
            else if (auto* so = std::get_if<proto::SaveOffer>(&m)) { dropped_xfer = so->xfer; drop = true; }
            else if (auto* jr = std::get_if<proto::JoinReady>(&m); jr && dropped_xfer && jr->xfer == dropped_xfer) drop = true;
            else if (std::holds_alternative<proto::PilotChange>(m) && i > 0 && std::holds_alternative<proto::JoinReady>(lines[i - 1].msg) &&
                     dropped_xfer && std::get<proto::JoinReady>(lines[i - 1].msg).xfer == dropped_xfer) drop = true;
            if (drop) { ++counts["dropped " + std::string(proto::type_name(proto::type_of(m)))]; continue; }
        }
        out.push_back({lines[i].dir, anon(lines[i].msg), lines[i].t - t0});
        ++counts[std::string(lines[i].dir) + " " + proto::type_name(proto::type_of(lines[i].msg))];
    }
    std::ofstream o(a.out, std::ios::binary);
    for (const auto& l : out) {
        wire::Writer w;
        proto::encode(l.msg, w);
        o << JsonObj().add("t", l.t).add("dir", l.dir).add("type", proto::type_name(proto::type_of(l.msg))).add("hex", to_hex(w.data())).raw("msg", proto::to_json(l.msg)).str() << "\n";
    }
    std::printf("slice: %zu lines, xfer %d at t=%.1f, until t=%.1f (%.1f s)\n", out.size(), a.xfer, lines[start].t, std::min(a.to, lines.back().t),
                std::min(a.to, lines.back().t) - lines[start].t);
    for (auto& [k, n] : counts) std::printf("  %-28s %d\n", k.c_str(), n);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    timeBeginPeriod(1);   // sommeils de 1 ms réels (sinon ~15 ms)
    Args a;
    if (argc < 2) { std::fprintf(stderr, "usage: fakepeer client|host [options]\n"); return 2; }
    a.mode = argv[1];
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string k = argv[i], v = argv[i + 1];
        if (k == "--connect") a.connect = v;
        else if (k == "--port") a.port = std::atoi(v.c_str());
        else if (k == "--script") a.script = v;
        else if (k == "--log") a.log = v;
        else if (k == "--record") a.record = v;
        else if (k == "--replay") a.replay = v;
        else if (k == "--timeout") a.timeout = std::atof(v.c_str());
        else if (k == "--snapshot") a.snapshot = v;
        else if (k == "--save-out") a.save_out = v;
        else if (k == "--serve") a.serve = a.walk_along = a.resync_snapshot = v == "1";
        else if (k == "--paced") a.paced = v == "1";
        else if (k == "--walk-along") a.walk_along = v == "1";
        else if (k == "--echo") a.echo = std::atof(v.c_str());
        else if (k == "--fight-on-request") a.fight_on_request = v == "1";
        else if (k == "--end") a.end_mode = v;
        else if (k == "--end-after") a.end_after = std::atof(v.c_str());
        else if (k == "--reject") a.reject = v;
        else if (k == "--version-reply") a.version_reply = std::atoi(v.c_str());
        else if (k == "--stop-after-turn") a.stop_after_turn = std::atoi(v.c_str());
        else if (k == "--resync-snapshot") a.resync_snapshot = v == "1";
        else if (k == "--pilot-rate") a.pilot_rate = std::atof(v.c_str());
        else if (k == "--net") a.net = v;
        else if (k == "--turn-lag") a.turn_lag = std::atof(v.c_str());
        else if (k == "--missing-hits") a.missing_hits = std::atoi(v.c_str());
        else if (k == "--done-hits") a.done_hits = std::atoi(v.c_str());
        else if (k == "--pilot-gap") { const auto c = v.find(':'); a.pilot_gap_from = std::atof(v.c_str()); a.pilot_gap_to = c == std::string::npos ? 1e18 : std::atof(v.c_str() + c + 1); }
        else if (k == "--in") a.in = v;
        else if (k == "--out") a.out = v;
        else if (k == "--xfer") a.xfer = std::atoi(v.c_str());
        else if (k == "--to") a.to = std::atof(v.c_str());
        else if (k == "--no-resync") a.no_resync = v == "1";
        else if (k == "--pilot-clock") a.pilot_clock = v == "1";
        else { std::fprintf(stderr, "unknown option %s\n", k.c_str()); return 2; }
    }
    if (a.mode == "slice") return a.in.empty() || a.out.empty() || !a.xfer ? 2 : run_slice(a);
    JsonLog log;
    log.open(a.log.empty() ? std::string("fakepeer.jsonl") : a.log, "fakepeer", a.mode);
    Recorder rec;
    rec.open(a.record);
    int code = 2;
    if (a.mode == "scenes" && !a.script.empty() && (!a.connect.empty() || a.port)) code = run_scenes(a, log, rec);
    else if (a.mode == "client" && !a.connect.empty()) code = run_client(a, log, rec);
    else if (a.mode == "host" && (!a.replay.empty() || a.serve)) code = run_host(a, log, rec);
    else std::fprintf(stderr, "usage: fakepeer client --connect ip:port | host --port p --replay file\n");
    std::printf("fakepeer %s exit %d\n", a.mode.c_str(), code);
    return code;
}
