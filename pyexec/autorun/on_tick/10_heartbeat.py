"""Heartbeat for the resident tick.

Loads once per scene, then runs `tick` every TICK_PERIOD. Writes
ipc/autorun_heartbeat.txt, which is the fastest way to answer "is the
scheduler still alive after that match reset".
"""

import time

state = RUN["state"]
state.setdefault("born", time.time())
state["scene"] = RUN["key"]


def tick(run):
    state = run["state"]
    state["beats"] = int(state.get("beats", 0)) + 1
    g = run["genv"]
    space = run["space"]
    av = getattr(g, "avatar", None) if g is not None else None
    text = "\n".join([
        "beats=%d up=%.0fs" % (state["beats"], time.time() - float(state["born"])),
        "scene=%s" % run["key"],
        "spaceno=%r" % (getattr(space, "spaceno", None),),
        "in_hall=%r" % (getattr(g, "is_in_hall", None) if g is not None else None,),
        "avatar=%r" % (getattr(av, "name", None),),
        "time=%s" % time.strftime("%H:%M:%S"),
    ]) + "\n"
    run["autorun"].write_text("autorun_heartbeat.txt", text)


def stop(run):
    run["log"]("heartbeat stop after %d beats" % int(run["state"].get("beats", 0)))
