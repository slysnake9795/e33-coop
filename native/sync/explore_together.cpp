// Nobody goes on alone in a scene that both players watch (D49, from the two PCs' logs of Dan's first prologue, 2026-12-31).
//  - A cutscene, any of them: whoever has it on the screen first stands still on its first pictures until the others have it too. The opening of a new
//    game was the worst case: one PC had it 25 s before the other, which took 32 s to load.
//    The end was already shared (the barrier in poll_tick).
//  - In between, both are at the same picture: whoever is ahead waits (place_tick). Up to build 154 the game's pause (Esc) only stopped one PC.
//  - Skipping: only once everybody who still watches that cutscene wants to (Dan, 2026-12-31). Who is through with it, or gone, isn't asked.
//  - The lines of a talk: the leader turns the pages for everybody (line_tick, D57).
//  - Questions in a talk: the leader's answer waits
//    until everybody sees the question. A fight that the answer starts then starts on both PCs at once.
#include "explore_internal.hpp"
#include "victory.hpp"

namespace e33::explore::detail {

namespace {

// Nothing that would be in the way of a scene that is started here.
bool free_to_start()
{
    if (!world_ready() || game::pause_menu_visible() || sc.pending || s.pending_map || !s.interactions.empty() || s.now - sc.acted_at < 4.0) return false;
    return is_pilot() || !s.last_pilot || s.last_pilot->level == game::current_level();
}

// Never stuck: somebody who leaves or whose connection is lost is no longer waited for at once (on_peer_left, on_session_end), and these are the limits.
constexpr double kOpeningStartMax = 300.0, kStartMax = 45.0;   // at the first picture, which can be a black one
constexpr double kAheadMax = 300.0, kQuestionMax = 90.0;
constexpr double kSilent = 15.0;  // in the opening, but not heard from at any cutscene
constexpr double kComes = 15.0;   // somebody who has done nothing that keeps them for that long, and still isn't there, doesn't come

// The cutscene on this PC stands still, with the whole game, for a reason that ends. Seen to work in the opening (build 154, one PC). Where a sequence goes
// on all the same, it is stopped itself.
struct Still {
    const char* reason;
    double at = 0;
    bool checked = false;
    int looks = 0;
    std::map<UObject*, double> was{};
    std::vector<UObject*> stopped{};
    std::map<UObject*, double> films{};   // where each was stopped; a scene that is a finished film runs in the game's media player, which doesn't know of the pause

