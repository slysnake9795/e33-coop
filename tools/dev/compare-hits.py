#!/usr/bin/env python3
"""Compare enemy hits between two players' logs of the same co-op session.

    python3 compare-hits.py HOST CLIENT [--all]

HOST and CLIENT are each an e33coop-*.jsonl file or the folder holding it
(ue4ss/Mods/E33Coop/logs/<date>). Needs a build that writes coop_enemy_hit.
Prints one line per turn whose hits differ, with the likely cause:

  ATTACK     different attack               -> enemy AI choice not synced
  TARGETING  same attack, same total hits,
             different heroes               -> target choice not synced
  HIT COUNT  same attack, different total   -> animation timing or a branch
             ("HIT COUNT?": attack name missing on one side, so ATTACK is possible)
  ACTOR      a different fighter's turn     -> turn order drifted

Reads only; standard library only.
"""
import argparse, collections, json, pathlib, re, sys


class Turn:
    def __init__(self):
        self.actor = None
        self.alive = None
        self.hits = []
        self.draws = []
        self.notes = collections.Counter()


def find_log(arg):
    p = pathlib.Path(arg)
    if p.is_file():
        return p
    found = sorted(p.rglob("e33coop-*.jsonl"), key=lambda f: f.stat().st_mtime)
    if not found:
        sys.exit(f"no e33coop-*.jsonl in {p}")
    if len(found) > 1:
        print(f"note: {len(found)} logs in {p}, using the newest: {found[-1]}", file=sys.stderr)
    return found[-1]


EVENT = re.compile(r"(ActionEffectEvent_)?(Skill|Hit|Effect)_")
# Montage built on the fly by the game: the number is different on every launch, so it never names an attack.
UNNAMED_MONTAGE = re.compile(r"AnimMontage_\d+$")


def attack_of(hit):
    """Name of the attack event carrying a hit: outermost script event, else a named animation."""
    events = [f["n"] for f in hit.get("frames", []) if EVENT.match(f.get("n", ""))]
    if events:
        return events[-1]
    montage = hit.get("montage") or ""
    return montage if montage and not UNNAMED_MONTAGE.match(montage) else "?"


NOTES = {"coop_middle_hero": "GetMiddleHero", "coop_unsynced_targeting": "GetRandomCharacterByBuffCritera"}


def load(path):
    turns, battle, traced, bad = collections.OrderedDict(), None, False, 0
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            try:
                e = json.loads(line)
            except ValueError:
                bad += 1   # last line cut by a crash
                continue
            ev, d, t = e.get("ev"), e.get("data") or {}, e.get("turn", -1)
            if ev in ("coop_turn_begin", "coop_enemy_hit"):
                traced, battle = True, d["battle"]
            elif ev not in NOTES and ev != "coop_draw":
                continue
            if battle is None or t < 1:
                continue
            turn = turns.setdefault((battle, t), Turn())
            if ev == "coop_turn_begin":
                turn.actor, turn.alive = (d["actor_kind"], d["actor_spot"], d["actor"]), sorted(d["alive"])
            elif ev == "coop_enemy_hit":
                turn.hits.append(d)
            elif ev == "coop_draw":
                turn.draws.append((d.get("stream"), d.get("rank"), round(float(d.get("value", 0)), 6)))
            else:
                turn.notes[NOTES[ev]] += 1
    if not traced:
        sys.exit(f"{path}: no coop_enemy_hit / coop_turn_begin lines. Was this made with the diagnostic build?")
    if bad:
        print(f"note: {bad} unreadable line(s) in {path}", file=sys.stderr)
    return turns


def verdict(a, b):
    if a.actor and b.actor and a.actor[:2] != b.actor[:2]:
        return "ACTOR"
    sa, sb = [h["spot"] for h in a.hits], [h["spot"] for h in b.hits]
    na = [x for x in dict.fromkeys(map(attack_of, a.hits)) if x != "?"]
    nb = [x for x in dict.fromkeys(map(attack_of, b.hits)) if x != "?"]
    # A cut-short attack shows fewer animations: only a name the other side never reaches counts as another attack.
    if na and nb and na[: len(nb)] != nb[: len(na)]:
        return "ATTACK"
    if len(sa) != len(sb):
        return "HIT COUNT" if na and nb else "HIT COUNT?"
    if sa != sb:
        return "TARGETING"
    return None


def show(name, t):
    seq = " ".join(f"{h['spot']}{'j' if h['jumpable'] else ''}@{h['t_ms'] / 1000:.1f}s" for h in t.hits) or "none"
    names = ", ".join(dict.fromkeys(map(attack_of, t.hits))) or "-"
    print(f"    {name:6} {len(t.hits):2} hits on heroes: {seq}\n           attack: {names}   alive: {t.alive}")
    if t.notes:
        print("           unsynced pickers called: " + ", ".join(f"{k} x{v}" for k, v in t.notes.items()))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("host"), ap.add_argument("client")
    ap.add_argument("--all", action="store_true", help="also list turns that match")
    a = ap.parse_args()
    host, client = load(find_log(a.host)), load(find_log(a.client))
    tally, only = collections.Counter(), 0
    for key in sorted(set(host) | set(client)):
        h, c = host.get(key), client.get(key)
        if h is None or c is None:
            only += 1
            continue
        if not h.hits and not c.hits and verdict(h, c) is None:
            continue
        v = verdict(h, c)
        tally[v or "same"] += 1
        if v is None and not a.all:
            continue
        print(f"battle {key[0]} turn {key[1]}  {v or 'same'}  ({(h.actor or c.actor or (0, 0, '?'))[2]})")
        show("host", h), show("client", c)
        if v and h.alive != c.alive:
            print("    ! different heroes alive at the start of this turn: random targets can differ because of that")
        if v:
            hd, cd = collections.Counter(h.draws), collections.Counter(c.draws)
            for who, extra in (("host", hd - cd), ("client", cd - hd)):
                for s, r, val in list(extra)[:4]:
                    print(f"    ! random roll only on {who}: {s} #{r} = {val}")
    print("\nturns with hits: " + (", ".join(f"{k} {n}" for k, n in tally.most_common()) or "none in common"))
    if only:
        print(f"{only} turn(s) seen by one player only (joined later, or a log is cut short)")


if __name__ == "__main__":
    main()
