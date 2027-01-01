// Pilote et suiveurs : PilotState, suivi fluide (D23), entrées de déplacement du suiveur.
#include "explore_internal.hpp"

namespace e33::explore::detail {

// --- Pilote et suiveurs -------------------------------------------------------------------------
void pilot_tick()
{
    if (s.now < s.next_pilot_send) return;
    // Échéance cumulée : avec « maintenant + 50 ms », un envoi partait toutes les 4 images à 60 i/s (~15 par seconde,
    // mesuré le 2026-10-22 : écarts de 60-70 ms à la réception).
    s.next_pilot_send = std::max(s.next_pilot_send + kPilotPeriod, s.now - kPilotPeriod);
    if (s.host && joined_players() == 0) return;
    if (!s.host && s.cj != S::ClientJoin::Joined && s.want_join) return;
    UObject* pawn = game::explore_pawn();
    if (!pawn && !game::map_change_in_progress()) mount::pilot_without_pawn(s.now);   // diagnostic : monture ?
    if (!pawn || game::map_change_in_progress()) return;
    game::PawnState ps;
    if (!game::pawn_state(pawn, ps)) return;
    s.local_speed = std::hypot(ps.vel[0], ps.vel[1]);
    s.local_speed_at = s.now;
    proto::PilotState m;
    m.pilot = s.me;
    m.seq = ++s.pilot_seq;
    m.level = game::current_level();
    m.x = ps.pos[0]; m.y = ps.pos[1]; m.z = ps.pos[2]; m.yaw = ps.yaw;
    m.vx = ps.vel[0]; m.vy = ps.vel[1]; m.vz = ps.vel[2];
    mount::fill_pilot(pawn, m, s.now);   // mode de déplacement, monture (carte du monde)
    m.t_ms = 1 + static_cast<uint32_t>(std::fmod(s.now * 1000.0, 4.0e9));   // horloge du pilote (tampon du suiveur)
    if (auto it = g_char_of.find(pawn); it != g_char_of.end()) m.chr = it->second;   // personnage affiché
    pose::read(pawn, m);
    s.net.publish(m, false);
}

void follow_buf_reset(FollowCtl& c, const char* why)
{
    if (!c.buf.empty()) log().write("coop_follow_buffer_reset", JsonObj().add("why", why).add("samples", static_cast<int64_t>(c.buf.size())));
    c.buf.clear();
    c.off_high = 0;
    c.discontinuity_at = s.now;
}

// Suiveur : position du pilote reçue -> tampon.
void follow_push(FollowCtl& c, const proto::PilotState& p)
{
    const bool clock = p.t_ms != 0;
    if (p.pilot != c.pilot || p.level != c.level || clock != c.clock) {
        follow_buf_reset(c, p.pilot != c.pilot ? "pilot" : p.level != c.level ? "level" : "clock");
        c.pilot = p.pilot; c.level = p.level; c.clock = clock;
    }
    PilotSample smp;
    smp.t = clock ? p.t_ms / 1000.0 : s.now;
    smp.pos[0] = p.x; smp.pos[1] = p.y; smp.pos[2] = p.z;
    smp.vel[0] = p.vx; smp.vel[1] = p.vy; smp.vel[2] = p.vz;
    smp.yaw = p.yaw;
    if (!c.buf.empty()) {
        const PilotSample& last = c.buf.back();
        if (!clock && smp.t <= last.t + 0.005) smp.t = last.t + 0.01;   // deux positions lues dans la même image
        if (clock && smp.t <= last.t) {
            // En retard (réordonnée) : rangée à sa place si elle sert encore, sinon ignorée.
            if (smp.t <= c.buf.front().t) return;
            auto it = std::upper_bound(c.buf.begin(), c.buf.end(), smp.t, [](double t, const PilotSample& x) { return t < x.t; });
            if (it != c.buf.begin() && std::prev(it)->t == smp.t) return;
            c.buf.insert(it, smp);
            return;
        }
        // Trou de données (pilote en chargement, client qui recharge) ou saut du pilote (téléportation, grappin) :
        // pas d'interpolation à travers ; le suiveur peut alors être téléporté (classé « gap »).
        const double gap = smp.t - last.t;
        const double px = last.pos[0] + last.vel[0] * std::min(gap, 0.5), py = last.pos[1] + last.vel[1] * std::min(gap, 0.5);
        const double jump = std::hypot(smp.pos[0] - px, smp.pos[1] - py);
        if (gap > 1.0 || jump > 400 || std::fabs(smp.pos[2] - last.pos[2]) > 400) {
            bump("follow_discontinuities");
            log().write("coop_follow_discontinuity", JsonObj().add("gap_ms", static_cast<int64_t>(gap * 1000.0)).add("jump", std::round(jump)));
            follow_buf_reset(c, "discontinuity");
        }
    }
    // Transit minimal (horloge du pilote -> la nôtre). Une latence durablement plus haute (> 0,5 s, 3 fois de suite) ou
    // une autre horloge du pilote réinitialise la référence.
    const double o = s.now - smp.t;
    if (c.buf.empty()) { c.off = o; c.off_high = 0; }
    else if (o < c.off) { c.off = o; c.off_high = 0; }
    else if (o > c.off + 0.5) {
        if (++c.off_high >= 3) {
            log().write("coop_follow_clock_reset", JsonObj().add("shift_ms", static_cast<int64_t>((o - c.off) * 1000.0)));
            c.off = o;
            c.off_high = 0;
        }
    } else c.off_high = 0;
    c.buf.push_back(smp);
    c.last_arrival = s.now;
    while (c.buf.size() > 2 && c.buf.back().t - c.buf.front().t > 2.0) c.buf.pop_front();
}

bool follow_render(const FollowCtl& c, double r, Rendered& out)
{
    if (c.buf.empty()) return false;
    const PilotSample& front = c.buf.front();
    const PilotSample& back = c.buf.back();
    if (r <= front.t) {
        for (int i = 0; i < 3; ++i) { out.pos[i] = front.pos[i]; out.vel[i] = front.vel[i]; }
        out.yaw = front.yaw;
        return true;
    }
    if (r >= back.t) {
        const double ex = r - back.t;
        out.starved = ex > 0.0;
        out.stale = ex > kExtrapolateMax;
        const double k = std::min(ex, kExtrapolateMax);
        for (int i = 0; i < 3; ++i) { out.pos[i] = back.pos[i] + back.vel[i] * k; out.vel[i] = out.stale ? 0.0 : back.vel[i]; }
        out.yaw = back.yaw;
        return true;
    }
    auto it = std::upper_bound(c.buf.begin(), c.buf.end(), r, [](double t, const PilotSample& x) { return t < x.t; });
    const PilotSample& b = *it;
    const PilotSample& a = *std::prev(it);
    if (std::hypot(b.pos[0] - a.pos[0], b.pos[1] - a.pos[1]) > 1500) {   // the player was put somewhere else: no way in between
        for (int i = 0; i < 3; ++i) { out.pos[i] = b.pos[i]; out.vel[i] = b.vel[i]; }
        out.yaw = b.yaw;
        return true;
    }
    const double h = std::max(1e-3, b.t - a.t), f = std::clamp((r - a.t) / h, 0.0, 1.0);
    const double h00 = 2 * f * f * f - 3 * f * f + 1, h10 = f * f * f - 2 * f * f + f, h01 = -2 * f * f * f + 3 * f * f, h11 = f * f * f - f * f;
    for (int i = 0; i < 3; ++i) {
        out.pos[i] = h00 * a.pos[i] + h10 * h * a.vel[i] + h01 * b.pos[i] + h11 * h * b.vel[i];
        out.vel[i] = a.vel[i] + (b.vel[i] - a.vel[i]) * f;
    }
    out.yaw = a.yaw + (std::fmod(b.yaw - a.yaw + 540.0, 360.0) - 180.0) * f;
    return true;
}

// Vitesse de sprint de l'ALS relevée par le mod (rattrapage du suiveur) -> rendue.
void max_speed_restore(UObject* pawn)
{
    if (!fc.max_written || !pawn) return;
    fc.max_written = false;
    if (fc.speeds_ok) game::set_pawn_sprint_speed(pawn, fc.speeds.sprint);
}

void sprint_start(UObject* pawn)
{
    if (!s.sprint_touched) s.gait_before = game::pawn_gait(pawn, true);
    s.sprint_touched = true;
    s.follow_sprint = true;
    // SetDesiredGait directement : SprintAction (la touche du joueur) restait sans effet sur le pion suiveur (repli
    // systématique après 0,6 s dans p8_sprint_client, 2026-10-23).
    s.sprint_method = game::set_pawn_desired_gait(pawn, 2) ? 2 : 0;
    fc.next_gait_assert = s.now + 0.5;
    ++fstats.sprints;
    bump("follow_sprints");
    if (!s.sprint_logged) {   // une fois par session (le résumé compte les suivants)
        s.sprint_logged = true;
        log().write("coop_follow_sprint", JsonObj().add("method", s.sprint_method).add("gait_before", s.gait_before)
                                             .add("gait", game::pawn_gait(pawn)));
    }
}

void sprint_off(UObject* pawn)
{
    if (game::pawn_gait(pawn, true) == 2) game::set_pawn_desired_gait(pawn, s.gait_before >= 0 && s.gait_before != 2 ? s.gait_before : 1);
    max_speed_restore(pawn);
}

void sprint_stop(UObject* pawn)
{
    fc.sprint = false;
    if (!s.follow_sprint) { max_speed_restore(pawn); return; }
    s.follow_sprint = false;
    if (pawn) sprint_off(pawn);
}

// Plus suiveur (pilote, combat, chargement, fin) : sprint et vitesse rendus au pion s'il est encore là.
void sprint_release()
{
    fc.moving = false;
    fc.follow_since = -1;
    if (!s.follow_sprint && !fc.max_written) return;
    sprint_stop(game::in_battle() ? nullptr : game::explore_pawn());
}

// --- On the world map, where only the leader moves: this player's figure is steered behind the leader's.
void teleport_follower(UObject* pawn, const Rendered& R, const char* why, double err, double dz, double rv, double own_speed)
{
    game::location(pawn, fc.tp_from);
    game::teleport_pawn(pawn, R.pos, R.yaw);
    bump("follower_teleports");
    if (std::string(why) != "gap") bump("follower_teleports_nogap");
    ++fstats.teleports;
    fc.teleport_at = s.now;
    fc.far_since = fc.dz_since = fc.stuck_since = -1;
    log().write("coop_follower_teleport", JsonObj().add("why", why).add("distance", err).add("dz", dz).add("pilot_speed", rv).add("own_speed", own_speed)
                                             .add("gait", game::pawn_gait(pawn)).add("sprint", s.follow_sprint)
                                             .add("age_ms", static_cast<int64_t>((s.now - s.last_pilot_at) * 1000.0)));
}

// The leader's position, seen from here. In a level each player walks by their own stick (explore_free.cpp), so nothing below touches their hero:
// only the world map is left, where the leader moves for everybody.
void follow_tick()
{
    if (!s.last_pilot || s.last_pilot->pilot != s.pilot) { sprint_release(); return; }
    if (!s.host && s.want_join && s.cj != S::ClientJoin::Joined) return;
    if (game::map_change_in_progress() || game::in_battle()) {
        // MaxWalkSpeed éventuellement réglée : rendue au retour du pion (max_written gardé).
        s.follow_sprint = false; fc.sprint = false; fc.moving = false; fc.follow_since = -1;
        return;
    }
    UObject* pawn = game::explore_pawn();
    if (!pawn) return;
    const auto& p = *s.last_pilot;
    const std::string level = game::current_level();
    if (level != p.level) {
        // Niveau différent sans MapChange reçu (perdu, ou arrivé avant nous) : on rejoint le niveau du pilote.
        // Seulement sur une position fraîche : un pilote qui charge n'envoie plus rien (sa dernière zone est périmée).
        if (s.now - s.last_pilot_at > 1.5) { s.level_mismatch_since = -1; return; }
        if (s.level_mismatch_since < 0) s.level_mismatch_since = s.now;
        if (s.now - s.level_mismatch_since > 8.0) {
            s.level_mismatch_since = -1;
            bump("level_resyncs");
            log().write("coop_level_resync", JsonObj().add("mine", level).add("pilot", p.level));
            {
                // Point d'apparition du dernier MapChange vers ce niveau, s'il est connu (sinon point principal du niveau).
                auto it = s.map_spawns.find(p.level);
                game::change_map(ue::from_utf8(p.level), it == s.map_spawns.end() ? std::wstring() : ue::from_utf8(it->second));
            }
        }
        return;
    }
    s.level_mismatch_since = -1;
    // Carte du monde : pilote sur Esquie (vol, nage) non reproductible ici -> pion tenu en fantôme sur le pilote (D19).
    if (own::walks_free() || (own::watching() && !(p.flags & (proto::kPilotWorldMap | proto::kPilotMount)))) {
        sprint_release();
        game::PawnState at;
        if (fc.buf.empty() || !game::pawn_state(pawn, at)) return;
        s.local_speed = std::hypot(at.vel[0], at.vel[1]);
        s.local_speed_at = s.now;
        if (own::walks_free()) own::free_tick();   // the one who only watches: own::watch_tick
        return;
    }
    if (mount::follow(pawn, p, s.now - s.last_pilot_at, s.now, s.net.bump)) {
        if (fc.sprint || fc.max_written || s.follow_sprint) sprint_stop(pawn);
        fc.moving = false;
        fc.follow_since = -1;
        return;
    }
    if (fc.buf.empty()) return;
    game::PawnState me;
    if (!game::pawn_state(pawn, me)) return;
    const double own_speed = std::hypot(me.vel[0], me.vel[1]);
    s.local_speed = own_speed;
    s.local_speed_at = s.now;
    if (fc.follow_since < 0) fc.follow_since = s.now;
    const double ctl_dt = std::clamp(s.now - fc.ctl_last, 0.0, 0.1);
    fc.ctl_last = s.now;
    // Vitesses ALS du pion (relues toutes les 2 s)
    if (s.now - fc.speeds_at > 2.0 && !fc.max_written) {   // pas pendant que le mod a relevé le sprint
        fc.speeds_at = s.now;
        fc.speeds_ok = game::pawn_gait_speeds(pawn, fc.speeds);
    }
    const double run_speed = fc.speeds_ok ? fc.speeds.run : 350.0, sprint_speed = fc.speeds_ok ? fc.speeds.sprint : 720.0;
    // Pilote rendu (tampon d'interpolation)
    Rendered R;
    if (!follow_render(fc, s.now - fc.off - (fc.clock ? kRenderDelay : kRenderDelayNoClock), R)) return;
    const PilotSample& last = fc.buf.back();
    const double ex_now = std::clamp(s.now - fc.off - last.t, 0.0, 0.25);
    const double pilot_now_speed = std::hypot(last.vel[0], last.vel[1]);
    const double ex = R.pos[0] - me.pos[0], ey = R.pos[1] - me.pos[1], dz = R.pos[2] - me.pos[2];
    const double err = std::hypot(ex, ey);
    const double gap_now = std::hypot(last.pos[0] + last.vel[0] * ex_now - me.pos[0], last.pos[1] + last.vel[1] * ex_now - me.pos[1]);
    s.follow_error = gap_now;
    const double rv = std::hypot(R.vel[0], R.vel[1]);
    // Statistiques (résumé toutes les 15 s)
    auto& f = fstats;
    if (f.since < 0) f.since = s.now;
    const double fdt = f.last_t < 0 ? 0.0 : std::clamp(s.now - f.last_t, 0.0, 0.25);
    f.last_t = s.now;
    ++f.ticks;
    f.err_sum += gap_now;
    f.err_max = std::max(f.err_max, gap_now);
    f.age_max = std::max(f.age_max, s.now - s.last_pilot_at);
    f.pilot_speed_max = std::max(f.pilot_speed_max, pilot_now_speed);
    if (fc.moving) { f.own_speed_sum += own_speed; ++f.own_speed_n; }
    f.own_speed_max = std::max(f.own_speed_max, own_speed);
    if (R.starved) f.starved_s += fdt;
    // Téléportation
    const char* tp = nullptr;
    const bool after_gap = s.now - fc.discontinuity_at < 3.0;
    if (err > kTeleportDistance && after_gap) tp = "gap";
    else if (err > 2 * kTeleportDistance) tp = "far";
    else if (err > kTeleportDistance) {
        if (fc.far_since < 0) { fc.far_since = s.now; fc.far_err0 = err; }
        else if (s.now - fc.far_since > 1.0) { if (err > fc.far_err0 - 50) tp = "far"; else { fc.far_since = s.now; fc.far_err0 = err; } }
    } else fc.far_since = -1;
    if (!tp) {
        if (std::fabs(dz) > 400) { if (fc.dz_since < 0) fc.dz_since = s.now; else if (s.now - fc.dz_since > 0.5) tp = after_gap ? "gap" : "dz"; }
        else fc.dz_since = -1;
    }
    // Téléportation annulée par le jeu (pion revenu là où il était : 4017 téléportations en 25 min chez l'hôte le
    // 2026-10-25, une par image, cible 700 u plus bas) : attente croissante avant la suivante (1, 2, 4, 8 s, 10 s au plus).
    if (tp && s.now - fc.teleport_at < 2.0 && std::hypot(me.pos[0] - fc.tp_from[0], me.pos[1] - fc.tp_from[1]) < 300 && std::fabs(me.pos[2] - fc.tp_from[2]) < 300) {
        ++fc.tp_fails;
        fc.tp_block_until = s.now + std::min(10.0, static_cast<double>(1 << std::min(fc.tp_fails - 1, 4)));
        bump("follower_teleports_undone");
        log().write("coop_follower_teleport_undone", JsonObj().add("why", tp).add("fails", fc.tp_fails).add("wait_s", fc.tp_block_until - s.now).add("dz", std::round(dz)));
    } else if (tp && s.now - fc.teleport_at > 10.0) fc.tp_fails = 0;
    if (tp && s.now < fc.tp_block_until) tp = nullptr;
    const bool fresh = s.now - s.last_pilot_at < 1.0;   // mesures d'arrivée (changement de niveau) : position récente du pilote seulement
    if (tp) { if (fresh) mt_follow(gap_now, true, 0, 0); teleport_follower(pawn, R, tp, err, dz, rv, own_speed); return; }
    // Vitesse voulue : celle du pilote rendu + rattrapage de l'écart, plafonnée.
    double vx = R.vel[0] + kFollowGain * ex, vy = R.vel[1] + kFollowGain * ey;
    double vc = std::hypot(vx, vy);
    const double vmax = sprint_speed * kCatchUpMax;
    if (vc > vmax) { vx *= vmax / vc; vy *= vmax / vc; vc = vmax; }
    // Départ / arrêt (hystérésis) : arrêt seulement pilote arrêté et pion arrivé.
    // Positions en retard (pointe réseau, < 1 s) : ni arrêt ni sortie du sprint (mesuré : arrêt puis freinage en plein sprint).
    const bool late = R.starved && s.now - fc.last_arrival < 1.0;
    int started = 0, stopped = 0;
    if (!fc.moving && (rv > 30 || err > 70)) { fc.moving = true; bump("follow_starts"); ++f.starts; started = 1; }
    else if (fc.moving && rv < 10 && err < 25 && !late) {
        fc.moving = false;
        ++f.stops;
        stopped = 1;
    }
    if (fresh) mt_follow(gap_now, false, started, stopped);
    // Pion bloqué (obstacle) : vitesse voulue nette mais immobile 2 s -> téléportation.
    if (fc.moving && vc > 200 && own_speed < 40 && err > 150) {
        if (fc.stuck_since < 0) fc.stuck_since = s.now;
        else if (s.now - fc.stuck_since > 2.0) { teleport_follower(pawn, R, "stuck", err, dz, rv, own_speed); return; }
    } else fc.stuck_since = -1;
    // Allure : sprint quand le pilote rendu sprinte (> 1,1 x course), ou pour rattraper un retard net (> 120 u) ; course
    // dès qu'il repasse sous la course et que le retard est faible. Sans délai : le pion ralentit avec le pilote (avant :
    // sprint gardé 0,3 s, le pion dépassait le pilote puis freinait d'un coup).
    const bool want_sprint = fc.moving && (rv > run_speed * 1.1 || (err > 120 && vc > run_speed * 1.08));
    // Sortie du sprint seulement une fois la vitesse de sprint redescendue près de la course (rampe ci-dessous) : sinon
    // l'ALS freine d'un coup jusque sous la course (mesuré : 737 -> 206 u/s en 0,1 s).
    const bool keep_sprint = fc.moving && (late || rv > run_speed * 1.03 || vc > run_speed * 1.03 || fc.sprint_set > run_speed + 30);
    if (want_sprint && !fc.sprint) { fc.sprint = true; fc.sprint_set = std::max(own_speed, run_speed + 15); sprint_start(pawn); }
    else if (fc.sprint && !keep_sprint) sprint_stop(pawn);
    if (fc.sprint) {
        f.sprint_s += fdt;
        if (own_speed > run_speed + 50) f.sprint_gait_ok_s += fdt;
        if (s.now >= fc.next_gait_assert) {   // le jeu peut remettre l'allure (fin de dialogue, zone…)
            fc.next_gait_assert = s.now + 0.5;
            if (game::pawn_gait(pawn, true) != 2) game::set_pawn_desired_gait(pawn, 2);
        }
    } else if (s.sprint_touched && s.now >= fc.next_gait_assert) {
        fc.next_gait_assert = s.now + 0.5;
        if (game::pawn_gait(pawn, true) == 2) sprint_off(pawn);   // sprint resté après un combat ou un chargement
    }
    const float* mws = game::pawn_max_walk_speed(pawn);
    if (!fc.sprint && fc.max_written) max_speed_restore(pawn);
    if (!fc.moving || vc < 1) return;
    double scale;
    if (fc.sprint) {
        // Entrée pleine (l'ALS n'accorde le sprint qu'au-delà de 0,9). La vitesse suit la vitesse voulue par la vitesse de
        // sprint des réglages ALS (de la course + 15 à 1,2 x le sprint, rendue ensuite) : le pion ralentit avec le pilote
        // au lieu de rester à 720 puis de freiner d'un coup au passage en course (mesuré : 662 -> 185 u/s en 0,1 s).
        // Vitesse lissée : montée en ~0,1 s, descente limitée à 1500 u/s² (le pilote passe de 720 à 350 en ~0,25 s), pas de
        // va-et-vient d'une image à l'autre (une vitesse max qui passe sous la vitesse du pion le fait freiner).
        scale = 1.0;
        const double target = std::clamp(vc, run_speed + 15.0, vmax);
        const double cdt = ctl_dt;
        if (target > fc.sprint_set) fc.sprint_set += (target - fc.sprint_set) * std::min(1.0, cdt / 0.1);
        else fc.sprint_set = std::max(target, fc.sprint_set - 1500.0 * cdt);
        if (fc.speeds_ok) {
            fc.max_written = true;
            game::set_pawn_sprint_speed(pawn, static_cast<float>(fc.sprint_set));
        }
    } else {
        const double cap = mws && *mws > 10.0f ? static_cast<double>(*mws) : run_speed;
        scale = std::clamp(vc / cap, 0.0, 1.0);
    }
    game::move_pawn(pawn, vx / vc, vy / vc, scale);
}

void set_pilot(uint8_t p, const char* why)
{
    if (p == s.pilot) return;
    log().write("coop_pilot_change", JsonObj().add("from", static_cast<int>(s.pilot)).add("to", static_cast<int>(p)).add("why", why));
    s.pilot = p;
    s.last_pilot.reset();
    bump("pilot_changes");
    // The host's talk or scene began in the same moment as one here, and the host kept the lead: it counts now.
    if (sc.contested && p == sc.contested->player && s.now - sc.contested_at < 3.0) { sc.pending = sc.contested; sc.pending_at = sc.scene_rx_at = s.now; bump("scenes_received"); }
    sc.contested.reset();
}

void key_tick()
{
    // F8 : prendre la main (fenêtre du jeu au premier plan seulement).
    const bool down = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    if (down && !s.f8_down) {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid == GetCurrentProcessId()) request_pilot();
    }
    s.f8_down = down;
}