    bool on() const { return pause_held(reason); }
    void hold()
    {
        if (!on()) { hold_pause(reason, true); at = s.now; checked = false; was = game::playing_sequences(); films.clear(); looks = 0; films_stop(); return; }
        // The film itself opens a moment after the scene's first picture (build 198: it ran on through the whole wait). A few looks, not all the time.
        if (looks < 4 && s.now - at >= looks * 1.0) films_stop();
        if (checked || s.now - at < 1.0) return;
        checked = true;
        double moved = 0;
        for (auto& [p, t] : game::playing_sequences()) {
            auto it = was.find(p);
            if (it == was.end() || t - it->second < 0.3) continue;
            moved = std::max(moved, t - it->second);
            call(p, STR("Pause"));
            stopped.push_back(p);
        }
        log().write("coop_scene_still", JsonObj().add("why", reason).add("moved_s", moved).add("stopped", static_cast<int64_t>(stopped.size())));
    }
    // over: the scene is skipped or through. Then its film stays as it is, like in the game's own pause before a skip. Started again in the moment in which the
    // game throws it away for the next area, it most likely brought the joining PC down (build 199, 2026-12-31: a crash in the graphics thread 2 s later).
    void go(bool over = false)
    {
        if (!on()) return;
        hold_pause(reason, false);
        double moved = 0;
        if (!films.empty())
            for (UObject* p : game::actor_instances(STR("MediaPlayer")))
                if (const auto it = films.find(p); it != films.end()) { moved = std::max(moved, game::film_time(p) - it->second); if (!over) call(p, STR("Play")); }
        if (!films.empty()) log().write("coop_scene_film", JsonObj().add("on", false).add("why", reason).add("over", over).add("films", static_cast<int64_t>(films.size())).add("moved_s", moved).add("held_s", s.now - at));
        films.clear();
        if (!stopped.empty())
            for (UObject* p : game::actor_instances(STR("LevelSequencePlayer")))   // only those that still exist
                if (std::find(stopped.begin(), stopped.end(), p) != stopped.end()) call(p, STR("Play"));
        stopped.clear();
    }
    void films_stop()
    {
        ++looks;
        if (!s.sequence_playing) return;
        int there = 0;
        bool found = false;
        for (UObject* p : game::actor_instances(STR("MediaPlayer"))) {
            ++there;
            ue::Call c(p, STR("IsPlaying"));
            if (!c || !c.invoke() || !c.out_bool(STR("ReturnValue"))) continue;
            call(p, STR("Pause"));
            films[p] = game::film_time(p);
            found = true;
        }
        if (found || looks == 4) log().write("coop_scene_film", JsonObj().add("on", true).add("why", reason).add("films", static_cast<int64_t>(films.size())).add("there", there).add("look", looks));
    }
    static void call(UObject* player, const wchar_t* fn) { if (ue::Call c(player, fn); c) c.invoke(); }
};

Still g_start{"scene_start"}, g_ahead{"scene_ahead"};

// Everybody, also those who are still in their own new game (publish leaves them out on the host).
void tell(const proto::Message& r)
{
    if (!s.host) { s.net.publish(r, true); return; }
    for (auto& [p, pj] : s.peers) s.net.send_to(p, r);
}

// Is that player held up by something that ends (a load, an earlier scene, a menu), or was until a moment ago?
bool coming(uint8_t p, double since)
{
    const auto a = presence::activity(p, s.now);
    if (s.remote_narr[p] || s.remote_pause[p] || a != presence::Activity::Ready) s.coming_at[p] = s.now;
    const auto it = s.coming_at.find(p);
    return s.now - std::max(since, it == s.coming_at.end() ? since : it->second) < kComes;
}

// A new game that both began: the others haven't joined yet, but they are in the same opening.
std::vector<uint8_t> players_here() { return s.intro ? std::vector<uint8_t>(s.new_game_with.begin(), s.new_game_with.end()) : known_players(); }

std::vector<uint8_t> missing_at_scene()
{
    std::vector<uint8_t> out;
    for (uint8_t p : players_here()) {
        // They say right now that they are in it. Their "reached" can have come earlier and be gone again with the end of the scene before (build 198: three
        // times 45 s in front of a picture that stood still, for somebody who was there all along).
        if (const auto it = s.scene_place.find(p); it != s.scene_place.end() && it->second.p.scene == s.gate_scene && s.now - it->second.at < 3.0) continue;
        if (const auto it = s.at_scene.find(p); it != s.at_scene.end()) {
            if (it->second.n == 255 || it->second.scene == s.gate_scene) continue;
            // In a scene that never was here: elsewhere, or further on. Two players who wait in two scenes would wait for each other.
            if (std::find(s.scenes_seen.begin(), s.scenes_seen.end(), it->second.scene) == s.scenes_seen.end()) continue;
        }
        // The opening: they are in it and don't say where. Something is wrong there, and nobody sits in front of a black picture for that.
        if (s.intro && s.remote_narr[p]) {
            double heard = std::max(s.gate_since, s.remote_narr_since[p]);
            if (const auto it = s.scene_place.find(p); it != s.scene_place.end()) heard = std::max(heard, it->second.at);
            if (s.now - heard > kSilent) continue;
        }
        if (s.intro || coming(p, s.gate_since)) out.push_back(p);
    }
    return out;
}

void scene_gate_tick()
{
    if (s.gate_scene.empty()) return;
    const auto who = missing_at_scene();
    const double t = s.now - s.gate_since;
    const bool want = !who.empty() && t < (s.intro ? kOpeningStartMax : kStartMax) && sc.skip_at < 0;
    if (want) {
        ui::set_status_text("wait_scene", "waiting_players", presence::wait_text(who, s.now, s.net.name_of));
        if (!g_start.on()) {
            bump("scene_start_waits");
            log().write("coop_scene_wait", JsonObj().add("scene", s.gate_scene).add("on", true).add("missing", static_cast<int64_t>(who.size())));
        }
        g_start.hold();
        return;
    }
    if (g_start.on()) {
        g_start.go();
        ui::clear_status("wait_scene");
        log().write("coop_scene_wait", JsonObj().add("scene", s.gate_scene).add("on", false).add("waited_s", t).add("timeout", !who.empty()));
    }
    s.gate_scene.clear();
}

// --- The same picture on both PCs ---
// Each player tells where their cutscene is; whoever is ahead stands still until the others are there. So it doesn't matter what held somebody up: the
// game's own pause (Esc), a slow PC, a menu.
constexpr double kAhead = 1.0, kLevel = 0.25;   // s: ahead by more than this waits, until it is about level again
UObject* g_main = nullptr;       // the sequence of the cutscene that is on
double g_main_t = -1;            // where it is
double g_main_from = 0;          // what it counts from

void place_tick()
{
    static double next = 0, held_since = 0, quiet_since = 0;
    if (!s.sequence_playing || sc.cine_key.empty() || sc.skip_at >= 0 || (s.net.battle_engaged && s.net.battle_engaged()) || players_here().empty()) {
        if (g_ahead.on()) { g_ahead.go(true); ui::clear_status("ahead"); log().write("coop_scene_ahead", JsonObj().add("on", false).add("why", "over")); }
        return;
    }
    if (s.now < next && s.now > next - 1) return;
    next = s.now + 0.25;
    const auto playing = game::playing_sequences();   // without those that are paused: they stay where they were
    if (!g_main) for (auto& [p, t] : playing) if (t >= 0 && t < 3.0 && (!g_main || t < g_main_t)) { g_main = p; g_main_t = t; }   // just begun
    // Not every cutscene counts from 0: Sophie's and the festival never had a place, so nobody waited for anybody in them (build 194, 198). By its file, then.
    if (!g_main) for (auto& [p, t] : playing) if (t > game::kNoTime && game::sequence_of(p).ends_with(sc.cine_key)) { g_main = p; g_main_from = game::sequence_start(p); if (g_main_from <= game::kNoTime) g_main_from = t; g_main_t = t - g_main_from; break; }
    static double told = 0;
    if (told != s.began_at && !g_start.on() && (g_main || s.now - s.began_at > 3.0)) {
        told = s.began_at;
        std::string all;
        if (!g_main) for (auto& [p, t] : playing) all += game::sequence_of(p) + " " + std::to_string(t) + "; ";
        log().write("coop_scene_place", JsonObj().add("scene", sc.cine_key).add("known", g_main != nullptr).add("at", g_main_t).add("from", g_main_from).add("playing", static_cast<int64_t>(playing.size())).add("others", all));
    }
    if (g_start.on() || s.began_at > quiet_since) quiet_since = s.now;
    if (!g_main) {   // its first picture isn't there yet: the opening takes 5 s more after the wait (build 159). Without a sequence at all: not for long
        if (s.now - quiet_since < 15.0) tell(proto::ScenePos{s.me, false, 0, sc.cine_key});
        return;
    }
    if (const auto it = playing.find(g_main); it != playing.end() && it->second > game::kNoTime) g_main_t = it->second - g_main_from;
    const bool paused = ue::get_bool(ue::get_object(game::controller(), STR("BP_CinematicSystem")), STR("CinematicPaused"));
    static bool was_paused = false;
    if (paused != was_paused) { was_paused = paused; log().write("coop_scene_paused", JsonObj().add("on", paused).add("scene", sc.cine_key).add("at_s", g_main_t)); }
    tell(proto::ScenePos{s.me, paused, static_cast<uint32_t>(std::max(0.0, g_main_t) * 1000), sc.cine_key});
    double ahead = 0;
    uint8_t who = 0;
    bool stopped = false;
    for (auto& [p, at] : s.scene_place) {
        if (at.p.scene != sc.cine_key || s.now - at.at > 5.0 || !s.remote_narr[p]) continue;   // elsewhere, through, or not heard of
        const double d = g_main_t - at.p.t_ms / 1000.0 - (at.p.paused ? 0 : std::min(0.5, s.now - at.at));
        if (d > ahead) { ahead = d; who = p; stopped = at.p.paused; }
    }
    static double worst = 0;
    if (std::fabs(ahead) > worst + 0.5) { worst = ahead; bump_max("scene_ahead_ms_max", sc.ahead_max_ms, static_cast<int>(ahead * 1000)); }
    const bool held = g_ahead.on();
    if (!held) held_since = s.now;
    static std::string given_up;   // the scene that somebody didn't come along in
    if (held && s.now - held_since >= kAheadMax) given_up = sc.cine_key;
    const bool want = ahead > (held ? kLevel : kAhead) && given_up != sc.cine_key;
    if (want) {
        const bool asked = sc.skip_others.count(who) && sc.skip_others[who] == sc.cine_key;   // skip_tick says so
        if (asked) ui::clear_status("ahead"); else ui::set_status("ahead", stopped ? "scene_paused_by" : "wait_generic", {s.net.name_of(who)});
        if (!held) { bump("scene_ahead_waits"); log().write("coop_scene_ahead", JsonObj().add("on", true).add("scene", sc.cine_key).add("ahead_s", ahead).add("player", static_cast<int>(who)).add("paused", stopped)); }
        g_ahead.hold();
    } else if (held) {
        g_ahead.go();
        ui::clear_status("ahead");
        log().write("coop_scene_ahead", JsonObj().add("on", false).add("ahead_s", ahead).add("waited_s", s.now - held_since));
    }
}

// Who watches the cutscene that is on here, or is on the way to it, and hasn't said that they want to skip it.
std::vector<uint8_t> against_skipping()
{
    std::vector<uint8_t> out;
    for (uint8_t p : players_here()) {
        const auto at = s.at_scene.find(p);
        const auto last = s.last_scene.find(p);
        if (at != s.at_scene.end() && at->second.n == 255) continue;
        const bool here = last != s.last_scene.end() && last->second == sc.cine_key;
        if (here && !s.remote_narr[p]) continue;   // through with it
        if (!here) {
            // Still loading or in an earlier scene: it isn't skipped before they have seen any of it. Further on already: not asked.
            const bool earlier = last == s.last_scene.end() || std::find(s.scenes_seen.begin(), s.scenes_seen.end(), last->second) != s.scenes_seen.end();
            if (!earlier || !(s.intro || coming(p, s.began_at))) continue;
        }
        if (const auto w = sc.skip_others.find(p); w == sc.skip_others.end() || w->second != sc.cine_key) out.push_back(p);
    }
    return out;
}

void want_skip()
{
    if (sc.skip_mine == sc.cine_key) return;
    sc.skip_mine = sc.cine_key;
    tell(proto::SceneSkip{s.me, ++sc.seq, sc.cine_key});
    bump("scene_skips_published");
}

// While the game stands still for the other player it may not take the key: Esc held for a second counts all the same.
void skip_key_tick()
{
    static double down_since = -1;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    const bool down = s.sequence_playing && !sc.cine_key.empty() && (g_start.on() || g_ahead.on()) && pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_ESCAPE) & 0x8000);
    if (!down) { down_since = -1; return; }
    if (down_since < 0) down_since = s.now;
    if (s.now - down_since >= 1.0) want_skip();
}

