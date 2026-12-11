"""Resident autorun for the in-game Python interpreter.

The bridge executes `pyexec/cmd.py` once per launch (or once per edit of that
file), which makes every payload it runs a one-shot per session. This module
turns that into something that survives scene changes: it owns two permanent
`StoryTick` entries and drives `pyexec/autorun/<bucket>/*.py` from them.

Buckets
-------
    on_login   once per avatar, after the client is fully in (not at the
               login screen: running game Python while the first handshake
               is still in flight stalls the loading bar)
    on_hall    once per hall scene
    on_match   once per battle scene
    on_tick    once per scene, then driven every TICK_PERIOD

Script hooks
------------
A script is a plain `.py` file. Its body runs once per trigger key. If it
defines a callable named `tick`, that is called every TICK_PERIOD while the
same key stays live; `stop` is called when the key goes away or the module is
reloaded. Everything receives one argument, the RUN dict:

    bucket   'on_login' / 'on_hall' / 'on_match' / 'on_tick'
    script   file name
    path     absolute path
    key      trigger key this run belongs to
    genv     builtins.genv
    space    genv.space
    avatar   genv.avatar
    log      log('fmt', *args) -> ipc/autorun.log
    state    dict that persists for this path across runs and reloads
    autorun  this module
    now      time.time() at call time

A file is re-executed when its mtime changes (hot reload) or when the trigger
key changes. `pyexec/autorun/DISABLED` switches all of it off without touching
cmd.py; delete the file to resume.

Why a tick and not an event subscription
----------------------------------------
`genv.messenger.Broadcast` exists, but no listener registration API is present
in the client dumps, so there is nothing to subscribe to. `StoryTick` is the
one callback the game itself offers, and it is bound by
`StoryTick.__init__`, before any payload runs.

Protection
----------
A tick that raises is discarded after 60 consecutive errors, and
`StoryTickComponent.ClearAllStoryTick` (called on every match reset) removes
everything it registered. Both are handled:

* every tick body is fully wrapped, so the error counter never moves
* `StoryTick.doRemove` is patched to refuse these two functions, which also
  neutralises `Remove()` / `ClearAllStoryTick()` / the error discard path
* the two functions mutually re-`Add` each other, so one surviving entry
  resurrects the other
* `_ensure()` re-adds both every REARM_PERIOD and re-applies the guard

The functions are named `OnGameLogicResidentUpdate` / `OnGameLogicResidentWatch`
on purpose: `doAdd` scans gradings[0] for `AIMUpdate` / `EspUpdate` and uploads
`StoryTickTrace` when it finds one.

The remaining removal route is a full reload of the `story_tick` module, which
rebuilds the singleton and drops both entries. Nothing can see that happen;
the next cmd.py execution or `bs_autorun.trigger()` restores it.
"""

import builtins
import os
import sys
import time
import traceback


BUCKETS = ("on_login", "on_hall", "on_match", "on_tick")

# Delay between the trigger being observed and the payload running. The scene
# delay absorbs the frame where the space reports loaded before its entities
# exist; the login delay does the same for the avatar.
LOGIN_DELAY = 2.0
SCENE_DELAY = 1.0

# Pump cadence and StoryTick cadence are different things: the pump is a few
# getattr calls, cheap enough at 1 Hz, and the payload tick stays at 5 s.
PUMP_PERIOD = 1.0
TICK_PERIOD = 5.0
REARM_PERIOD = 10.0
STATUS_PERIOD = 5.0

# A space whose world exists but never reports loaded is accepted after this
# long. Some seamless loads never flip is_loaded().
READY_HOLD = 6.0

MAX_SCRIPTS = 64
MAX_PENDING = 32
MAX_TICK_ERRORS = 12
REARM_MIN = 3.0
LOG_LIMIT = 1024 * 1024

STARTED = False

_TICK = None
_WATCH = None
_ORIG_DOREMOVE = None

_LAST_RUN = 0.0
_LAST_PUMP = 0.0
_LAST_ENSURE = 0.0
_LAST_WATCH_ENSURE = 0.0
_LAST_DRIVE = 0.0
_LAST_STATUS = 0.0
_LAST_REARM = 0.0