UObject* input_sub()
{
    return game::input_subsystem();
}

UObject* locomotion_context(size_t i)
{
    return game::loaded_asset(kLocomotionContexts[i]);
}

std::optional<int> context_priority(UObject* sub, UObject* imc)
{
    ue::Call has(sub, STR("HasMappingContext"));
    if (!has) return std::nullopt;
    has.set_object(STR("MappingContext"), imc).invoke();
    if (!has.out_bool(STR("ReturnValue"))) return std::nullopt;
    return static_cast<int>(has.out_int(STR("OutFoundPriority")));
}

bool context_wanted_locked(size_t i)
{
    const bool follower = sharing() && !is_pilot() && !game::in_battle();
    if (i < 5 && own::walks_free()) return false;
    if (i < 4) return follower && game::explore_pawn();   // déplacement
    // Interactions, also in a talk: given back when it began, that key took the one for the next line (two-PC session of 2026-12-31, F did nothing).
    if (i == 4) return follower && game::explore_pawn();
    if (s.question_held) return true;                     // the leader's answer waits for the others (explore_together.cpp)
    return follower && !sc.apart && (s.choice_pending || lines_led());   // the leader answers and turns the pages
}

void movement_lock_tick()
{
    bool any = false;
    for (size_t i = 0; i < std::size(kLocomotionContexts); ++i) any = any || context_wanted_locked(i);
    if (!any && s.removed_locomotion.empty()) return;
    UObject* sub = input_sub();
    if (!sub) return;
    for (size_t i = 0; i < std::size(kLocomotionContexts); ++i) {
        UObject* imc = locomotion_context(i);
        if (!imc) continue;
        const auto prio = context_priority(sub, imc);
        const bool lock = context_wanted_locked(i);
        if (lock && prio) {
            ue::Call rm(sub, STR("RemoveMappingContext"));
            if (!rm) return;
            rm.set_object(STR("MappingContext"), imc).invoke();
            if (!s.removed_locomotion.count(imc)) s.removed_locomotion[imc] = *prio;
            bump(i < 4 ? "movement_contexts_removed" : "follower_actions_blocked");
            log().write("coop_movement_context", JsonObj().add("removed", ue::to_utf8(imc->GetName())).add("priority", *prio));
        } else if (!lock) {
            auto it = s.removed_locomotion.find(imc);
            if (it == s.removed_locomotion.end()) continue;
            // Jamais rendus en combat : le jeu y retire lui-même les contextes d'exploration et les remet à la fin.
            // Rendu en combat, IMC_Locomotion_Default_ALS (priorité 1) passait devant IMC_BattleDefense (0) et prenait
            // RB (parade) et RT (contres, tir de la visée libre) à la manette du client (essai à deux PC du 2026-10-24).
            if (game::in_battle()) continue;
            if (i == 5 && !prio && !game::in_dialogue()) { s.removed_locomotion.erase(it); continue; }   // the talk is over, and the game has put its keys away itself
            if (!prio) {
                ue::Call add(sub, STR("AddMappingContext"));
                if (!add) return;
                add.set_object(STR("MappingContext"), imc).set_int(STR("Priority"), it->second).invoke();
                bump("movement_contexts_restored");
                log().write("coop_movement_context", JsonObj().add("restored", ue::to_utf8(imc->GetName())).add("priority", it->second));
            }
            s.removed_locomotion.erase(it);
        }
    }
}