void skip_tick()
{
    static bool shown = false;
    const bool on = s.sequence_playing && !sc.cine_key.empty();
    const bool mine = on && sc.skip_mine == sc.cine_key;
    if (mine && sc.skip_at < 0) {
        if (const auto who = against_skipping(); who.empty()) {
            sc.skip_mine.clear();
            sc.skip_at = sc.next_skip_try = s.now;   // carried out in scene_tick
            sc.skip_tries = 0;
            sc.skip_seen_playing = false;
            g_start.go(true);   // the game has to run for it
            g_ahead.go(true);
            log().write("coop_scene_skip", JsonObj().add("scene", sc.cine_key));
        } else {
            std::string names;
            for (uint8_t p : who) names += (names.empty() ? "" : ", ") + s.net.name_of(p);
            ui::set_status("skip", "skip_mine", {names});
            shown = true;
            return;
        }
    }
    if (on && sc.skip_at < 0)
        for (auto& [p, scene] : sc.skip_others)
            if (scene == sc.cine_key) { ui::set_status("skip", "skip_other", {s.net.name_of(p)}); shown = true; return; }
    if (shown) { shown = false; ui::clear_status("skip"); }
}

std::vector<uint8_t> missing_at_question()
{
    std::vector<uint8_t> out;
    for (uint8_t p : known_players()) {
        const auto q = s.at_question.find(p);
        if (q != s.at_question.end() && (q->second.n == 255 || (q->second.scene == sc.talk && q->second.n >= s.questions))) continue;
        if (coming(p, s.question_since)) out.push_back(p);
    }
    return out;
}

