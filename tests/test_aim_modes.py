"""Mode/shot/recoil checks using extracted runtime functions, without loading the game."""
import ast
import builtins
import math
from pathlib import Path
import random
import sys
import types
import unittest
from unittest.mock import patch


SOURCE = Path(__file__).resolve().parents[1] / 'pyexec/bs_runtime.py'


def functions(names, namespace):
    nodes = [node for node in ast.parse(SOURCE.read_text('utf-8-sig')).body
             if isinstance(node, ast.FunctionDef) and node.name in names]
    if {node.name for node in nodes} != names:
        raise AssertionError('Missing runtime function')
    exec(compile(ast.Module(body=nodes, type_ignores=[]), str(SOURCE), 'exec'), namespace)
    return namespace


class AimModeTests(unittest.TestCase):
    def setUp(self):
        self.cfg = [0] * 40
        self.cfg[3] = 1 << 13
        self.cfg[7] = 2
        self.cfg[10:13] = [90, .35, 400]
        self.cfg[17] = 1 << 5
        self.player = object()
        self.target = object()
        self.space = object()
        self.native = (0., 0., 1.)
        self.calls = []
        calls, native = self.calls, self.native
        class SpellWorker:
            def __init__(worker, caster):
                worker.caster = caster
            def GetShootDir(self, shoot_pos):
                calls.append(shoot_pos)
                return self.GetRayDirectionFromScreenPoint()
            def GetRayDirectionFromScreenPoint(self):
                return native
            def GetShootStartPos(self, caster_position, shoot_dir):
                calls.append(('start', caster_position, shoot_dir))
                return ('start', caster_position, shoot_dir)
        self.cls = SpellWorker
        self.original = SpellWorker.GetShootDir
        module = types.SimpleNamespace(SpellWorker=SpellWorker)
        self.module_patch = patch.dict(sys.modules, {
            'gclient.gameplay.logic_base.spell.spell_core.gun_spell': module,
            'MType': types.SimpleNamespace(Vector3=lambda *v: tuple(v)),
        })
        self.module_patch.start(); self.addCleanup(self.module_patch.stop)
        self.camera = types.SimpleNamespace(GetOrigin=lambda: (0, 0, 0))
        self.genv = types.SimpleNamespace(player=self.player, space=self.space, is_in_hall=False)
        self.turns, self.humanized, self.prediction_modes = [], [], []
        self.ns = functions({'_query_corrected_ray', '_query_silent_aim_v2',
                             '_sync_ray_start_hook', '_sync_ray_interceptor',
                             '_update_cam_trajectory', '_cfg_u32',
                             '_silent_v1_active', '_silent_v2_active',
                             '_mode_fov_override', '_effective_fov', '_mode_visibility',
                             '_bones_for_mode', '_priority_mode', '_priority_hp',
                             '_effective_hit_chance', '_hit_chance_passes'}, {
            'sys': sys, 'math': math, 'random': random,
            'time': types.SimpleNamespace(time=lambda: 10.), 'genv': self.genv,
            'F_TRACK_VIEW': 1 << 13, 'F_MENU_OPEN': 1, 'OPT_RAY_REDIRECT': 1 << 5,
            'OPT_SILENT_AIM_V2': 1 << 6, 'IDX_TRACK_KEY': 7, 'IDX_TRACK_FOV': 10, 'IDX_TRACK_SMOOTH': 11,
            'IDX_TRACK_MAX_DIST': 12, 'IDX_TRACK_JOINT': 15,
            'IDX_PAD1': 38, 'IDX_PAD2': 39, 'F_TRACK_OCCLUSION': 1 << 14,
            '_flag': lambda cfg, bit: bool(cfg[3] & bit), '_options': lambda cfg: cfg[17],
            '_read_cfg': lambda: self.cfg, '_alive': lambda e: e is self.target,
            '_get_cam': lambda: self.camera, '_get_placer': lambda: types.SimpleNamespace(TurnView=lambda *a: None),
            '_cam_dir': lambda c: (0, 0, 1), '_vec': lambda v: tuple(v),
            '_sub': lambda a, b: tuple(x-y for x, y in zip(a, b)),
            '_len': lambda v: math.sqrt(sum(x*x for x in v)),
            '_norm': lambda v: tuple(x/(math.sqrt(sum(y*y for y in v)) or 1) for x in v),
            '_dot': lambda a, b: sum(x*y for x, y in zip(a, b)),
            '_ray_hook': None, '_ray_start_hook': None, '_ray_target': None,
            '_sa2_cache': {'time': 0.0, 'target': None, 'origin': None},
            '_track_busy': True,
            '_track_prev': False, '_track_latched': False, '_path': None,
            '_track_hold_until': 0, '_track_diag_t': 10., '_track_fallback_n': 0,
            '_track_eid': None, '_track_eid_t': 0.,
            '_get_track_mode_toggle': lambda cfg: False, '_poll_input_keystate': lambda key: True,
            '_pick': lambda *a: (self.target, (10, 0, 100), (10, 0, 100), 100, 1),
            '_pick_eid': lambda *a: None,
            '_filter_view_direction': lambda *a: self.humanized.append(a) or a[2],
            '_apply_view_transform': lambda *a: self.turns.append(a),
            '_sys_log': lambda *a: None,
            '_key_diag': lambda key: '',
        })
        def prediction(e, p, o, cfg, dt, cur, tracking=True):
            self.prediction_modes.append(tracking)
            return p
        self.ns['_estimate_lead_position'] = prediction

    def frame(self, menu=False):
        self.ns['_update_cam_trajectory'](self.cfg, [1], self.camera, (0, 0, 0), menu, 1/60)

    def hook(self):
        self.ns['_sync_ray_interceptor'](self.cfg, True)

    def test_silent_changes_only_shot_direction_and_preserves_native_call(self):
        self.hook(); self.frame()
        result = self.cls(self.player).GetShootDir((500, 300))
        self.assertGreater(result[0], 0)
        self.assertAlmostEqual(sum(x*x for x in result), 1.)
        self.assertEqual(self.calls, [(500, 300)])
        self.assertFalse(self.turns); self.assertFalse(self.humanized)
        self.assertEqual(self.prediction_modes, [False])

    def test_aimbot_uses_motion_path_and_removes_silent_hook(self):
        self.hook(); self.cfg[17] = 0; self.hook(); self.frame()
        self.assertIs(self.cls.GetShootDir, self.original)
        self.assertIsNone(self.ns['_ray_target'])
        self.assertEqual(len(self.turns), 1); self.assertEqual(len(self.humanized), 1)
        self.assertEqual(self.prediction_modes, [True])

    def test_silent_rejects_remote_caster_menu_and_missing_activation(self):
        self.hook(); self.frame()
        self.assertEqual(self.cls(object()).GetShootDir((0, 0)), self.native)
        for menu in (True, False):
            self.frame(menu)
            if not menu:
                self.ns['_track_busy'] = False
            self.assertEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)

    def test_silent_rejects_stale_target_space_dead_target_and_out_of_fov(self):
        self.hook(); self.frame()
        valid = self.ns['_ray_target']
        cases = [(self.target, (10, 0, 100), 9., self.space),
                 (self.target, (10, 0, 100), 10., object()),
                 (object(), (10, 0, 100), 10., self.space),
                 (self.target, (100, 0, 0), 10., self.space),
                 (self.target, (0, 0, 500), 10., self.space)]
        for cached in cases:
            self.ns['_ray_target'] = cached
            self.assertEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
        self.ns['_ray_target'] = valid

    def test_mode_or_enable_flag_change_falls_back_before_next_tick(self):
        self.hook(); self.frame()
        for index in (3, 17):
            saved, self.cfg[index] = self.cfg[index], 0
            self.assertEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
            self.cfg[index] = saved

    def test_hook_is_idempotent_and_restored_in_hall(self):
        self.hook(); wrapper = self.cls.GetShootDir; self.hook()
        self.assertIs(self.cls.GetShootDir, wrapper)
        self.ns['_sync_ray_interceptor'](self.cfg, False)
        self.assertIs(self.cls.GetShootDir, self.original)

    def test_silent_does_not_require_camera_turn_interface(self):
        self.ns['_get_placer'] = lambda: None
        self.hook(); self.frame()
        self.assertGreater(self.cls(self.player).GetShootDir((0, 0))[0], 0)

    def test_silent_v2_bypasses_camera_tracking_like_v1(self):
        self.cfg[17] = 1 << 6
        self.frame()
        self.assertFalse(self.turns)
        self.assertFalse(self.humanized)
        self.assertEqual(self.prediction_modes, [False])

    def test_silent_v1_hitchance_and_fov_override_in_shot(self):
        self.hook(); self.frame()
        self.assertNotEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
        self.cfg[39] = 25 << 1
        with patch('random.random', return_value=0.9):
            self.assertEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
        with patch('random.random', return_value=0.1):
            self.assertNotEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
        self.cfg[39] = 0
        self.cfg[38] = 64 << 3  # 16 deg override, target is ~5.7 deg off axis
        self.assertNotEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
        self.cfg[38] = 8 << 3  # 2 deg override rejects it
        self.assertEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)
        self.cfg[38] = 16 << 11  # 4 deg v2 byte does not leak into v1
        self.cfg[10] = 16.0  # shared fallback accepts ~5.7 deg
        self.assertNotEqual(self.cls(self.player).GetShootDir((0, 0)), self.native)


