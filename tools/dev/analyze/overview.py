# Every launch of one coop-fight.ps1 zip against the host: python3 -I overview.py FOLDER (after unpacking)
# Prints failed checks, unusual events, corrected turns, turn states and random draws that differ, and the pictos the mod gave.
import collections, glob, json, os, sys
root = sys.argv[1]
WORDS = ("miss", "fail", "timeout", "differs", "exception", "lost", "mismatch", "count_diff", "hooks_")
SHOW = ("coop_start_pictos", "coop_early_buffs_kept", "hooks_missing", "coop_free_aim_part_differs", "coop_free_aim_shots_lost", "tr_death", "tr_revive")

def load(stage):
    out = []
    for f in glob.glob(os.path.join(glob.escape(root), stage, "e33coop-*.jsonl"))[:1]:
        for line in open(f, encoding="utf-8", errors="replace"):
            try: out.append(json.loads(line))
            except ValueError: print(stage, "unreadable line:", line[:80])
    return out

def flat(x, p=""):
    if isinstance(x, dict):
        for k, v in x.items(): yield from flat(v, p + "." + k)
    elif isinstance(x, list):
        for i, v in enumerate(x): yield from flat(v, "%s.%d" % (p, i))
    else: yield p, x

def states(log): return {e["turn"]: dict(flat(e["data"])) for e in log if e["ev"] == "tr_turn"}
def draws(log): return {(e["turn"], e["data"]["stream"], e["data"]["rank"]): e["data"]["value"] for e in log if e["ev"] == "coop_draw"}

stages = sorted((d for d in os.listdir(root) if os.path.isdir(os.path.join(root, d))), key=lambda d: (d != "host", d))
logs = {s: load(s) for s in stages}
H, D = states(logs.get("host", [])), draws(logs.get("host", []))
for s in stages:
    log, T = logs[s], states(logs[s])
    try: res = json.load(open(os.path.join(root, s, "result.json"), encoding="utf-8-sig"))
    except OSError: res = {"reason": "no result (crash, freeze or timeout)"}
    print("##", s, len(T), "turns,", res.get("reason"), "| failed checks:", [(c["name"], c["actual"]) for c in res.get("checks", []) if not c.get("ok")])
    print("  ", {k: n for k, n in collections.Counter(e["ev"] for e in log).items() if any(w in k for w in WORDS)})
    for e in log:
        d = e["data"]
        if e["ev"] == "coop_resync": print("   corrected turn", e["turn"], "fixed" if d.get("fixed") else "NOT FIXED", [(x["u"], x["f"], x.get("local", "")[:90], x.get("host", "")[:90]) for x in d["diff"]])
        elif e["ev"] in SHOW: print("  ", e["turn"], e["ev"], str({k: v for k, v in d.items() if k != "names"})[:240])
    if s == "host": continue
    for t in sorted(set(T) & set(H)):
        diff = [(k, H[t].get(k), T[t].get(k)) for k in sorted(set(H[t]) | set(T[t])) if H[t].get(k) != T[t].get(k)]
        if diff: print("   STATE DIFF turn", t, diff[:5])
    mine, last = draws(log), max(T, default=0)
    print("   draws:", len(mine), "| other value:", sum(1 for k in mine if k in D and D[k] != mine[k]),
          "| only here, by turn:", dict(collections.Counter(k[0] for k in mine if k not in D)),
          "| only on the host:", dict(collections.Counter(k[0] for k in D if k not in mine and k[0] < last)))