// The mouse: the answers can't be clicked. The keyboard: the talk's own keys are off (context_wanted_locked).
void answers_clickable(bool on)
{
    for (UObject* o : choice_options()) {
        ue::Call c(o, STR("SetVisibility"));
        if (c) c.set_int(STR("InVisibility"), on ? 0 : 3).invoke();   // ESlateVisibility: Visible, HitTestInvisible
    }
}

void question_tick()
{
    if (!s.question_held && !s.choice_pending) return;
    const double t = s.now - s.question_since;
    std::vector<uint8_t> who;
    if (s.choice_pending && s.question_since >= 0 && sharing() && is_pilot() && !sc.apart && !game::in_battle() && t < kQuestionMax) who = missing_at_question();
    const bool want = !who.empty();
    if (want) ui::set_status_text("wait_scene", "waiting_players", presence::wait_text(who, s.now, s.net.name_of));
    static double next = 0;
    if (want && (s.now >= next || !s.question_held)) { next = s.now + 0.2; answers_clickable(false); }   // again: the answers may appear a moment later
    if (want == s.question_held) return;
    s.question_held = want;
    movement_lock_tick();
    if (want) bump("question_waits");
    else {
        if (s.choice_pending) answers_clickable(true);
        ui::clear_status("wait_scene");
    }
    log().write("coop_question_wait", JsonObj().add("on", want).add("question", s.questions).add("waited_s", t).add("timeout", !want && t >= kQuestionMax));
}

} // namespace

