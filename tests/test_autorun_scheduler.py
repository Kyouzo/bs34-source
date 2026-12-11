"""Exercise the resident autorun scheduler without the game.

A fake StoryTick reproduces the pieces that matter: pendings/invalids, the
60-error discard, and the AIMUpdate/EspUpdate trace scan. The scheduler is
loaded from pyexec/bs_autorun.py and driven by ticking the fake, with a
controlled clock and a temporary autorun tree.
"""

import builtins
import importlib.util
import os
import shutil
import sys
import tempfile
import time
import types
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "pyexec" / "bs_autorun.py"
_REAL_TIME = time


class Clock:
    def __init__(self, t=1000.0):
        self.t = t

    def time(self):
        return self.t

    def advance(self, d):
        self.t += d

    strftime = staticmethod(_REAL_TIME.strftime)
    time_ns = staticmethod(_REAL_TIME.time_ns)

class FakeStoryTick:
    """The decompiled StoryTick, minus the engine bind."""

    _inst = None

    def __new__(cls, *a, **k):
        if cls._inst is None:
            obj = object.__new__(cls)
            obj.gradings = {}
            obj.stamps = {}
            obj.pendings = []
            obj.invalids = set()
            obj.errors = {}
            obj.counter = 0
            obj.trace_uploads = []
            cls._inst = obj
        return cls._inst

    def Add(self, func, frames=0):
        if frames >= 60:
            frames = 0
        elif frames:
            frames = int(59.0 / frames)
        self.pendings.append((func, frames))
        self.invalids.discard(func)

    def Remove(self, func):
        self.pendings.append((func,))
        self.invalids.add(func)

    def doAdd(self, func, frames):
        gradings = self.gradings
        if frames not in gradings:
            gradings[frames] = set()
            self.stamps[frames] = 0.0
        gradings[frames].add(func)
        self.errors[func] = 0
        if getattr(builtins.genv, "StoryTickTrace", False):
            return None
        funcs = gradings.get(0)
        if not funcs:
            return None
        for f in funcs:
            if types.FunctionType is type(f) and f.__name__ in ("AIMUpdate", "EspUpdate"):
                self.trace_uploads.append(f.__name__)
                builtins.genv.StoryTickTrace = True
                return None
        return None

    def doRemove(self, func):
        for funcs in self.gradings.values():
            funcs.discard(func)
        self.errors.pop(func, None)
        for frames, funcs in list(self.gradings.items()):
            if not funcs:
                self.gradings.pop(frames, None)

    def onTick(self, _, dtime):
        self.counter += 1
        if self.pendings:
            for args in self.pendings:
                if len(args) == 2:
                    self.doAdd(*args)
                else:
                    self.doRemove(*args)
            self.pendings = []
            self.invalids.clear()
        gradings = self.gradings
        if not gradings:
            return False
        invalids = self.invalids
        errors = self.errors
        stamps = self.stamps
        now = self.counter
        for frames, funcs in list(gradings.items()):
            if frames:
                if now - stamps[frames] <= frames:
                    continue
                stamps[frames] = now
                delta = frames * 0.01666667
            else:
                delta = dtime
            discards = []
            for func in list(funcs):
                try:
                    if invalids and func in invalids:
                        continue
                    func(delta)
                    if errors[func] > 0:
                        errors[func] -= 1
                except Exception:
                    errors[func] += 1
                    if errors[func] >= 60:
                        discards.append(func)
            for func in discards:
                self.doRemove(func)
        return True

    def has(self, func):
        for funcs in self.gradings.values():
            if func in funcs:
                return True
        return False


class Space:
    def __init__(self, spaceno, in_hall, loaded=True):
        self.spaceno = spaceno
        self.is_in_hall = in_hall
        self.world = object()
        self.game_logic = object()
        self.state = "StateLoaded" if loaded else "StateLoading"
        self._loaded = loaded

    def is_loaded(self):
        return self._loaded


class Avatar:
    def __init__(self, name, show_id):
        self.name = name
        self.show_id = show_id
        self.id = show_id
        self.trace_calls = []

    def SALogToServerBsStat(self, tag):
        self.trace_calls.append(tag)

    def SALogToServer(self, kind, **kw):
        self.trace_calls.append((kind, kw))

    def CallServer(self, *a, **kw):
        self.trace_calls.append((a, kw))


class AutorunSchedulerTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="bs_autorun_")
        self.tree = os.path.join(self.tmp, "autorun")
        for bucket in ("on_login", "on_hall", "on_match", "on_tick"):
            os.makedirs(os.path.join(self.tree, bucket), exist_ok=True)
        self.clock = Clock()
        self.st = FakeStoryTick()
        self.rt = types.SimpleNamespace(
            BS_ROOT=self.tmp,
            IPC_DIR=os.path.join(self.tmp, "ipc"),
            _pyqsec_done=True,
        )
        self.patch_calls = []

        def make_patch(name):
            def _fn():
                self.patch_calls.append(name)

            return _fn

        for name in ("_patch_pyqsec", "_patch_anti_plugin_modules", "_install_class_hooks",
                     "_guard_story_pipeline", "_patch_http_client"):
            setattr(self.rt, name, make_patch(name))
        os.makedirs(self.rt.IPC_DIR, exist_ok=True)

        self.genv = types.SimpleNamespace(
            space=None,
            avatar=None,
            is_in_hall=False,
            StoryTickTrace=True,
            player=None,
        )

        modules = {
            "gclient": types.ModuleType("gclient"),
            "gclient.framework": types.ModuleType("gclient.framework"),
            "gclient.framework.util": types.ModuleType("gclient.framework.util"),
            "gclient.framework.util.story_tick": types.ModuleType(
                "gclient.framework.util.story_tick"),
            "bs_runtime": self.rt,
        }
        modules["gclient.framework.util.story_tick"].StoryTick = FakeStoryTick
        self.saved = {k: sys.modules.get(k) for k in modules}
        sys.modules.update(modules)
        self.saved_genv = getattr(builtins, "genv", None)
        builtins.genv = self.genv

        spec = importlib.util.spec_from_file_location("bs_autorun", str(MODULE))
        self.mod = importlib.util.module_from_spec(spec)
        sys.modules["bs_autorun"] = self.mod
        spec.loader.exec_module(self.mod)
        self.mod.time = self.clock
        self.mod._ipc_dir = lambda: self.rt.IPC_DIR
        self.mod._autorun_dir = lambda: self.tree
        self.mod._ensure_dirs()

    def tearDown(self):
        try:
            self.mod.stop()
        except Exception:
            pass
        sys.modules.pop("bs_autorun", None)
        for k, v in self.saved.items():
            if v is None:
                sys.modules.pop(k, None)
            else:
                sys.modules[k] = v
        if self.saved_genv is None:
            try:
                del builtins.genv
            except Exception:
                pass
        else:
            builtins.genv = self.saved_genv
        FakeStoryTick._inst = None
        shutil.rmtree(self.tmp, ignore_errors=True)

    def script(self, bucket, name, body):
        path = os.path.join(self.tree, bucket, name)
        with open(path, "w", encoding="utf-8") as f:
            f.write(body)
        return path

    def tick_for(self, seconds, dt=1.0):
        end = self.clock.t + seconds
        while self.clock.t < end:
            self.clock.advance(dt)
            self.st.onTick(None, dt)

    def out(self, name):
        path = os.path.join(self.rt.IPC_DIR, name)
        if not os.path.exists(path):
            return []
        with open(path, encoding="utf-8") as f:
            return [ln for ln in f.read().splitlines() if ln]

    def test_registers_and_refuses_remove(self):
        self.mod.start()
        self.st.onTick(None, 0.016)
        self.assertTrue(self.st.has(self.mod._TICK))
        self.assertTrue(self.st.has(self.mod._WATCH))
        self.assertEqual(self.st.errors[self.mod._TICK], 0)

        self.st.Remove(self.mod._TICK)
        self.st.onTick(None, 0.016)
        self.st.onTick(None, 0.016)
        self.assertTrue(self.st.has(self.mod._TICK), "Remove() must not unregister the pump")

        component = types.SimpleNamespace(story_tick_funcs=[self.mod._TICK, self.mod._WATCH])
        for f in list(component.story_tick_funcs):
            self.st.Remove(f)
        self.st.onTick(None, 0.016)
        self.st.onTick(None, 0.016)
        self.assertTrue(self.st.has(self.mod._TICK))
        self.assertTrue(self.st.has(self.mod._WATCH))

    def test_login_and_match_fire_once_per_key(self):
        self.script("on_login", "10_login.py", "RUN['state']['n'] = RUN['state'].get('n', 0) + 1\n"
                    "RUN['autorun'].write_text('login.txt', 'n=%d\\n' % RUN['state']['n'])\n")
        self.script("on_match", "10_match.py", "RUN['state']['n'] = RUN['state'].get('n', 0) + 1\n"
                    "p = RUN['autorun'].ipc_dir() + '/match.txt'\n"
                    "with open(p, 'a', encoding='utf-8') as f:\n"
                    "    f.write('n=%d key=%s\\n' % (RUN['state']['n'], RUN['key']))\n")
        self.mod.start()
        self.genv.space = Space(9, False)
        self.genv.avatar = Avatar("tester", 1234)

        self.tick_for(6.0)
        self.assertEqual(len(self.out("login.txt")), 1)
        self.assertEqual(len(self.out("match.txt")), 1)

        self.tick_for(30.0)
        self.assertEqual(len(self.out("login.txt")), 1, "login must not refire on the same avatar")
        self.assertEqual(len(self.out("match.txt")), 1, "a scene must fire once")

        self.genv.space = Space(10, False)
        self.tick_for(4.0)
        self.assertEqual(len(self.out("login.txt")), 1)
        self.assertEqual(len(self.out("match.txt")), 2)

        self.genv.space = Space(11, True)
        self.genv.is_in_hall = True
        self.script("on_hall", "10_hall.py",
                    "RUN['autorun'].write_text('hall.txt', '%s\\n' % RUN['key'])\n")
        self.tick_for(4.0)
        self.assertEqual(len(self.out("hall.txt")), 1)
        self.assertFalse(self.st.trace_uploads)

    def test_gate_holds_payloads_until_loaded(self):
        self.script("on_match", "10_match.py", "RUN['autorun'].write_text('match.txt', 'x\\n')\n")
        self.mod.start()
        self.genv.space = Space(12, False, loaded=False)
        self.genv.avatar = Avatar("tester", 99)
        self.tick_for(20.0)
        self.assertEqual(self.out("match.txt"), [], "no payload while the space is loading")

        self.genv.space.state = "StateLoaded"
        self.genv.space._loaded = True
        self.tick_for(4.0)
        self.assertEqual(len(self.out("match.txt")), 1)

    def test_tick_hook_runs_on_period_and_survives_reset(self):
        self.script("on_tick", "10_beat.py",
                    "def tick(run):\n"
                    "    run['state']['b'] = run['state'].get('b', 0) + 1\n"
                    "    run['autorun'].write_text('beat.txt', 'b=%d\\n' % run['state']['b'])\n")
        self.mod.start()
        self.genv.space = Space(13, False)
        self.genv.avatar = Avatar("tester", 5)
        self.tick_for(20.0)
        beats = int(self.out("beat.txt")[0].split("=")[1])
        self.assertGreaterEqual(beats, 3)

        self.st.Remove(self.mod._TICK)
        self.st.onTick(None, 0.016)
        self.tick_for(12.0)
        after = int(self.out("beat.txt")[0].split("=")[1])
        self.assertGreater(after, beats, "tick hook must keep running after a Remove")

    def test_watch_rearms_lost_pump(self):
        self.mod.start()
        self.st.onTick(None, 0.016)
        self.assertTrue(self.st.has(self.mod._TICK))
        self.st.gradings[0].discard(self.mod._TICK)
        self.assertFalse(self.st.has(self.mod._TICK))
        self.mod._LAST_WATCH_ENSURE = 0.0
        self.tick_for(16.0)
        self.assertTrue(self.st.has(self.mod._TICK), "_watch must re-add the pump")

    def test_rearm_resets_pyqsec_latch(self):
        self.script("on_match", "10_match.py", "pass\n")
        self.mod.start()
        self.genv.space = Space(14, False)
        self.genv.avatar = Avatar("tester", 6)
        self.rt._pyqsec_done = True
        self.tick_for(4.0)
        self.assertFalse(self.rt._pyqsec_done, "_rearm_runtime must clear the latch")
        self.assertIn("_patch_pyqsec", self.patch_calls)

    def test_disabled_switch(self):
        self.script("on_match", "10_match.py", "RUN['autorun'].write_text('match.txt', 'x\\n')\n")
        self.mod.start()
        with open(os.path.join(self.tree, "DISABLED"), "w", encoding="utf-8") as f:
            f.write("1")
        self.mod._DISABLED_T = 0.0
        self.genv.space = Space(15, False)
        self.genv.avatar = Avatar("tester", 7)
        self.tick_for(10.0)
        self.assertEqual(self.out("match.txt"), [])

    def test_stop_unpatches(self):
        self.mod.start()
        self.st.onTick(None, 0.016)
        self.mod.stop()
        self.st.onTick(None, 0.016)
        self.st.onTick(None, 0.016)
        self.assertFalse(self.st.has(self.mod._TICK))
        self.assertFalse(self.st.has(self.mod._WATCH))


if __name__ == "__main__":
    unittest.main()
