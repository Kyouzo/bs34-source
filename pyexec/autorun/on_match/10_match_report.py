"""Runs once per match scene, then ticks every TICK_PERIOD while it lasts.

Writes ipc/match_log.txt, capped at 256 KB and rotated to .1. The tick keeps a
per-match counter in RUN['state'], which is the same dict for the whole match
and is replaced only when the scene key changes.
"""

import time

state = RUN["state"]
space = RUN["space"]

state["matches"] = int(state.get("matches", 0)) + 1
state["opened"] = time.time()
state["beats"] = 0
state["spaceno"] = getattr(space, "spaceno", None) if space is not None else None


def _append(line):
    path = RUN["autorun"].ipc_dir() + "/match_log.txt"
    try:
        import os

        if os.path.getsize(path) > 256 * 1024:
            os.replace(path, path + ".1")
    except Exception:
        pass
    try:
        with open(path, "a", encoding="utf-8", errors="replace") as f:
            f.write(line + "\n")
    except Exception:
        pass


def tick(run):
    state = run["state"]
    state["beats"] = int(state.get("beats", 0)) + 1


def stop(run):
    state = run["state"]
    dur = time.time() - float(state.get("opened", time.time()))
    _append("%s match=%d spaceno=%r dur=%.0fs beats=%d key=%s end" % (
        time.strftime("%Y-%m-%d %H:%M:%S"),
        int(state.get("matches", 0)),
        state.get("spaceno"),
        dur,
        int(state.get("beats", 0)),
        run["key"],
    ))


_append("%s match=%d spaceno=%r key=%s start" % (
    time.strftime("%Y-%m-%d %H:%M:%S"),
    state["matches"],
    state["spaceno"],
    RUN["key"],
))
RUN["log"]("match %d spaceno=%r" % (state["matches"], state["spaceno"]))