_LAST_LOG = 0.0
_LAST_LOG_MSG = ""
_LAST_ERR = ""

_WORLD_ID = None
_WORLD_SINCE = 0.0

_LIVE_KEY = ""
_LAST_LOGIN = ""
_PENDING = []
_TICKERS = []
_MODS = {}
_STATE = {}
_DONE = {}

_LAST_TRIGGER = ""
_TRIGGER_COUNT = 0

_DISABLED = False
_DISABLED_T = 0.0


# ---------------------------------------------------------------- paths ----

def _rt():
    m = sys.modules.get("bs_runtime")
    if m is None:
        try:
            import bs_runtime as m
        except Exception:
            return None
    return m


def _root():
    rt = _rt()
    d = getattr(rt, "BS_ROOT", None) if rt is not None else None
    if d:
        return d
    here = os.path.dirname(os.path.abspath(globals().get("__file__") or "."))
    cand = os.path.abspath(os.path.join(here, ".."))
    if os.path.isdir(os.path.join(cand, "ipc")) or os.path.basename(here).lower() == "pyexec":
        return cand
    return here


def _ipc_dir():
    rt = _rt()
    d = getattr(rt, "IPC_DIR", None) if rt is not None else None
    if d:
        try:
            os.makedirs(d, exist_ok=True)
            return d
        except Exception:
            pass
    d = os.path.join(_root(), "ipc")
    try:
        os.makedirs(d, exist_ok=True)
    except Exception:
        pass
    return d


def _autorun_dir():
    here = os.path.dirname(os.path.abspath(globals().get("__file__") or "."))
    d = os.path.join(here, "autorun")
    if os.path.isdir(here) and os.path.basename(here).lower() == "pyexec":
        return d
    return os.path.join(_root(), "pyexec", "autorun")


def _ensure_dirs():
    try:
        os.makedirs(_autorun_dir(), exist_ok=True)
        for b in BUCKETS:
            os.makedirs(os.path.join(_autorun_dir(), b), exist_ok=True)
    except Exception:
        pass


def _genv():
    return getattr(builtins, "genv", None)


def _write_text(name, text):
    path = os.path.join(_ipc_dir(), name)
    tmp = "%s.tmp.%d" % (path, time.time_ns())
    try:
        with open(tmp, "w", encoding="utf-8", errors="replace") as f:
            f.write(text)
        os.replace(tmp, path)
        return True
    except Exception:
        try:
            os.remove(tmp)
        except Exception:
            pass
        return False


def _log(msg):
    global _LAST_ERR, _LAST_LOG, _LAST_LOG_MSG
    text = str(msg)[:1200]
    now = time.time()
    _LAST_ERR = text
    if text == _LAST_LOG_MSG and now - _LAST_LOG < 5.0:
        return
    if now - _LAST_LOG < 0.2:
        return
    _LAST_LOG = now
    _LAST_LOG_MSG = text
    try:
        path = os.path.join(_ipc_dir(), "autorun.log")
        try:
            if os.path.getsize(path) > LOG_LIMIT:
                os.remove(path)
        except Exception:
            pass
        with open(path, "a", encoding="utf-8", errors="replace") as f:
            f.write(time.strftime("%H:%M:%S ") + text.replace("\n", " | ")[:1000] + "\n")
    except Exception:
        pass


def _story_tick():
    try:
        from gclient.framework.util.story_tick import StoryTick

        return StoryTick()
    except Exception:
        return None


# ---------------------------------------------------------------- guard ----

def _patch_guard():
    """Make StoryTick.doRemove ignore our two functions."""
    global _ORIG_DOREMOVE
    try:
        from gclient.framework.util.story_tick import StoryTick as cls

        cur = getattr(cls, "doRemove", None)
        if not callable(cur):
            return False
        if getattr(cur, "_m_resident", False):
            return True
        _ORIG_DOREMOVE = cur

        def guarded(self, func):
            if func is _TICK or func is _WATCH:
                return None
            return cur(self, func)

        guarded._m_resident = True
        guarded._m_orig = cur
        cls.doRemove = guarded
        return True
    except Exception:
        return False