class SilentAimV2Tests(unittest.TestCase):
    def setUp(self):
        self.now = 10.0
        self.cfg = [0] * 40
        self.cfg[3] = 1 << 13
        self.cfg[10] = 8.0
        self.cfg[17] = 1 << 6
        self.player = object()
        self.local_av = types.SimpleNamespace(id=1)
        self.space = object()
        self.native = (0., 0., 1.)
        self.calls = []
        self.alive = {id(self.local_av)}
        self.ents = []
        self.joints = {}
        self.screen = {}
        self.camera = types.SimpleNamespace(GetOrigin=lambda: (0, 0, 0), FieldOfView=60.0)
        self.genv = types.SimpleNamespace(player=self.player, space=self.space, is_in_hall=False)
        case = self

        class SpellWorker:
            def __init__(worker, caster):
                worker.caster = caster
            def GetShootDir(self, shoot_pos):
                case.calls.append(('dir', tuple(shoot_pos)))
                return self.GetRayDirectionFromScreenPoint()
            def GetRayDirectionFromScreenPoint(self):
                return case.native
            def GetShootStartPos(self, caster_position, shoot_dir):
                case.calls.append(('start', caster_position, shoot_dir))
                return ('native_start', caster_position, shoot_dir)

        self.cls = SpellWorker
        self.original_dir = SpellWorker.GetShootDir
        self.original_start = SpellWorker.GetShootStartPos
        module = types.SimpleNamespace(SpellWorker=SpellWorker)
        self.module_patch = patch.dict(sys.modules, {
            'gclient.gameplay.logic_base.spell.spell_core.gun_spell': module,
            'MType': types.SimpleNamespace(Vector3=lambda *v: tuple(v)),
        })
        self.module_patch.start()
        self.addCleanup(self.module_patch.stop)
        self.gui = types.SimpleNamespace(cocos_screen_size=(1920, 1080))
        self.ns = {
            'sys': sys, 'math': math, 'builtins': builtins, 'random': random,
            'time': types.SimpleNamespace(time=lambda: self.now),
            'genv': self.genv, 'gui': self.gui, 'MUI': None,
            'F_TRACK_VIEW': 1 << 13, 'F_MENU_OPEN': 1, 'F_TRACK_OCCLUSION': 1 << 14,
            'OPT_RAY_REDIRECT': 1 << 5, 'OPT_SILENT_AIM_V2': 1 << 6,
            'IDX_TRACK_FOV': 10, 'IDX_TRACK_MAX_DIST': 12,
            'IDX_PAD1': 38, 'IDX_PAD2': 39,
            '_flag': lambda cfg, bit: bool(cfg[3] & bit),
            '_options': lambda cfg: cfg[17],
            '_read_cfg': lambda: self.cfg,
            '_alive': lambda e: id(e) in self.alive,
            '_get_cam': lambda: self.camera,
            '_cam_dir': lambda cam: (0, 0, 1),
            '_vec': lambda v: None if v is None else (tuple(v) if not hasattr(v, 'x') else (v.x, v.y, v.z)),
            '_sub': lambda a, b: tuple(x - y for x, y in zip(a, b)),
            '_len': lambda v: math.sqrt(sum(x * x for x in v)),
            '_norm': lambda v: tuple(x / (math.sqrt(sum(y * y for y in v)) or 1.0) for x in v),
            '_dot': lambda a, b: sum(x * y for x, y in zip(a, b)),
            '_collect_combat_entities': lambda space: self.ents,
            '_faction_cached': lambda e, local_av, local_team, team, is_bot, is_monster, local_key: getattr(e, 'enemy', True),
            '_sample_joint_transform': lambda e, which: self.joints.get((id(e), int(which))),
            '_matrix_world_to_screen': lambda v: self.screen.get(tuple(v)),
            '_normalize_team_id': lambda t: t,
            '_local': lambda: (self.local_av, None, None, None),
            '_ray_hook': None, '_ray_start_hook': None, '_ray_target': None,
            '_sa2_cache': {'time': 0.0, 'target': None, 'origin': None},
            '_line_of_sight_query': lambda e, bone, dist, max_dist: self.los_calls.append(id(e)) or self.los_ok,
        }
        self.los_calls = []
        self.los_ok = True
        functions({'_sa2_camera_origin', '_sa2_screen_size', '_sa2_screen_radius',
                   '_sa2_find_target', '_query_silent_aim_v2', '_query_corrected_ray',
                   '_sync_ray_start_hook', '_sync_ray_interceptor',
                   '_cfg_u32', '_silent_v1_active', '_silent_v2_active',
                   '_mode_fov_override', '_effective_fov', '_mode_visibility',
                   '_bones_for_mode', '_priority_mode', '_priority_hp',
                   '_effective_hit_chance', '_hit_chance_passes'}, self.ns)

    def enemy(self, eid, team=2, enemy=True, alive=True, meta_alive=None):
        e = types.SimpleNamespace(id=eid, enemy=enemy)
        if alive:
            self.alive.add(id(e))
        is_alive = alive if meta_alive is None else meta_alive
        self.ents.append((e, (True, False, False, False, is_alive, False, team)))
        return e

    def place(self, e, point, screen=None, which=0):
        self.joints[(id(e), which)] = point
        if screen is not None:
            self.screen[tuple(point)] = screen

    def hook(self, in_match=True):
        self.ns['_sync_ray_interceptor'](self.cfg, in_match)

    def shoot(self, caster=None):
        worker = self.cls(self.player if caster is None else caster)
        return worker.GetShootDir((500, 300))

    def assertVector(self, result, expected):
        for got, want in zip(result, expected):
            self.assertAlmostEqual(got, want, places=6)

    def test_hooks_both_methods_and_redirects_to_centered_enemy(self):
        near = self.enemy(2)
        far = self.enemy(3)
        self.place(near, (10, 0, 100), (0.51, 0.50))
        self.place(far, (50, 30, 100), (0.70, 0.60))
        self.hook()
        start = self.cls(self.player).GetShootStartPos((1, 2, 3), (0, 0, 1))
        self.assertEqual(start, ('native_start', (1, 2, 3), (0, 0, 1)))
        self.assertEqual(self.calls[-1], ('start', (1, 2, 3), (0, 0, 1)))
        result = self.shoot()
        self.assertEqual(self.calls[-1], ('dir', (500, 300)))
        self.assertVector(result, (10 / math.sqrt(10100), 0.0, 100 / math.sqrt(10100)))
        self.assertIsNot(self.cls.GetShootDir, self.original_dir)
        self.assertIsNot(self.cls.GetShootStartPos, self.original_start)

    def test_uses_spine_when_head_missing_and_prefers_head_when_present(self):
        only_spine = self.enemy(2)
        self.place(only_spine, (0, 30, 100), (0.50, 0.50), which=2)
        self.hook()
        result = self.shoot()
        self.assertAlmostEqual(result[0], 0.0)
        self.assertAlmostEqual(result[1], 30 / math.sqrt(10900), places=6)
        self.assertGreater(result[1], 0.25)

        self.ents.clear(); self.joints.clear(); self.screen.clear(); self.alive.clear()
        self.alive.add(id(self.local_av))
        both = self.enemy(4)
        self.place(both, (20, 0, 100), (0.52, 0.50), which=0)
        self.place(both, (0, 0, 100), (0.49, 0.50), which=2)
        self.now += 0.1
        result = self.shoot()
        self.assertAlmostEqual(result[1], 0.0)
        self.assertGreater(result[0], 0.1)

    def test_filters_friendly_dead_local_and_behind_camera(self):
        self.joints[(id(self.local_av), 0)] = (0, 0, 100)
        self.screen[(0, 0, 100)] = (0.50, 0.50)
        self.ents.append((self.local_av, (True, False, False, False, True, False, 1)))
        friendly = self.enemy(2, enemy=False)
        self.place(friendly, (0, 2, 100), (0.50, 0.50))
        dead = self.enemy(3, alive=False, meta_alive=False)
        self.place(dead, (0, 4, 100), (0.50, 0.50))
        behind = self.enemy(4)
        self.place(behind, (0, 6, -100), (0.50, 0.50))
        valid = self.enemy(5)
        self.place(valid, (0, 6, 100), (0.50, 0.50))
        self.hook()
        result = self.shoot()
        self.assertAlmostEqual(result[0], 0.0)
        self.assertAlmostEqual(result[1], 6 / math.sqrt(10036))
        self.assertAlmostEqual(result[2], 100 / math.sqrt(10036))

    def test_screen_radius_uses_aim_fov_and_camera_fov(self):
        target = self.enemy(2)
        self.place(target, (10, 0, 100), (0.5 + 100 / 1920, 0.50))
        radius = self.ns['_sa2_screen_radius'](self.cfg, 1080)
        self.assertAlmostEqual(radius, math.tan(math.radians(4)) * 540 / math.tan(math.radians(30)), places=6)
        self.hook()
        self.assertEqual(self.shoot(), self.native)
        self.cfg[10] = 20.0
        self.now += 0.1
        self.assertNotEqual(self.shoot(), self.native)

    def test_target_cache_is_30_ms(self):
        first = self.enemy(2)
        second = self.enemy(3)
        self.place(first, (0, 0, 100), (0.50, 0.50))
        self.place(second, (10, 0, 100), (0.52, 0.50))
        self.hook()
        r1 = self.shoot()
        self.assertAlmostEqual(r1[0], 0.0)
        # Swap the visuals inside the cache window; cached first target stays.
        self.screen.clear()
        self.screen[(0, 0, 100)] = (-100.0, 0.5)
        self.screen[(10, 0, 100)] = (0.50, 0.50)
        self.now += 0.02
        self.assertVector(self.shoot(), r1)
        self.now += 0.04
        r2 = self.shoot()
        self.assertGreater(r2[0], 0.09)
        self.assertAlmostEqual(r2[2], 100 / math.sqrt(10100), places=3)

    def test_per_shot_gates_reject_remote_menu_hall_and_disabled_state(self):
        target = self.enemy(2)
        self.place(target, (10, 0, 100), (0.50, 0.50))
        self.hook()
        self.assertEqual(self.shoot(caster=object()), self.native)
        self.cfg[3] |= 1  # F_MENU_OPEN
        self.assertEqual(self.shoot(), self.native)
        self.cfg[3] &= ~1
        self.genv.is_in_hall = True
        self.assertEqual(self.shoot(), self.native)
        self.genv.is_in_hall = False
        self.cfg[17] = 1 << 5
        self.assertEqual(self.shoot(), self.native)
        self.cfg[17] = 1 << 6
        self.cfg[3] &= ~(1 << 13)
        self.assertEqual(self.shoot(), self.native)
        self.cfg[3] |= 1 << 13
        self.assertNotEqual(self.shoot(), self.native)

    def test_v2_overrides_v1_and_restores_both_hooks(self):
        target = self.enemy(2)
        self.place(target, (10, 0, 100), (0.50, 0.50))
        self.cfg[17] = (1 << 5) | (1 << 6)
        self.hook()
        self.assertEqual(self.ns['_ray_hook'][3], 'v2')
        self.assertIsNot(self.cls.GetShootStartPos, self.original_start)
        self.assertNotEqual(self.shoot(), self.native)

        # v1 only: take over the dir hook and remove the v2 start hook.
        self.cfg[17] = 1 << 5
        self.hook()
        self.assertEqual(self.ns['_ray_hook'][3], 'v1')
        self.assertIs(self.cls.GetShootStartPos, self.original_start)
        self.assertIsNone(self.ns['_ray_start_hook'])

        # back to v2 re-hooks both; disabling restores originals.
        self.cfg[17] = 1 << 6
        self.hook()
        self.assertEqual(self.ns['_ray_hook'][3], 'v2')
        self.assertIsNot(self.cls.GetShootStartPos, self.original_start)
        self.hook(in_match=False)
        self.assertIs(self.cls.GetShootDir, self.original_dir)
        self.assertIs(self.cls.GetShootStartPos, self.original_start)
        self.assertIsNone(self.ns['_ray_hook'])
        self.assertIsNone(self.ns['_ray_start_hook'])

    def fresh_shoot(self):
        self.now += 1.0
        return self.shoot()

    def test_per_mode_v2_vischeck_legacy_and_override(self):
        target = self.enemy(2)
        self.place(target, (10, 0, 100), (0.51, 0.50))
        self.cfg[3] |= 1 << 14  # shared occlusion flag must not affect v2 legacy
        self.los_ok = False
        self.hook()
        self.assertNotEqual(self.fresh_shoot(), self.native)
        self.assertEqual(self.los_calls, [])

        self.cfg[17] = (1 << 6) | (2 << 18)  # explicit on
        self.hook()
        self.assertEqual(self.fresh_shoot(), self.native)
        self.assertTrue(self.los_calls)
        self.los_ok = True
        self.assertNotEqual(self.fresh_shoot(), self.native)

        self.los_ok = False
        self.cfg[17] = (1 << 6) | (1 << 18)  # explicit off
        self.hook()
        self.assertNotEqual(self.fresh_shoot(), self.native)
        self.assertEqual(len(self.los_calls), 2)

    def test_per_mode_v2_fov_override_and_hitchance(self):
        target = self.enemy(2)
        self.place(target, (10, 0, 100), (0.5 + 100 / 1920, 0.50))
        self.hook()
        self.assertEqual(self.fresh_shoot(), self.native)
        self.cfg[38] |= 80 << 11  # 20 deg override
        self.assertEqual(self.ns['_effective_fov'](self.cfg, 2), 20.0)
        self.assertNotEqual(self.fresh_shoot(), self.native)

        centered = self.enemy(3)
        self.place(centered, (5, 0, 100), (0.50, 0.50))
        self.ents[:] = [x for x in self.ents if x[0] is not target]
        self.cfg[38] = (80 << 11) | (10 << 3)  # v1 byte must not leak into v2
        self.cfg[39] = 25 << 9  # v2 25 percent
        self.hook()
        with patch('random.random', return_value=0.9):
            self.assertEqual(self.fresh_shoot(), self.native)
        with patch('random.random', return_value=0.1):
            self.assertNotEqual(self.fresh_shoot(), self.native)
        self.cfg[39] = 1 << 1  # v1 hitchance only -> v2 stays at 100
        with patch('random.random', return_value=0.999):
            self.assertNotEqual(self.fresh_shoot(), self.native)

    def test_per_mode_v2_bone_modes_and_random(self):
        both = self.enemy(2)
        self.place(both, (0, 0, 100), (0.50, 0.50), which=0)
        self.place(both, (0, 20, 100), (0.50, 0.50), which=1)
        self.place(both, (0, 40, 100), (0.50, 0.50), which=2)
        self.cfg[17] = (1 << 6) | (2 << 23)  # neck
        self.hook()
        result = self.fresh_shoot()
        self.assertAlmostEqual(result[1], 20 / math.sqrt(10400), places=6)

        self.cfg[17] = (1 << 6) | (3 << 23)  # body
        self.hook()
        result = self.fresh_shoot()
        self.assertAlmostEqual(result[1], 40 / math.sqrt(11600), places=6)

        self.cfg[17] = (1 << 6) | (5 << 23)  # random
        self.hook()
        with patch('random.shuffle', lambda xs: xs.reverse()):
            result = self.fresh_shoot()
        self.assertAlmostEqual(result[1], 40 / math.sqrt(11600), places=6)
        with patch('random.shuffle', lambda xs: None):
            result = self.fresh_shoot()
        self.assertAlmostEqual(result[1], 0.0, places=6)

        # Explicit head does not fall back to spine; body order uses first valid.
        headless = self.enemy(4)
        self.place(headless, (0, 30, 100), (0.50, 0.50), which=2)
        self.ents[:] = [x for x in self.ents if x[0] is not both]
        self.cfg[17] = (1 << 6) | (1 << 23)  # head only
        self.hook()
        self.assertEqual(self.fresh_shoot(), self.native)
        self.cfg[17] = (1 << 6) | (4 << 23)  # multipoint
        self.hook()
        result = self.fresh_shoot()
        self.assertAlmostEqual(result[1], 30 / math.sqrt(10900), places=6)

    def test_per_mode_v2_priority_modes(self):
        near = self.enemy(2)
        center = self.enemy(3)
        self.place(near, (0, 20, 100), (0.52, 0.50))
        self.place(center, (2, 0, 200), (0.50, 0.50))
        center_dir = (2 / math.sqrt(40004), 0.0, 200 / math.sqrt(40004))
        self.cfg[10] = 20.0  # wide enough for both screen points
        self.hook()
        self.assertVector(self.fresh_shoot(), center_dir)

        self.cfg[17] = (1 << 6) | (1 << 29)  # distance
        self.hook()
        self.assertAlmostEqual(self.fresh_shoot()[1], 20 / math.sqrt(10400), places=6)

        self.cfg[17] = (1 << 6) | (2 << 29)  # fov / center
        self.hook()
        self.assertVector(self.fresh_shoot(), center_dir)

        near.hp = 10
        center.hp = 90
        self.cfg[17] = (1 << 6) | (3 << 29)  # health
        self.hook()
        self.assertAlmostEqual(self.fresh_shoot()[1], 20 / math.sqrt(10400), places=6)
        near.hp = 100
        center.hp = 20
        self.assertVector(self.fresh_shoot(), center_dir)
        del near.hp
        del center.hp
        self.assertAlmostEqual(self.fresh_shoot()[1], 20 / math.sqrt(10400), places=6)

        self.cfg[17] = (1 << 6) | (4 << 29)  # random
        self.hook()
        with patch('random.random', side_effect=[0.9, 0.1]):
            self.assertVector(self.fresh_shoot(), center_dir)
        with patch('random.random', side_effect=[0.1, 0.9]):
            self.assertAlmostEqual(self.fresh_shoot()[1], 20 / math.sqrt(10400), places=6)

    def test_per_mode_v2_ignores_v1_bits_and_vice_versa(self):
        v1_v2 = (2 << 16) | (3 << 18) | (2 << 20) | (3 << 23) | (1 << 26) | (2 << 29)
        self.cfg[17] = (1 << 5) | (1 << 6) | v1_v2
        self.cfg[38] = (60 << 3) | (50 << 11)
        self.cfg[39] = (25 << 1) | (35 << 9)

        # v2 active: it reads its own bits; v1 helpers idle while v2 overrides.
        self.assertEqual(self.ns['_mode_visibility'](self.cfg, 2), False)
        self.assertEqual(self.ns['_bones_for_mode'](self.cfg, 2), (2,))
        self.assertEqual(self.ns['_priority_mode'](self.cfg, 2), 2)
        self.assertEqual(self.ns['_mode_fov_override'](self.cfg, 2), 12.5)
        self.assertEqual(self.ns['_effective_hit_chance'](self.cfg, 2), 35.0)
        self.assertIsNone(self.ns['_mode_fov_override'](self.cfg, 1))
        self.assertIsNone(self.ns['_bones_for_mode'](self.cfg, 1))
        self.assertEqual(self.ns['_priority_mode'](self.cfg, 1), 0)
        self.assertEqual(self.ns['_effective_hit_chance'](self.cfg, 1), 100.0)

        # v2 off: v1 reads its own bits; v2 helpers idle and ignore v1 bits.
        self.cfg[17] = (1 << 5) | v1_v2
        self.assertTrue(self.ns['_mode_visibility'](self.cfg, 1))
        self.assertEqual(self.ns['_bones_for_mode'](self.cfg, 1), (1,))
        self.assertEqual(self.ns['_priority_mode'](self.cfg, 1), 1)
        self.assertEqual(self.ns['_mode_fov_override'](self.cfg, 1), 15.0)
        self.assertEqual(self.ns['_effective_hit_chance'](self.cfg, 1), 25.0)
        self.assertEqual(self.ns['_mode_visibility'](self.cfg, 2), False)
        self.assertIsNone(self.ns['_bones_for_mode'](self.cfg, 2))
        self.assertEqual(self.ns['_priority_mode'](self.cfg, 2), 0)
        self.assertIsNone(self.ns['_mode_fov_override'](self.cfg, 2))
        self.assertEqual(self.ns['_effective_hit_chance'](self.cfg, 2), 100.0)

    def test_restore_preserves_external_replacements(self):
        self.hook()
        external_dir = lambda self, pos: ('external', pos)
        external_start = lambda self, pos, direction: ('external_start', pos, direction)
        self.cls.GetShootDir = external_dir
        self.cls.GetShootStartPos = external_start
        self.hook(in_match=False)
        self.assertIs(self.cls.GetShootDir, external_dir)
        self.assertIs(self.cls.GetShootStartPos, external_start)

    def test_camera_origin_sources_and_space_instance_fallback(self):
        vec = types.SimpleNamespace(x=3.0, y=4.0, z=5.0)
        ec = types.SimpleNamespace(node=types.SimpleNamespace(getWorldPosition=lambda: vec))
        self.assertEqual(self.ns['_sa2_camera_origin'](
            types.SimpleNamespace(camera=types.SimpleNamespace(engine_camera=ec))), (3.0, 4.0, 5.0))
        ec2 = types.SimpleNamespace(getPosition3D=lambda: vec)
        self.assertEqual(self.ns['_sa2_camera_origin'](
            types.SimpleNamespace(camera=types.SimpleNamespace(engine_camera=ec2))), (3.0, 4.0, 5.0))
        ec3 = types.SimpleNamespace(WorldPosition=vec)
        self.assertEqual(self.ns['_sa2_camera_origin'](
            types.SimpleNamespace(camera=types.SimpleNamespace(engine_camera=ec3))), (3.0, 4.0, 5.0))
        bp = types.SimpleNamespace(x=100.0, y=200.0, z=300.0)
        self.assertEqual(self.ns['_sa2_camera_origin'](
            types.SimpleNamespace(camera=types.SimpleNamespace(engine_camera=object(), placer=types.SimpleNamespace(BasePosition=bp)))), (100.0, 201.6, 300.0))
        self.assertEqual(self.ns['_sa2_camera_origin'](
            types.SimpleNamespace(camera=types.SimpleNamespace(engine_camera=object(), placer=types.SimpleNamespace(placer=types.SimpleNamespace(BasePosition=bp))))), (100.0, 201.6, 300.0))
        self.assertEqual(self.ns['_sa2_camera_origin'](object()), (0.0, 0.0, 0.0))

        # Space._instance fallback when genv.space is unavailable.
        self.genv.space = None
        self.ns['Space'] = types.SimpleNamespace(_instance=self.space)
        target = self.enemy(2)
        self.place(target, (10, 0, 100), (0.50, 0.50))
        self.hook()
        self.assertNotEqual(self.shoot(), self.native)


