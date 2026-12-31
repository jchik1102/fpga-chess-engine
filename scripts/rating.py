"""Computes a rating from a match with the opponents' ratings held fixed."""
import random
import re
import sys
from collections import defaultdict
from pathlib import Path

PUBLISHED = {"stash-9": 1268, "blunder-4.0.0": 1613, "stash-11": 1686, "stash-12": 1881, "stash-13": 1965, "blunder-5.0.0": 2016,
             "stash-14": 2057, "blunder-6.1.0": 2105, "stash-15.3": 2172, "stash-17.0": 2296,
             "stash-19.0": 2472, "stash-20.0.1": 2510, "blunder-7.4.0": 2519, "blunder-7.6.0": 2618, "weiss-0.8": 2607,
             "weiss-0.9": 2649, "blunder-8.5.5": 2662, "stash-21.0": 2713, "weiss-0.10": 2847}


def load(path, player):
    games, last = [], None
    for g in re.split(r"(?=\[Event )", Path(path).read_text(errors="replace")):
        tag = dict(re.findall(r'\[(\w+) "([^"]*)"\]', g))
        score = {"1-0": 1, "0-1": 0, "1/2-1/2": 0.5}.get(tag.get("Result"))
        if score is None or player not in (tag["White"], tag["Black"]) or tag.get("Termination") == "unterminated":
            continue
        white = tag["White"] == player
        games.append((tag["Black" if white else "White"], score if white else 1 - score, tag.get("FEN", "")))
    return games


def rating(games):
    total, lo, hi = sum(s for _, s, _ in games), 0, 5000
    if total in (0, len(games)):
        return float("-inf") if total == 0 else float("inf")
    for _ in range(40):
        r = (lo + hi) / 2
        if sum(1 / (1 + 10 ** ((PUBLISHED[o] - r) / 400)) for o, _, _ in games) < total:
            lo = r
        else:
            hi = r
    return r


def report(path, player):
    games = [g for g in load(path, player) if g[0] in PUBLISHED]
    pairs = defaultdict(list)
    for g in games:
        pairs[g[0], g[2]].append(g)
    pairs, rng = list(pairs.values()), random.Random(1)
    trials = sorted(rating([g for p in rng.choices(pairs, k=len(pairs)) for g in p]) for _ in range(1000))
    lines = [f"{player}: about {rating(games):.0f} (95% interval {trials[25]:.0f} to {trials[974]:.0f}) from {len(games)} games, opponents fixed at their CCRL Blitz ratings"]
    for o in sorted({g[0] for g in games}, key=PUBLISHED.get):
        s = [g[1] for g in games if g[0] == o]
        lines.append(f"  against {o:14} ({PUBLISHED[o]}): +{s.count(1)} -{s.count(0)} ={s.count(.5)}, {100 * sum(s) / len(s):.0f}% of {len(s)}, alone {rating([(o, x, '') for x in s]):.0f}")
    return "\n".join(lines)


if __name__ == "__main__":
    print(report(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else "DE10-Lite"))