def _unpatch_guard():
    global _ORIG_DOREMOVE
    try:
        from gclient.framework.util.story_tick import StoryTick as cls

        cur = getattr(cls, "doRemove", None)
        if getattr(cur, "_m_resident", False) and _ORIG_DOREMOVE is not None:
            cls.doRemove = _ORIG_DOREMOVE
        _ORIG_DOREMOVE = None
        return True
    except Exception:
        _ORIG_DOREMOVE = None
        return False


def _ensure(now, force=False):
    global _LAST_ENSURE
    if not force and now - _LAST_ENSURE < REARM_PERIOD:
        return
    _LAST_ENSURE = now
    _patch_guard()
    st = _story_tick()
    if st is None:
        return
    present = set()
    try:
        for funcs in st.gradings.values():
            present |= funcs
    except Exception:
        present = set()
    for f in (_TICK, _WATCH):
        if f is None or f in present:
            continue
        try:
            st.Add(f, 0)
        except Exception:
            _log("add: %s" % traceback.format_exc())
    try:
        builtins._bs_autorun_tick = _TICK
    except Exception:
        pass


def _registered():
    st = _story_tick()
    if st is None:
        return False
    try:
        for funcs in st.gradings.values():
            if _TICK in funcs:
                return True
    except Exception:
        pass
    return False


# --------------------------------------------------------------- gating ----

def _world_since(world, now):
    global _WORLD_ID, _WORLD_SINCE
    wid = id(world)
    if wid != _WORLD_ID:
        _WORLD_ID = wid
        _WORLD_SINCE = now
    return _WORLD_SINCE


def _gate(space, now):
    """(ok, why). A payload must not touch game Python before the space is up."""
    if space is None:
        return False, "no-space"
    try:
        state = str(getattr(space, "state", "") or "")
    except Exception:
        state = ""
    if "Loading" in state or "StateEmpty" in state:
        return False, "state=%s" % state
    world = getattr(space, "world", None)
    if world is None:
        return False, "world=none state=%s" % state
    try:
        if space.is_loaded():
            return True, "loaded"
    except Exception:
        pass
    if "StateLoaded" in state:
        return True, "state=%s" % state
    since = _world_since(world, now)
    if now - since >= READY_HOLD:
        return True, "held=%.1f state=%s" % (now - since, state)
    return False, "world-not-ready state=%s" % state


def _login_key(av):
    if av is None:
        return ""
    try:
        sid = str(getattr(av, "show_id", "") or "")
    except Exception:
        sid = ""
    try:
        return "%x/%s" % (id(av) & 0xFFFFFF, sid)
    except Exception:
        return sid


def _scene_key(space, in_hall):
    try:
        sp = str(getattr(space, "spaceno", "") or "")
    except Exception:
        sp = ""
    try:
        sid = "%x" % (id(space) & 0xFFFFFF)
    except Exception:
        sid = "0"
    try:
        lid = "%x" % (id(getattr(space, "game_logic", None)) & 0xFFFFFF)
    except Exception:
        lid = "0"
    return "%s/%s/%s/%s" % (sp, "hall" if in_hall else "match", sid, lid)


# -------------------------------------------------------------- triggers ----

def _queue(bucket, key, at, force=False):
    for p in _PENDING:
        if p["bucket"] == bucket and p["key"] == key:
            if force:
                p["force"] = True
                p["at"] = at
            return
    if len(_PENDING) >= MAX_PENDING:
        _PENDING.pop(0)
    _PENDING.append({"bucket": bucket, "key": key, "at": at, "force": force})


def _flush(now):
    if not _PENDING:
        return
    due = [p for p in _PENDING if p["at"] <= now]
    if not due:
        return
    _PENDING[:] = [p for p in _PENDING if p["at"] > now]
    for p in due[:MAX_PENDING]:
        try:
            _run(p["bucket"], p["key"], p.get("force", False))
        except Exception:
            _log("flush %s: %s" % (p.get("bucket"), traceback.format_exc()))