// A cutscene is on the screen here (its first picture).
void sequence_began()
{
    if (!s.active || s.ended || !(s.intro || sharing())) return;
    if (sc.cine_key.empty()) sc.cine_key = "?";
    g_main = nullptr;
    g_main_t = -1;
    g_main_from = 0;
    s.began_at = s.now;
    s.scenes_seen.push_back(sc.cine_key);
    if (s.scenes_seen.size() > 8) s.scenes_seen.pop_front();
    tell(proto::Reached{s.me, proto::ReachedWhat::Scene, 0, sc.cine_key});
    if (s.net.battle_engaged && s.net.battle_engaged()) return;   // in a fight: the turns wait for each other already
    s.gate_scene = sc.cine_key;
    s.gate_since = s.now;
    log().write("coop_scene_here", JsonObj().add("scene", s.gate_scene).add("missing", static_cast<int64_t>(missing_at_scene().size())));
}

void sequence_over()
{
    sc.skip_mine.clear();
    if (sc.skip_at >= 0) {   // skipped. The next cutscene can begin within a second and isn't meant (build 158 skipped the title along with the opening)
        bump("scene_skips_ok");
        log().write("coop_scene_skip_done", JsonObj().add("tries", sc.skip_tries).add("still_playing", false).add("after_s", s.now - sc.skip_at));
        sc.skip_at = -1;
    }
    s.gate_scene.clear();
    if (g_start.on()) { g_start.go(true); ui::clear_status("wait_scene"); }
    if (g_ahead.on()) { g_ahead.go(true); ui::clear_status("ahead"); }
}

// The game is about to skip the cutscene that is on. false: somebody still watches it, so this player only wants to.
bool skip_allowed()
{
    if (!s.active || s.ended || !(s.intro || sharing()) || sc.cine_key.empty() || sc.skip_at >= 0) return true;
    want_skip();
    if (!against_skipping().empty()) return false;
    sc.skip_mine.clear();   // the game does it itself now: no second try by skip_tick on top
    return true;
}

// Host: how far this PC's opening is, for those who are in the new game but haven't joined yet (publish leaves them out). They wait at its end, and
// their skip isn't held up by somebody who is through.
void tell_newcomers(const proto::NarrativeState& n)
{
    if (!s.host || s.now - s.intro_since > kIntroMax) return;
    for (uint8_t p : s.new_game_with) if (!peer_in_game(p)) s.net.send_to(p, n);
}

void question_asked()
{
    if (!s.active || s.ended || !sharing() || game::in_battle()) return;
    s.questions = std::min(s.questions + 1, 254);
    s.question_since = s.now;
    if (!sc.apart) tell(proto::Reached{s.me, proto::ReachedWhat::Question, static_cast<uint8_t>(s.questions), sc.talk});
}

// In another talk than the leader's: their answer doesn't wait for this player.
void told_apart() { tell(proto::Reached{s.me, proto::ReachedWhat::Question, 255, ""}); }

