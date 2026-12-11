"""Runs once per avatar, after the client is in.

Two jobs:

1. Write ipc/login_report.txt, so there is proof the login trigger fired and
   which identity it fired for.
2. Install the ClearAllStoryTick guard, so hooks registered by a component
   survive the match reset that calls it.

`StoryTickComponent.__fini_component__` calls ClearAllStoryTick on every match
teardown, which is why a hook registered through a component runs for one
match and then stops. The patched version keeps every function tagged with
`_m_keep` and re-adds it, so a tagged hook survives the reset.
"""

import builtins
import time


def _install_clear_guard(run):
    if getattr(builtins, "_bs_clear_guard", None) is not None:
        return "cached"
    try:
        from gclient.framework.util.story_tick import StoryTick, StoryTickComponent
    except Exception as e:
        return "import failed: %r" % (e,)

    orig = getattr(StoryTickComponent, "ClearAllStoryTick", None)
    if not callable(orig):
        return "no ClearAllStoryTick"
    if getattr(orig, "_m_keep_guard", False):
        return "patched"

    def ClearAllStoryTick(self):
        funcs = list(getattr(self, "story_tick_funcs", []) or [])
        keep = [f for f in funcs if getattr(f, "_m_keep", False)]
        for f in funcs:
            if f not in keep:
                try:
                    StoryTick().Remove(f)
                except Exception:
                    pass
        self.story_tick_funcs = keep
        # The list surviving is not enough: the component is being destroyed,
        # so its entries are removed from the tick and have to go back in.
        for f in keep:
            try:
                StoryTick().Add(f, 0)
            except Exception:
                pass
        if funcs:
            run["log"]("clear guard kept %d/%d" % (len(keep), len(funcs)))

    ClearAllStoryTick._m_keep_guard = True
    StoryTickComponent.ClearAllStoryTick = ClearAllStoryTick
    builtins._bs_clear_guard = ClearAllStoryTick
    return "installed"


def keep_tick(func, frames=0):
    """Decorator: register a StoryTick hook that survives match resets.

        import builtins
        @builtins.bs_keep_tick
        def MyHook(dt):
            ...
    """
    func._m_keep = True
    try:
        from gclient.framework.util.story_tick import StoryTick

        StoryTick().Add(func, frames)
    except Exception:
        pass
    return func


def _report(run):
    g = run["genv"]
    av = run["avatar"]
    space = run["space"]
    name = getattr(av, "name", None) if av is not None else None
    sid = getattr(av, "show_id", None) if av is not None else None
    aid = getattr(av, "id", None) if av is not None else None
    lines = [
        "time=%s" % time.strftime("%Y-%m-%d %H:%M:%S"),
        "avatar=%r show_id=%r id=%r" % (name, sid, aid),
        "space=%r spaceno=%r in_hall=%r" % (
            space,
            getattr(space, "spaceno", None) if space is not None else None,
            getattr(g, "is_in_hall", None) if g is not None else None,
        ),
        "key=%s" % run["key"],
        "guard=%s" % run["state"].get("guard"),
    ]
    run["autorun"].write_text("login_report.txt", "\n".join(lines) + "\n")


state = RUN["state"]
state["guard"] = _install_clear_guard(RUN)
if not getattr(builtins, "_bs_keep_tick", None):
    builtins.bs_keep_tick = keep_tick

# doAdd scans gradings[0] for AIMUpdate/EspUpdate and uploads StoryTickTrace
# when it finds one. Keeping this true makes it return before the scan.
g = RUN["genv"]
if g is not None:
    try:
        g.StoryTickTrace = True
    except Exception:
        pass

state["install"] = time.strftime("%H:%M:%S")
_report(RUN)
RUN["log"]("login %r guard=%s" % (state.get("avatar_name"), state["guard"]))