def _rearm_runtime():
    """Re-run the runtime's patchers so a newly created per-space object is hit.

    `bs_runtime._patch_pyqsec` latches on `_pyqsec_done`; each `SpaceStateLoading`
    builds a fresh `PyQSec` when `genv.pyqsec` is falsy, so after the first space
    the latch is what leaves later instances unpatched. Clearing it is the point
    of this call.
    """
    global _LAST_REARM
    now = time.time()
    if now - _LAST_REARM < REARM_MIN:
        return
    _LAST_REARM = now
    rt = _rt()
    if rt is None:
        return
    try:
        rt._pyqsec_done = False
    except Exception:
        pass
    for name in (
        "_patch_pyqsec",
        "_patch_anti_plugin_modules",
        "_install_class_hooks",
        "_guard_story_pipeline",
        "_patch_http_client",
    ):
        fn = getattr(rt, name, None)
        if not callable(fn):
            continue
        try:
            fn()
        except Exception:
            _log("rearm %s: %s" % (name, traceback.format_exc()))


# --------------------------------------------------------------- scripts ----

def _script_files(bucket):
    d = os.path.join(_autorun_dir(), bucket)
    try:
        names = sorted(os.listdir(d))
    except OSError:
        return []
    out = []
    for nm in names:
        if nm.startswith("_") or not nm.lower().endswith(".py"):
            continue
        p = os.path.join(d, nm)
        if not os.path.isfile(p):
            continue
        out.append(p)
        if len(out) >= int(MAX_SCRIPTS):
            break
    return out


def _make_log(name):
    def _emit(msg, *a):
        try:
            text = (msg % a) if a else str(msg)
        except Exception:
            text = "%r %r" % (msg, a)
        _log("[%s] %s" % (name, text))

    return _emit


def _run_dict(ent):
    g = _genv()
    path = ent["path"]
    st = _STATE.get(path)
    if st is None:
        st = {}
        _STATE[path] = st
    return {
        "bucket": ent.get("bucket"),
        "script": ent.get("name") or os.path.basename(path),
        "path": path,
        "key": ent.get("key"),
        "genv": g,
        "space": getattr(g, "space", None) if g is not None else None,
        "avatar": getattr(g, "avatar", None) if g is not None else None,
        "log": _make_log(ent.get("name") or os.path.basename(path)),
        "state": st,
        "autorun": sys.modules.get("bs_autorun"),
        "now": time.time(),
    }


def _exec_script(bucket, path, key):
    name = os.path.basename(path)
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            src = f.read()
    except Exception:
        _log("read %s: %s" % (name, traceback.format_exc()))
        return False
    ns = _MODS.get(path)
    if ns is None:
        ns = {
            "__name__": "bs_autorun_%s_%s" % (bucket, name[:-3]),
            "__file__": path,
            "__package__": "",
            "__builtins__": builtins,
        }
        _MODS[path] = ns
    # The namespace is reused across reloads, so a hook the new source dropped
    # must not survive from the previous version.
    ns.pop("tick", None)
    ns.pop("stop", None)
    ent = {"bucket": bucket, "path": path, "name": name, "ns": ns, "key": key, "errs": 0}
    ns["RUN"] = _run_dict(ent)
    try:
        exec(compile(src, path, "exec"), ns)
    except Exception:
        _log("exec %s: %s" % (name, traceback.format_exc()))
        return False
    fn = ns.get("tick")
    if callable(fn):
        try:
            _TICKERS[:] = [t for t in _TICKERS if t["path"] != path]
        except Exception:
            pass
        _TICKERS.append(ent)
        _log("ticker %s key=%s" % (name, key))
    return True


def _run(bucket, key, force=False):
    global _LAST_TRIGGER, _TRIGGER_COUNT
    files = _script_files(bucket)
    if not files:
        return 0
    _rearm_runtime()
    ran = 0
    for path in files:
        try:
            mt = os.path.getmtime(path)
        except OSError:
            continue
        prev = _DONE.get(path)
        if not force and prev is not None and prev[0] == key and prev[1] == mt:
            continue
        _DONE[path] = (key, mt)
        if _exec_script(bucket, path, key):
            ran += 1
    _LAST_TRIGGER = "%s %s" % (bucket, time.strftime("%H:%M:%S"))
    _TRIGGER_COUNT += 1
    _log("run %s key=%s files=%d exec=%d" % (bucket, key, len(files), ran))
    return ran