void on_reached(const proto::Reached& r)
{
    log().write("coop_reached", JsonObj().add("player", static_cast<int>(r.player)).add("what", static_cast<int>(r.what)).add("n", static_cast<int>(r.n)).add("scene", r.scene));
    if (r.player == s.me) return;
    // Out of the fight already, and further on (needs_me). Lines aren't told in a fight; a scene can be one of the fight's own, which was here before.
    if (r.n != 255 && game::in_battle()) {
        if (r.what != proto::ReachedWhat::Scene) s.talk_on = {r.player, s.now};
        else if (std::find(s.scenes_seen.begin(), s.scenes_seen.end(), r.scene) == s.scenes_seen.end()) s.scene_on = {r.player, s.now};
    }
    if (r.n != 255 && r.what == proto::ReachedWhat::Scene) s.book.there(r.player, r.scene, false, s.now);
    if (r.n != 255 && r.what == proto::ReachedWhat::Line && !game::in_battle()) s.book.there(r.player, r.scene, true, s.now, r.n == 1);
    if (r.what == proto::ReachedWhat::Scene) { s.at_scene[r.player] = r; s.last_scene[r.player] = r.scene; }
    else if (r.what == proto::ReachedWhat::Line) s.at_line[r.player] = r;
    else s.at_question[r.player] = r;
}

// --- The lines of a talk (D57) ---
// The leader turns the pages, and everybody is at the same line. Before, each player went at their own pace: one waited 22 s at the question for the other,
// whose lines ran on by themselves (two-PC session of 2026-12-31). n = 255: no more lines for now, the talk is over or its fight begins.
namespace {

constexpr double kLineMax = 240.0;  // s that somebody who is ahead waits for the leader's next line. With 30 s the lines ran on in jerks, and one player was
                                    // through a talk 21 s before the other (session of 2026-12-31: the leader took 225 s for one line)
Still g_line{"line_ahead"};
int g_tries = 0, g_tried_line = -1;  // presses for the same line
constexpr int kTries = 25;

const proto::Reached* leaders_line()
{
    const auto it = s.at_line.find(s.pilot);
    return it != s.at_line.end() && it->second.n > 0 && it->second.scene == sc.talk ? &it->second : nullptr;
}

// The fight of this talk has begun here: the lines after it are told anew.
void forget_ends() { std::erase_if(s.at_line, [](const auto& l) { return l.second.n == 255; }); }

void line_tick()
{
    static bool shown = false;
    static double tried = 0, ahead_since = -1;
    if (g_tried_line != s.lines) { g_tried_line = s.lines; g_tries = 0; }
    const bool battle = game::in_battle();
    if (battle) forget_ends();
    const bool led = !battle && lines_led();
    if (led != shown) { shown = led; if (led) ui::set_status("talk", "talk_led", {s.net.name_of(static_cast<uint8_t>(s.pilot))}); else ui::clear_status("talk"); }
    const auto* at = led ? leaders_line() : nullptr;
    const bool question = at && ahead_at_question(static_cast<uint8_t>(s.pilot));
    // Only while the line stands there: between two lines the talk needs the game to run, and a held game never got to the next one (test of build 178).
    const bool stands = at && ue::get_bool(game::dialogue_system(), STR("IsWaitingForDialogInput"));
    const bool ahead = at && !question && at->n != 255 && at->n < s.lines && !s.choice_pending && (stands || g_line.on());
    if (!ahead) ahead_since = -1; else if (ahead_since < 0) ahead_since = s.now;
    const bool hold = ahead && s.now - ahead_since > 1.0 && s.now - ahead_since < kLineMax;
    if (hold != g_line.on()) {
        if (hold) { bump("line_waits"); g_line.hold(); } else g_line.go();
        log().write("coop_line_wait", JsonObj().add("on", hold).add("here", s.lines).add("leader", at ? static_cast<int>(at->n) : -1));
    }
    if (!at || s.choice_pending || s.pick_open) return;
    if (at->n <= s.lines && !question) return;   // 255 is always more
    if (g_line.on() || game::is_game_paused() || g_tries >= kTries) return;
    if (stands ? s.now - s.line_at < 0.25 || s.now - tried < 0.4 : s.now - s.line_at < 3.0 || s.now - tried < 1.0) return;
    tried = s.now;
    ++g_tries;
    const bool ok = game::next_dialogue_line();
    bump("lines_followed");
    log().write("coop_line_next", JsonObj().add("here", s.lines).add("leader", static_cast<int>(at->n)).add("try", g_tries).add("stands", stands).add("ok", ok));
    if (g_tries == kTries) { bump("lines_stuck"); log().write("coop_line_stuck", JsonObj().add("here", s.lines)); }   // this player's own keys work again
}

} // namespace

// In a talk that the leader is in too, and whose lines they tell: this player's own keys for it are off.
bool lines_led() { return sharing() && !is_pilot() && !sc.apart && g_tries < kTries && leaders_line() && game::in_dialogue(); }