class PerModeSilentAimTests(unittest.TestCase):
    def setUp(self):
        self.cfg = [0] * 40
        self.cfg[3] = 0
        self.cfg[10] = 90.0
        self.cfg[17] = 1 << 5
        self.los_calls = []
        self.los_ok = True
        self.ns = {
            'math': math, 'random': random,
            'IDX_TRACK_FOV': 10, 'IDX_PAD1': 38, 'IDX_PAD2': 39,
            'OPT_TRACK_IGNORE_DOWNED': 1 << 1, 'OPT_TRACK_JOINTS_SET': 1 << 2,
            'OPT_RAY_REDIRECT': 1 << 5, 'OPT_SILENT_AIM_V2': 1 << 6,
            'OPT_TRACK_HEAD': 1 << 8, 'OPT_TRACK_NECK': 1 << 9, 'OPT_TRACK_BODY': 1 << 10,
            'F_TRACK_MULTIPOINT': 1 << 24, 'F_TRACK_OCCLUSION': 1 << 14,
            'F_TRACK_FACTION': 1 << 15,
            '_flag': lambda cfg, bit: bool(cfg[3] & bit),
            '_options': lambda cfg: cfg[17],
            '_alive': lambda e: getattr(e, 'alive', True),
            '_is_dying': lambda e: getattr(e, 'dying', False),
            '_sample_joint_transform': lambda e, which: e.joints.get(int(which)),
            '_vec': lambda v: None if v is None else (float(v[0]), float(v[1]), float(v[2])),
            '_sub': lambda a, b: tuple(x - y for x, y in zip(a, b)),
            '_len': lambda v: math.sqrt(sum(x * x for x in v)),
            '_norm': lambda v: tuple(x / (math.sqrt(sum(y * y for y in v)) or 1.0) for x in v),
            '_dot': lambda a, b: sum(x * y for x, y in zip(a, b)),
            '_line_of_sight_query': lambda e, bone, dist, max_dist: self.los_calls.append(id(e)) or self.los_ok,
        }
        functions({'_pick', '_pick_eid', '_target_joint_indices', '_cfg_u32',
                   '_silent_v1_active', '_silent_v2_active', '_mode_fov_override',
                   '_effective_fov', '_mode_visibility', '_bones_for_mode',
                   '_priority_mode', '_priority_hp', '_effective_hit_chance'}, self.ns)

    def target(self, eid, joints, hp=None, alive=True, dying=False):
        e = types.SimpleNamespace(id=eid, joints=dict(joints), alive=alive, dying=dying)
        if hp is not None:
            e.hp = hp
        return e

    def item(self, e, eid, dist=100.0, ht=None, is_team=False, is_dying=False):
        return [dist, e, eid, ht, 0, 0, 0, 0, 0, 0, 0, is_team, is_dying]

    def pick(self, items, fov=None, max_dist=400.0, bone=0, check_visible=False,
             force_head=False, preferred_eid=None, check_team=False):
        if fov is None:
            fov = self.ns['_effective_fov'](self.cfg, 1)
        return self.ns['_pick'](items, (0., 0., 0.), (0., 0., 1.), fov, max_dist,
                                self.cfg, bone, check_team, check_visible,
                                force_head, preferred_eid)

    def test_v1_vischeck_legacy_and_override(self):
        e = self.target(2, {0: (0, 0, 100)})
        items = [self.item(e, 2)]
        # Legacy: shared occlusion flag decides; off skips LOS entirely.
        self.assertEqual(self.pick(items, check_visible=True)[0], e)
        self.assertEqual(self.los_calls, [])
        self.cfg[3] |= 1 << 14
        self.los_ok = False
        self.assertIsNone(self.pick(items, check_visible=True))
        self.assertEqual(self.los_calls, [id(e)])
        self.los_ok = True
        self.assertEqual(self.pick(items, check_visible=True)[0], e)

        # Explicit on overrides the shared flag being off.
        self.cfg[3] &= ~(1 << 14)
        self.cfg[17] = (1 << 5) | (2 << 16)
        self.los_ok = False
        self.assertIsNone(self.pick(items, check_visible=True))
        self.los_calls.clear()
        self.los_ok = True
        self.assertEqual(self.pick(items, check_visible=True)[0], e)

        # Explicit off overrides the shared flag being on.
        self.cfg[3] |= 1 << 14
        self.cfg[17] = (1 << 5) | (1 << 16)
        self.los_calls.clear()
        self.los_ok = False
        self.assertEqual(self.pick(items, check_visible=True)[0], e)
        self.assertEqual(self.los_calls, [])

        # Code 3 behaves as legacy (shared flag on -> LOS queried).
        self.cfg[17] = (1 << 5) | (3 << 16)
        self.assertIsNone(self.pick(items, check_visible=True))
        self.assertEqual(len(self.los_calls), 1)

    def test_v1_fov_override_and_retention(self):
        x = 100.0 * math.tan(math.radians(15.0))
        e = self.target(2, {0: (x, 0, 100)})
        items = [self.item(e, 2, dist=math.hypot(x, 100))]
        self.cfg[10] = 40.0
        self.assertEqual(self.pick(items)[0], e)
        self.cfg[38] = 40 << 3  # 10 deg override rejects a 15 deg target
        self.assertEqual(self.ns['_effective_fov'](self.cfg, 1), 10.0)
        self.assertIsNone(self.pick(items))
        self.assertIsNone(self.ns['_pick_eid'](
            items, (0., 0., 0.), (0., 0., 1.), 2, 400., self.cfg, 0, True))
        self.cfg[38] = 160 << 3  # 40 deg override accepts it
        self.assertEqual(self.ns['_effective_fov'](self.cfg, 1), 40.0)
        self.assertEqual(self.pick(items)[0], e)
        self.assertEqual(self.ns['_pick_eid'](
            items, (0., 0., 0.), (0., 0., 1.), 2, 400., self.cfg, 0, True)[0], e)
        self.cfg[38] = 0  # zero byte falls back to the shared FOV
        self.assertEqual(self.ns['_effective_fov'](self.cfg, 1), 40.0)
        self.cfg[38] = 80 << 11  # v2 FOV byte must not leak into v1
        self.assertEqual(self.ns['_effective_fov'](self.cfg, 1), 40.0)
        self.cfg[38] = 255 << 3
        self.assertEqual(self.ns['_mode_fov_override'](self.cfg, 1), 40.0)
        self.cfg[38] = 1 << 3
        self.assertEqual(self.ns['_mode_fov_override'](self.cfg, 1), 1.0)

    def test_v1_bone_modes_random_force_head_and_ht_fallback(self):
        e = self.target(2, {0: (0, 10, 100), 1: (0, 30, 100), 2: (0, 50, 100)})
        items = [self.item(e, 2)]
        self.assertEqual(self.pick(items)[1], (0.0, 10.0, 100.0))
        self.cfg[17] = (1 << 5) | (2 << 20)
        self.assertEqual(self.pick(items)[1], (0.0, 30.0, 100.0))
        self.cfg[17] = (1 << 5) | (3 << 20)
        self.assertEqual(self.pick(items)[1], (0.0, 50.0, 100.0))
        self.cfg[17] = (1 << 5) | (4 << 20)
        self.assertEqual(self.pick(items)[1], (0.0, 10.0, 100.0))
        self.cfg[17] = (1 << 5) | (5 << 20)
        with patch('random.shuffle', lambda xs: xs.reverse()):
            self.assertEqual(self.pick(items)[1], (0.0, 50.0, 100.0))
        with patch('random.shuffle', lambda xs: None):
            self.assertEqual(self.pick(items)[1], (0.0, 10.0, 100.0))
        # force_head bypasses the per-mode bone selection.
        self.cfg[17] = (1 << 5) | (2 << 20)
        self.assertEqual(self.pick(items, force_head=True)[1], (0.0, 10.0, 100.0))
        # Explicit head falls back to the collected head estimate (ht).
        self.cfg[17] = (1 << 5) | (1 << 20)
        no_head = self.target(3, {1: (0, 30, 100), 2: (0, 50, 100)})
        self.assertEqual(self.pick([self.item(no_head, 3, ht=(0, 5, 100))])[1],
                         (0.0, 5.0, 100.0))
        # Random order uses the first valid joint in the shuffled list.
        self.cfg[17] = (1 << 5) | (5 << 20)
        with patch('random.shuffle', lambda xs: xs.reverse()):
            self.assertEqual(self.pick([self.item(no_head, 3)])[1], (0.0, 50.0, 100.0))

    def test_v1_priority_modes_distance_fov_health_random_and_balanced(self):
        near = self.target(2, {0: (0, 20, 100)}, hp=10)
        center = self.target(3, {0: (0, 0, 200)}, hp=90)
        items = [self.item(near, 2, dist=101.98), self.item(center, 3, dist=200.0)]
        self.assertEqual(self.pick(items)[0], center)
        self.cfg[17] = (1 << 5) | (1 << 26)
        self.assertEqual(self.pick(items)[0], near)
        self.cfg[17] = (1 << 5) | (2 << 26)
        self.assertEqual(self.pick(items)[0], center)
        self.cfg[17] = (1 << 5) | (3 << 26)
        self.assertEqual(self.pick(items)[0], near)
        near.hp = 100
        center.hp = 20
        self.assertEqual(self.pick(items)[0], center)
        del near.hp
        del center.hp
        self.assertEqual(self.pick(items)[0], near)
        self.cfg[17] = (1 << 5) | (4 << 26)
        with patch('random.random', side_effect=[0.9, 0.1]):
            self.assertEqual(self.pick(items)[0], center)
        with patch('random.random', side_effect=[0.1, 0.9]):
            self.assertEqual(self.pick(items)[0], near)

        # Preferred-eid bonus only applies to balanced scoring.
        a = self.target(4, {0: (10, 0, 100)})
        b = self.target(5, {0: (12, 0, 100)})
        close_items = [self.item(a, 4, dist=100.5), self.item(b, 5, dist=100.72)]
        self.cfg[17] = 1 << 5
        self.assertEqual(self.pick(close_items)[0], a)
        self.assertEqual(self.pick(close_items, preferred_eid=5)[0], b)
        self.cfg[17] = (1 << 5) | (1 << 26)
        self.assertEqual(self.pick(close_items, preferred_eid=5)[0], a)

    def test_v1_priority_preserves_team_and_dying_ordering(self):
        enemy_far = self.target(2, {0: (0, 10, 200)}, dying=False)
        enemy_near = self.target(3, {0: (0, 0, 100)}, dying=True)
        team_mid = self.target(4, {0: (0, 5, 150)}, dying=False)
        self.cfg[3] = 1 << 15
        self.cfg[17] = (1 << 5) | (1 << 26)
        items = [self.item(enemy_far, 2, dist=200.0),
                 self.item(team_mid, 4, dist=150.0, is_team=True),
                 self.item(enemy_near, 3, dist=100.0, is_dying=True)]
        # Non-team ranks before team; non-dying before dying.
        self.assertEqual(self.pick(items, check_team=True)[0], enemy_far)
        self.cfg[17] |= 1 << 1  # OPT_TRACK_IGNORE_DOWNED
        self.assertEqual(self.pick(items, check_team=True)[0], enemy_far)
        self.assertIsNone(self.pick([self.item(enemy_near, 3, is_dying=True)]))
        # Without the faction flag team candidates are rejected.
        self.cfg[3] &= ~(1 << 15)
        self.assertIsNone(self.pick([self.item(team_mid, 4, is_team=True)], check_team=True))
        # Without check_team, team labels are ignored and distance picks nearest live.
        self.cfg[3] |= 1 << 15
        self.assertEqual(self.pick(items, check_team=False)[0], team_mid)

    def test_v1_settings_ignored_when_v2_active_or_v1_disabled(self):
        e = self.target(2, {0: (0, 10, 100), 2: (0, 40, 100)})
        self.cfg[10] = 40.0
        self.cfg[3] = 1 << 14
        self.cfg[38] = (80 << 3) | (80 << 11)
        self.cfg[39] = (25 << 1) | (25 << 9)
        self.cfg[17] = (1 << 6) | (2 << 16) | (2 << 20) | (2 << 26)
        self.assertIsNone(self.ns['_mode_fov_override'](self.cfg, 1))
        self.assertEqual(self.ns['_effective_fov'](self.cfg, 1), 40.0)
        self.assertTrue(self.ns['_mode_visibility'](self.cfg, 1))
        self.assertIsNone(self.ns['_bones_for_mode'](self.cfg, 1))
        self.assertEqual(self.ns['_priority_mode'](self.cfg, 1), 0)
        self.assertEqual(self.ns['_effective_hit_chance'](self.cfg, 1), 100.0)
        self.los_ok = False
        self.assertIsNone(self.pick([self.item(e, 2)], fov=40.0, check_visible=True))
        self.assertEqual(self.los_calls, [id(e)])
        self.los_ok = True
        self.assertEqual(self.pick([self.item(e, 2)], fov=40.0, check_visible=True)[1],
                         (0.0, 10.0, 100.0))
        self.cfg[17] = (2 << 16) | (2 << 20) | (2 << 26)
        self.assertIsNone(self.ns['_mode_fov_override'](self.cfg, 1))
        self.assertIsNone(self.ns['_bones_for_mode'](self.cfg, 1))
        self.assertEqual(self.ns['_priority_mode'](self.cfg, 1), 0)