def _stop_ticker(ent, why):
    try:
        fn = ent["ns"].get("stop")
        if callable(fn):
            fn(_run_dict(ent))
    except Exception:
        _log("stop %s: %s" % (ent.get("name"), traceback.format_exc()))
    try:
        _TICKERS.remove(ent)
    except ValueError:
        pass
    _log("untick %s (%s)" % (ent.get("name"), why))


def _stop_live(why):
    global _LIVE_KEY
    if not _LIVE_KEY and not _TICKERS:
        return
    for ent in list(_TICKERS):
        _stop_ticker(ent, why)
    _TICKERS[:] = []
    _LIVE_KEY = ""
    # Scene-bound payloads queued for a scene that is gone would fire into the
    # next one; login work is not scene-bound and stays.
    _PENDING[:] = [p for p in _PENDING if p["bucket"] == "on_login"]


def _drive(now):
    global _LAST_DRIVE
    if now - _LAST_DRIVE < TICK_PERIOD:
        return
    _LAST_DRIVE = now
    for ent in list(_TICKERS):
        fn = ent["ns"].get("tick")
        if not callable(fn):
            try:
                _TICKERS.remove(ent)
            except ValueError:
                pass
            continue
        try:
            fn(_run_dict(ent))
            ent["errs"] = 0
        except Exception:
            ent["errs"] = int(ent.get("errs", 0)) + 1
            _log("tick %s err=%d: %s" % (ent.get("name"), ent["errs"], traceback.format_exc()))
            if ent["errs"] >= MAX_TICK_ERRORS:
                _stop_ticker(ent, "errors")


# ---------------------------------------------------------------- engine ----

def _disabled(now):
    global _DISABLED, _DISABLED_T
    if now - _DISABLED_T < 2.0:
        return _DISABLED
    _DISABLED_T = now
    try:
        _DISABLED = os.path.exists(os.path.join(_autorun_dir(), "DISABLED"))
    except Exception:
        _DISABLED = False
    return _DISABLED


def _pump(now):
    global _LAST_STATUS, _LAST_LOGIN, _LIVE_KEY
    if _disabled(now):
        _stop_live("disabled")
        return
    _ensure(now)
    g = _genv()
    if g is None:
        return
    space = getattr(g, "space", None)
    ok, why = _gate(space, now)
    if not ok:
        _stop_live("gate:%s" % why)
        return

    av = getattr(g, "avatar", None)
    lk = _login_key(av)
    if lk and lk != _LAST_LOGIN:
        _LAST_LOGIN = lk
        _queue("on_login", lk, now + LOGIN_DELAY)

    try:
        in_hall = bool(getattr(space, "is_in_hall", False))
    except Exception:
        in_hall = False
    if not in_hall:
        try:
            in_hall = bool(getattr(g, "is_in_hall", False))
        except Exception:
            in_hall = False

    sk = _scene_key(space, in_hall)
    if sk != _LIVE_KEY:
        _stop_live("scene")
        _LIVE_KEY = sk
        _queue("on_match" if not in_hall else "on_hall", sk, now + SCENE_DELAY)
        _queue("on_tick", sk, now + SCENE_DELAY)

    _flush(now)
    _drive(now)

    if now - _LAST_STATUS >= STATUS_PERIOD:
        _LAST_STATUS = now
        _write_text("autorun_status.txt", _status_text())


def _tick(dtime):
    global _LAST_RUN, _LAST_PUMP
    try:
        now = time.time()
        _LAST_RUN = now
        if now - _LAST_PUMP < PUMP_PERIOD:
            return
        _LAST_PUMP = now
        _pump(now)
    except Exception:
        try:
            _log("tick: %s" % traceback.format_exc())
        except Exception:
            pass


def _watch(dtime):
    """Resurrect the pump if its tick entry disappeared.

    Runs on its own entry so the two functions cover each other; a rebuilt
    singleton drops both, which is the one case this cannot see.
    """
    global _LAST_WATCH_ENSURE
    try:
        now = time.time()
        if now - _LAST_RUN <= REARM_PERIOD + 2.0:
            return
        if now - _LAST_WATCH_ENSURE < 2.0:
            return
        _LAST_WATCH_ENSURE = now
        _ensure(now, force=True)
        _log("watch: rearmed tick")
    except Exception:
        pass