void line_began()
{
    if (!s.active || s.ended || !sharing() || game::in_battle()) return;
    s.lines = std::min(s.lines + 1, 254);
    s.line_at = s.now;
    log().write("coop_line", JsonObj().add("n", s.lines).add("leads", is_pilot()));
    if (!sc.apart) tell(proto::Reached{s.me, proto::ReachedWhat::Line, static_cast<uint8_t>(s.lines), sc.talk});
}

void lines_over()
{
    if (!s.active || s.ended || !sharing() || sc.apart || s.lines == 0) return;
    tell(proto::Reached{s.me, proto::ReachedWhat::Line, 255, sc.talk});
}

// Does that player see a question of this talk that isn't here yet? (They wait for this one: the reminder says so.)
bool ahead_at_question(uint8_t player)
{
    const auto q = s.at_question.find(player);
    return player == s.pilot && q != s.at_question.end() && q->second.n != 255 && q->second.scene == sc.talk && q->second.n > s.questions;
}

// The game is on its way from one scene to the next, usually behind a black picture: it isn't stopped there.
bool between_scenes()
{
    UObject* cs = ue::get_object(game::controller(), STR("BP_CinematicSystem"));
    return ue::get_bool(cs, STR("IsInTransition")) || ue::get_bool(cs, STR("IsSkippingCinematic"));
}

// Starts a game action of the game's files by its path, which is the same on every PC. "ran", or why not.
std::string call_game_action(const std::string& path)
{
    if (path.empty()) return "no action";
    UObject* action = ue::find_object(ue::from_utf8(path).c_str());
    if (!action && path.find(":PersistentLevel.") == std::string::npos) {   // not loaded here yet: its file first
        game::load_asset(ue::from_utf8(path.substr(0, path.find(':'))).c_str());
        action = ue::find_object(ue::from_utf8(path).c_str());
    }
    if (!action) return "not found";
    ue::Call ex(ue::get_object(game::controller(), STR("BP_GameActionExecutorComponent")), STR("ExecuteGameAction"));
    if (!ex) return "no executor";
    s.replaying = true;
    const bool ok = ex.set_object(STR("GameAction"), action).invoke();
    s.replaying = false;
    return ok ? "ran" : "failed";
}

namespace {

// The scene of that player never began here, and this game didn't get there by itself: it is started.
void start_theirs(uint8_t p, const scenes::Scene& o, int n)
{
    const auto it = s.start_of.find(p);
    std::string how = "not told how";
    const char* way = "";
    if (it != s.start_of.end() && (o.talk ? scene_name(it->second.sequence) : scene_key(it->second.scene, it->second.sequence)) == o.key) {
        const proto::SceneStart& m = it->second;
        std::vector<const char*> ways;
        // A zone that ran here already would begin with the scene before this one.
        const bool ran = sc.zone == m.cause_path && s.now - sc.zone_at < 600 && sc.local_scene_at >= sc.zone_at;
        if (m.cause == proto::SceneCause::Zone && !m.cause_path.empty() && !ran) ways.push_back("zone");
        if (m.cause == proto::SceneCause::Interaction && o.talk) ways.push_back("interaction");
        if (!m.action.empty()) ways.push_back("action");
        how = "no other way";
        if (n <= static_cast<int>(ways.size())) {
            way = ways[static_cast<size_t>(n - 1)];
            if (way == std::string_view("zone")) {
                UObject* zone = ue::find_object(ue::from_utf8(m.cause_path).c_str());
                s.replaying = true;
                ue::Call c(zone, STR("TryExecuteGameActionOnOverlap"));
                how = !zone ? "not found" : c && c.invoke() ? "ran" : "failed";
                s.replaying = false;
            } else if (way == std::string_view("interaction")) { s.interactions.push_back({++s.seq, m.cause_path, false}); how = "ran"; }
            else how = call_game_action(m.action);
        }
    }
    bump(how == "ran" ? "scene_catch_ups" : "scene_catch_ups_failed");
    log().write("coop_scene_catch_up", JsonObj().add("scene", o.key).add("talk", o.talk).add("player", static_cast<int>(p)).add("try", n).add("way", way).add("how", how)
                                           .add("after_s", s.now - o.at));
}

} // namespace