// Diagnostic (essai à deux PC du 2026-10-24, 16:08) : meneur client immobile malgré F8 et ses contextes de déplacement
// rendus ; relancer le jeu a réglé le problème. Une touche de déplacement tenue (clavier) ou une entrée de mouvement
// reçue par le pion, sans vitesse pendant 3 s : on relève tout ce qui peut bloquer (une fois par minute au plus).
void pilot_stuck_tick()
{
    static double next = 0, since = -1, next_log = 0;
    if (s.now < next) return;
    next = s.now + 0.5;
    UObject* pawn = game::explore_pawn();
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (!sharing() || !is_pilot() || !pawn || game::in_battle() || !world_ready() || pid != GetCurrentProcessId()) { since = -1; return; }
    bool key = false;
    for (int vk : std::initializer_list<int>{'W', 'A', 'S', 'D', 'Z', 'Q', VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT}) key = key || (GetAsyncKeyState(vk) & 0x8000) != 0;
    double in[3] = {0, 0, 0}, vel[3] = {0, 0, 0};
    if (ue::Call c(pawn, STR("GetLastMovementInputVector")); c && c.invoke() && c.param_size(STR("ReturnValue")) == 24)
        std::memcpy(in, c.param_ptr(STR("ReturnValue")), sizeof in);
    if (ue::Call c(pawn, STR("GetVelocity")); c && c.invoke() && c.param_size(STR("ReturnValue")) == 24)
        std::memcpy(vel, c.param_ptr(STR("ReturnValue")), sizeof vel);
    const bool wants = key || std::abs(in[0]) + std::abs(in[1]) > 0.1;
    const bool moving = std::abs(vel[0]) + std::abs(vel[1]) + std::abs(vel[2]) > 10;
    if (!wants || moving) { since = -1; return; }
    if (since < 0) { since = s.now; return; }
    if (s.now - since < 3.0 || s.now < next_log) return;
    next_log = s.now + 60.0;
    bump("pilot_stuck");
    UObject* pc = game::controller();
    game::MoveInfo ps;
    game::move_info(pawn, ps);
    bool ignored = false;
    if (ue::Call c(pc, STR("IsMoveInputIgnored")); c && c.invoke()) ignored = c.out_bool(STR("ReturnValue"));
    JsonObj o;
    o.add("key", key).add("input_x", in[0]).add("input_y", in[1]).add("move", ps.move).add("custom", ps.custom).add("attached", ps.attached)
     .add("move_ignored", ignored)
     .add("dialogue", game::in_dialogue()).add("cinematic", game::playing_cinematic()).add("paused", game::pause_menu_visible())
     .add("removed_contexts", static_cast<int64_t>(s.removed_locomotion.size()))
     .add("w_contexts", game::active_contexts_with_key("W")).add("z_contexts", game::active_contexts_with_key("Z"));
    log().write("coop_pilot_stuck", o);
}

} // namespace e33::explore::detail