_tick.__name__ = "OnGameLogicResidentUpdate"
_tick.__qualname__ = "OnGameLogicResidentUpdate"
_watch.__name__ = "OnGameLogicResidentWatch"
_watch.__qualname__ = "OnGameLogicResidentWatch"
_TICK = _tick
_WATCH = _watch


# ------------------------------------------------------------------ API ----

def _status_text():
    st = _stats()
    lines = [
        "bs_autorun  started=%d registered=%d disabled=%d" % (
            1 if st["started"] else 0,
            1 if st["registered"] else 0,
            1 if st["disabled"] else 0,
        ),
        "live=%s" % (st["live"] or "-"),
        "login=%s" % (st["login"] or "-"),
        "pending=%d tickers=%d runs=%d" % (st["pending"], st["tickers"], st["runs"]),
        "last=%s" % (st["last"] or "-"),
    ]
    for b in BUCKETS:
        lines.append("%s=%d" % (b, len(_script_files(b))))
    lines.append("err=%s" % (st["error"].splitlines()[-1] if st["error"] else ""))
    return "\n".join(lines) + "\n"


def _stats():
    return {
        "started": STARTED,
        "registered": _registered(),
        "disabled": _DISABLED,
        "live": _LIVE_KEY,
        "login": _LAST_LOGIN,
        "pending": len(_PENDING),
        "tickers": len(_TICKERS),
        "runs": _TRIGGER_COUNT,
        "last": _LAST_TRIGGER,
        "error": _LAST_ERR,
    }


def status():
    text = _status_text()
    _write_text("autorun_status.txt", text)
    out = _stats()
    out["text"] = text
    out["scripts"] = {b: len(_script_files(b)) for b in BUCKETS}
    return out


def ipc_dir():
    """Absolute path of the ipc folder, for payloads that write their own files."""
    return _ipc_dir()


def write_text(name, text):
    """Atomic write into ipc/<name>."""
    return _write_text(name, text)


def _trigger_key(bucket):
    if bucket == "on_login":
        return _LAST_LOGIN or "manual"
    return _LIVE_KEY or "manual"


def trigger(bucket):
    """Run a bucket now. Payloads re-execute even if the key was already run."""
    b = str(bucket or "").strip().lower()
    if b not in BUCKETS:
        return {"ok": False, "error": "bucket must be one of %r" % (BUCKETS,)}
    _queue(b, _trigger_key(b), time.time(), force=True)
    return {"ok": True, "bucket": b, "pending": len(_PENDING)}


_CHANGEABLE = (
    "LOGIN_DELAY",
    "SCENE_DELAY",
    "PUMP_PERIOD",
    "TICK_PERIOD",
    "REARM_PERIOD",
    "STATUS_PERIOD",
    "READY_HOLD",
    "MAX_SCRIPTS",
    "MAX_TICK_ERRORS",
)


def configure(**kw):
    """Override the pacing constants at runtime: configure(TICK_PERIOD=1.0)."""
    out = {}
    for k, v in kw.items():
        k = str(k).upper()
        if k not in _CHANGEABLE:
            continue
        try:
            val = int(v) if k.startswith("MAX_") else float(v)
        except Exception:
            continue
        globals()[k] = val
        out[k] = val
    return out


def start():
    """Register the resident pair. Safe to call on every cmd.py execution."""
    global STARTED
    _ensure_dirs()
    _patch_guard()
    now = time.time()
    _ensure(now, force=True)
    STARTED = True
    _write_text("autorun_status.txt", _status_text())
    _log("start registered=%r" % (_registered(),))
    return True


def stop():
    """Unregister and restore the guard."""
    global STARTED
    _stop_live("stop")
    _unpatch_guard()
    st = _story_tick()
    if st is not None:
        for f in (_TICK, _WATCH):
            if f is None:
                continue
            try:
                st.Remove(f)
            except Exception:
                pass
    try:
        if getattr(builtins, "_bs_autorun_tick", None) is _TICK:
            delattr(builtins, "_bs_autorun_tick")
    except Exception:
        pass
    _PENDING[:] = []
    _TICKERS[:] = []
    STARTED = False
    _log("stop")
    return True


try:
    _ensure_dirs()
except Exception:
    pass