// The other player is in a scene or a talk, and none is on here (D60).
//  - They are still in the one that is through here: this game waits for them, but only once it has come to rest. Up to build 194 it stopped within 0.2 s, in
//    the black picture between two cutscenes, and never came to the one that the other player was in already.
//  - They are in one that never began here: this game is never stopped. It gets there by itself, or is brought there, and if nothing helps it goes on.
void scene_wait_tick(bool narr, bool battle)
{
    std::vector<uint8_t> who, behind;
    const scenes::Scene* elsewhere = nullptr;
    uint8_t elsewhere_who = 0;
    for (uint8_t p : narrative_players()) {
        who.push_back(p);
        const auto* o = s.book.of(p);
        if (s.book.behind(p, s.local_narr_end)) behind.push_back(p);
        else if (o && !s.book.had(*o) && !(o->talk && o->key == sc.apart_key)) { elsewhere = o; elsewhere_who = p; }
    }
    const bool moving = between_scenes();
    const bool screen = victory::open() || victory::just_left();   // a stopped game couldn't leave the victory screen, and may go on with a scene after it
    const bool opening = s.host ? joined_players() == 0 : s.want_join && s.cj != S::ClientJoin::Joined;
    const bool free = !narr && !battle && !screen && !moving && !s.sequence_playing && !elsewhere;
    const bool was = s.end_wait.on;
    const bool hold = s.end_wait.tick(free, !behind.empty(), s.now, opening ? kOpeningMax : scenes::kEndMax);
    if (hold != was) {
        if (hold) s.pause_reasons.insert("barrier"); else s.pause_reasons.erase("barrier");
        bump(hold ? "barrier_waits" : "barrier_releases");
        if (!hold && battle) bump("barrier_releases_battle");
        if (!hold) bump_max("barrier_wait_ms_max", sc.barrier_wait_max_ms, static_cast<int>((s.now - s.end_wait.since) * 1000));
        if (!hold && s.end_wait.given_up) bump("barrier_timeouts");
        const auto* o = behind.empty() ? nullptr : s.book.of(behind.front());
        log().write(hold ? "coop_barrier_hold" : "coop_barrier_release", JsonObj().add("scene", o ? o->key : std::string()).add("finished_here", true)
                         .add("waited_s", hold ? 0.0 : s.now - s.end_wait.since).add("timeout", s.end_wait.given_up).add("battle", battle).add("moving", moving));
    }
    const bool can = free_to_start() && !narr && !battle && !screen && !moving && !s.sequence_playing && sharing();
    if (const int n = s.catch_up.tick(can, elsewhere, s.now)) start_theirs(elsewhere_who, *elsewhere, n);
    static bool shown = false;
    const bool rest = !narr && !battle && !screen && !who.empty() && (hold || (s.end_wait.calm >= 0 && s.now - s.end_wait.calm >= scenes::kSettle) || s.catch_up.tries > 0);
    if (rest) ui::set_status_text("wait", hold ? "waiting_players" : "others_on", hold ? presence::wait_text(who, s.now, s.net.name_of) : presence::others_text(who, s.now, s.net.name_of));
    else if (shown) ui::clear_status("wait");
    shown = rest;
}

void together_tick()
{
    scene_gate_tick();
    place_tick();
    skip_key_tick();
    skip_tick();
    question_tick();
    line_tick();
}

} // namespace e33::explore::detail

namespace e33::explore {

void wish_to_skip() { if (detail::s.sequence_playing && !detail::sc.cine_key.empty()) detail::want_skip(); }
std::string scene_key_here() { return detail::sc.cine_key; }
std::string run_game_action(const std::string& path) { return detail::call_game_action(path); }
bool between_two_scenes() { return detail::between_scenes(); }

void talk_goes_to_fight() { detail::lines_over(); detail::forget_ends(); }

std::string needs_me(double since, int& who)
{
    using detail::s;
    if (!s.active || s.ended) return "";
    if (detail::sc.pending) { who = detail::sc.pending->player; return "scene"; }
    if (s.scene_on.at >= since) { who = s.scene_on.player; return "scene"; }
    if (s.talk_on.at >= since - 20.0) { who = s.talk_on.player; return "talk"; }   // they may have been out of the fight first
    if (s.pending_map) { who = s.pilot; return "area"; }
    if (s.host) for (auto& [p, pj] : s.peers) if (pj.state == detail::JoinState::Pending || pj.state == detail::JoinState::Waiting) { who = p; return "join"; }
    return "";
}

SceneLook scene_look() { return {detail::g_main ? detail::g_main_t : -1, detail::g_start.on() || detail::g_ahead.on(), detail::g_ahead.on()}; }

} // namespace e33::explore
