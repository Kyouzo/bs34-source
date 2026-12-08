"""Exercise the fast frame path without loading the game or its hooks."""
import ast
from pathlib import Path
import traceback
import types
import unittest


class RuntimeTickTests(unittest.TestCase):
    def test_fast_tick_finishes_without_performance_logging_exception(self):
        source = Path(__file__).resolve().parents[1] / 'pyexec/bs_runtime.py'
        module = ast.parse(source.read_text(encoding='utf-8-sig'))
        nodes = [n for n in module.body
                 if isinstance(n, ast.FunctionDef) and n.name in ('_bind_genv', '_on_story_tick')]
        genv = types.SimpleNamespace(is_in_hall=False)
        logs = []
        ns = {
            'time': types.SimpleNamespace(time=lambda: 100.0),
            'builtins': types.SimpleNamespace(_m_generation=1, genv=genv), '_my_gen': 1,
            'genv': genv, 'traceback': traceback,
            '_read_cfg': lambda: [123], 'IDX_MAGIC': 0, 'CFG_MAGIC': 123,
            '_last_hooks': 100.0, '_last_scrub': 100.0, '_last_catalog_check': 100.0,
            '_fire_release_at': 0.0, '_perf_t': 0.0, '_perf_last': 0.0, '_warm_until': 0.0,
            '_flag': lambda *args: False,
            '_sys_log': logs.append, '_get_cam': lambda: None,
            '_local': lambda: (None, None, None, None),
            '_serialize_frame_data': lambda *args: b'frame', 'STATE_PATH': 'unused',
            '_write': lambda *args: None,
            '_hooks_done': False, '_install_hooks': lambda *args: None,
            'DEFAULT_CFG': [123],
        }
        for name in ('F_MENU_OPEN', 'F_UNLOCK_EFFECTS', 'F_FORCE_KILLFX',
                     'F_TRACK_VIEW', 'F_RENDER_ENTITIES'):
            ns[name] = 0
        for name in ('_sync_ray_interceptor', '_apply', '_sync_configured_appearance',
                     '_dispatch_appearance_queue', '_sync_impulse_damping', '_sync_weapon_case_damping'):
            ns[name] = lambda *args: None
        exec(compile(ast.Module(body=nodes, type_ignores=[]), str(source), 'exec'), ns)
        ns['_G'] = ns
        ns['_on_story_tick'](0.016)
        self.assertEqual(logs, [])
        self.assertEqual(ns['_last_state'], 100.0)

    def test_tick_before_client_env_returns_without_name_error(self):
        source = Path(__file__).resolve().parents[1] / 'pyexec/bs_runtime.py'
        module = ast.parse(source.read_text(encoding='utf-8-sig'))
        nodes = [n for n in module.body
                 if isinstance(n, ast.FunctionDef) and n.name in ('_bind_genv', '_on_story_tick')]
        logs = []
        ns = {
            'time': types.SimpleNamespace(time=lambda: 100.0),
            'builtins': types.SimpleNamespace(_m_generation=1), '_my_gen': 1,
            'traceback': traceback, '_sys_log': logs.append,
        }
        exec(compile(ast.Module(body=nodes, type_ignores=[]), str(source), 'exec'), ns)
        ns['_G'] = ns
        ns['_on_story_tick'](0.016)
        self.assertEqual(logs, [])
        self.assertNotIn('_last_state', ns)
        self.assertNotIn('genv', ns)


if __name__ == '__main__':
    unittest.main()