class NoRecoilTests(unittest.TestCase):
    def setUp(self):
        class Placer:
            RecoilYawRange = .2
            RecoilPitchRange = .3
            RecoilDownYawRange = .1
            RecoilDownPitchRange = .15
            RecoilDownCyclePct = .5
            forcePersistRecoilRecover = True
            def __init__(self): self.calls = []
            def RecoilUp(self):
                self.calls.append((self.RecoilYawRange, self.RecoilPitchRange, self.RecoilDownCyclePct,
                                   self.forcePersistRecoilRecover))
                return 'native-result'
            RecoilFall = RecoilUp
            RecoilDown = RecoilUp
        self.placer = Placer()
        self.cfg = [0]*40; self.cfg[3] = (1 << 23) | (1 << 13)
        self.ns = functions({'_damp_impulse_call', '_restore_impulse_state', '_sync_impulse_damping'}, {
            '_impulse_hooks': None, 'F_DAMP_IMPULSE': 1 << 23,
            '_flag': lambda cfg, bit: bool(cfg[3] & bit), '_get_placer': lambda: self.placer,
            '_sys_log': lambda *a: None, 'traceback': types.SimpleNamespace(format_exc=lambda: 'error'),
        })

    def test_recoil_suppressed_during_aim_and_original_fields_restored(self):
        self.ns['_sync_impulse_damping'](self.cfg, True)
        for name in ('RecoilUp', 'RecoilFall', 'RecoilDown'):
            self.assertEqual(getattr(self.placer, name)(), 'native-result')
        self.assertEqual(self.placer.calls, [(0., 0., 0., False)]*3)
        self.assertEqual(self.placer.RecoilYawRange, .2)
        self.assertTrue(self.placer.forcePersistRecoilRecover)

    def test_disabled_hall_and_placer_change_restore_methods(self):
        old = self.placer
        self.ns['_sync_impulse_damping'](self.cfg, True)
        self.ns['_sync_impulse_damping'](self.cfg, False)
        self.assertNotIn('RecoilUp', old.__dict__)
        self.ns['_sync_impulse_damping'](self.cfg, True)
        self.placer = type(old)(); self.ns['_sync_impulse_damping'](self.cfg, True)
        self.assertNotIn('RecoilUp', old.__dict__)
        self.cfg[3] = 0; self.ns['_sync_impulse_damping'](self.cfg, True)
        self.assertNotIn('RecoilUp', self.placer.__dict__)

    def test_exception_restores_fields_and_external_wrapper_is_preserved(self):
        def fail(): raise ValueError('native failure')
        with self.assertRaises(ValueError):
            self.ns['_damp_impulse_call'](self.placer, fail, (), {})
        self.assertEqual(self.placer.RecoilPitchRange, .3)
        self.ns['_sync_impulse_damping'](self.cfg, True)
        external = lambda: 'external'
        self.placer.RecoilUp = external
        self.ns['_restore_impulse_state']()
        self.assertIs(self.placer.RecoilUp, external)


if __name__ == '__main__':
    unittest.main()
