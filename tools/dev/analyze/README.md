Reading the zips made by coop-fight.ps1 and repeat-fight.ps1. Run with `python3 -I`; the zips are only read, nothing in them is executed.

- `overview.py FOLDER`: after unpacking. Every launch against the host: failed checks, corrected turns, states and random draws that differ, pictos given. Start here for `-Pictos` and `-Weak`.
- `crash-stack.py CRASH.dmp`: what the game was doing when it crashed.
- `turn-order.py ZIP NEW_FOLDER`: unpacks the zip, then prints every turn on both sides (who acts, HP, AP, turn-order value), kicks, repairs, and a same/DIFF line per turn. Start here for the other tests.
- `compare-sides.py FOLDER [full]`: after unpacking. Same attacks on the same heroes? Largest time gap, repairs, stalls.
- `defeat-log.py ZIP NEW_FOLDER`: defeat screen tests, both sides in order, with failed checks.
- `fights-match.py FOLDER`: after unpacking. Are the random seeds, draws and hits identical in every fight? Also lists save reloads and hook problems.
- `add-skill.py SRC.sav DST.sav HERO SKILL`: gives a hero a skill in a COPY of a save (made THUNDER.sav).

The joining side stops a few turns before the host, so DIFF on the very last turns only means that the log ended.
`hook_error` lines during battle setup (turn -1) are normal: the mod retries until the class is ready.
`coop_defense_verdict_mismatch` on the host is the stand-in player claiming a dodge that did not happen.
