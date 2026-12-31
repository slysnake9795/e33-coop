// Nobody goes on alone in a scene that both players watch (D49, from the two PCs' logs of Dan's first prologue, 2026-12-31).
//  - A cutscene, any of them: whoever has it on the screen first stands still on its first pictures until the others have it too. The opening of a new
//    game was the worst case: one PC had it 25 s before the other, which took 32 s to load. The end was already shared (the barrier in poll_tick).
//  - Skipping: only once everybody who still watches that cutscene wants to (Dan, 2026-12-31). Who is through with it, or gone, isn't asked.
//  - Questions in a talk: the lines go on at each player's own pace, so one was at the question 19 to 25 s before the other. The leader's answer waits
//    until everybody sees the question. A fight that the answer starts then starts on both PCs at once.
#include "explore_internal.hpp"

namespace e33::explore::detail {

namespace {

// Never stuck: somebody who leaves or whose connection is lost is no longer waited for at once (on_peer_left, on_session_end), and these are the limits.
constexpr double kSceneMax = 300.0, kQuestionMax = 90.0;
constexpr double kComes = 10.0;   // somebody who has done nothing that keeps them for that long, and still isn't there, doesn't come

std::map<UObject*, double> g_seq_at;     // where the running sequences were when the wait began
std::vector<UObject*> g_seq_paused;      // those that went on although the game is paused, stopped one by one
bool g_seq_checked = false;

// Everybody, also those who are still in their own new game (publish leaves them out on the host).
void tell(const proto::Reached& r)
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
        if (const auto it = s.at_scene.find(p); it != s.at_scene.end()) {
            if (it->second.n == 255 || it->second.scene == s.gate_scene) continue;
            // In a scene that never was here: elsewhere, or further on. Two players who wait in two scenes would wait for each other.
            if (std::find(s.scenes_seen.begin(), s.scenes_seen.end(), it->second.scene) == s.scenes_seen.end()) continue;
        }
        if (s.intro || coming(p, s.gate_since)) out.push_back(p);
    }
    return out;
}

void sequence_call(UObject* player, const wchar_t* fn) { if (ue::Call c(player, fn); c) c.invoke(); }

void scene_gate_tick()
{
    if (s.gate_scene.empty()) return;
    const auto who = missing_at_scene();
    const double t = s.now - s.gate_since;
    const bool want = !who.empty() && t < kSceneMax, held = pause_held("scene_start");
    if (want) ui::set_status_text("wait_scene", "waiting_players", presence::wait_text(who, s.now, s.net.name_of));
    if (want && !held) {
        hold_pause("scene_start", true);
        g_seq_at = game::playing_sequences();
        g_seq_checked = false;
        bump("scene_start_waits");
        log().write("coop_scene_wait", JsonObj().add("scene", s.gate_scene).add("on", true).add("missing", static_cast<int64_t>(who.size())).add("sequences", static_cast<int64_t>(g_seq_at.size())));
    } else if (want && !g_seq_checked && t > 1.0) {
        // Does the cutscene stand still with the game? If not, the sequence itself is paused.
        g_seq_checked = true;
        double moved = 0;
        for (auto& [p, at] : game::playing_sequences()) {
            auto it = g_seq_at.find(p);
            if (it == g_seq_at.end() || at - it->second < 0.3) continue;
            moved = std::max(moved, at - it->second);
            sequence_call(p, STR("Pause"));
            g_seq_paused.push_back(p);
        }
        log().write("coop_scene_still", JsonObj().add("moved_s", moved).add("stopped", static_cast<int64_t>(g_seq_paused.size())));
    }
    if (want) return;
    if (!held) { s.gate_scene.clear(); return; }
    hold_pause("scene_start", false);
    ui::clear_status("wait_scene");
    if (!g_seq_paused.empty()) {
        for (UObject* p : game::actor_instances(STR("LevelSequencePlayer")))   // only those that still exist
            if (std::find(g_seq_paused.begin(), g_seq_paused.end(), p) != g_seq_paused.end()) sequence_call(p, STR("Play"));
        g_seq_paused.clear();
    }
    log().write("coop_scene_wait", JsonObj().add("scene", s.gate_scene).add("on", false).add("waited_s", t).add("timeout", !who.empty()));
    s.gate_scene.clear();
}

// Who still watches the cutscene that is on here and hasn't said that they want to skip it.
std::vector<uint8_t> against_skipping()
{
    std::vector<uint8_t> out;
    for (uint8_t p : players_here()) {
        const auto at = s.at_scene.find(p);
        if (at == s.at_scene.end() || at->second.n == 255 || at->second.scene != sc.cine_key || !s.remote_narr[p]) continue;
        if (const auto w = sc.skip_others.find(p); w == sc.skip_others.end() || w->second != sc.cine_key) out.push_back(p);
    }
    return out;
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
        if (q != s.at_question.end() && (q->second.n == 255 || (q->second.scene == scene_name(sc.local_scene) && q->second.n >= s.questions))) continue;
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
    s.scenes_seen.push_back(sc.cine_key);
    if (s.scenes_seen.size() > 8) s.scenes_seen.pop_front();
    tell({s.me, proto::ReachedWhat::Scene, 0, sc.cine_key});
    if (s.net.battle_engaged && s.net.battle_engaged()) return;   // in a fight: the turns wait for each other already
    s.gate_scene = sc.cine_key;
    s.gate_since = s.now;
    log().write("coop_scene_here", JsonObj().add("scene", s.gate_scene).add("missing", static_cast<int64_t>(missing_at_scene().size())));
}

void sequence_over()
{
    sc.skip_mine.clear();
    s.gate_scene.clear();
    if (pause_held("scene_start")) { hold_pause("scene_start", false); ui::clear_status("wait_scene"); }
}

// The game is about to skip the cutscene that is on. false: somebody still watches it, so this player only wants to.
bool skip_allowed()
{
    if (!s.active || s.ended || !(s.intro || sharing()) || sc.skip_at >= 0 || against_skipping().empty()) return true;
    if (sc.skip_mine != sc.cine_key) {
        sc.skip_mine = sc.cine_key;
        const proto::SceneSkip m{s.me, ++sc.seq, sc.cine_key};
        if (!s.host) s.net.publish(m, true);
        else for (auto& [p, pj] : s.peers) s.net.send_to(p, m);
        bump("scene_skips_published");
    }
    return false;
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
    if (!sc.apart) tell({s.me, proto::ReachedWhat::Question, static_cast<uint8_t>(s.questions), scene_name(sc.local_scene)});
}

// In another talk than the leader's: their answer doesn't wait for this player.
void told_apart() { tell({s.me, proto::ReachedWhat::Question, 255, ""}); }

void on_reached(const proto::Reached& r)
{
    log().write("coop_reached", JsonObj().add("player", static_cast<int>(r.player)).add("what", static_cast<int>(r.what)).add("n", static_cast<int>(r.n)).add("scene", r.scene));
    if (r.player == s.me) return;
    if (r.what == proto::ReachedWhat::Scene) s.at_scene[r.player] = r;
    else s.at_question[r.player] = r;
}

// Does that player see a question of this talk that isn't here yet? (They wait for this one: the reminder says so.)
bool ahead_at_question(uint8_t player)
{
    const auto q = s.at_question.find(player);
    return player == s.pilot && q != s.at_question.end() && q->second.n != 255 && q->second.scene == scene_name(sc.local_scene) && q->second.n > s.questions;
}

void together_tick()
{
    scene_gate_tick();
    skip_tick();
    question_tick();
}

} // namespace e33::explore::detail
