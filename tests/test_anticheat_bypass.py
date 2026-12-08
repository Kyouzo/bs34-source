"""Cover the hard-kill path that neutralizes timer-captured anti-cheat methods."""
import ast
from pathlib import Path
import unittest


CALLS = []


class Timer:
    """Stand-in for the component timer that captures a bound method."""

    def add_timer(self, delay, fn):
        self.delay = delay
        self.fn = fn


SENT = []


class CombatMember:
    """Mirror of PlayerCombatAvatarMember's distance lane: no closures."""

    def TickCalcDistance(self):
        SENT.append('CallServer')
        return 'uploaded'

    def RecordDistanceDiff(self, combat_state):
        SENT.append('accounting')
        return None


class RealMember:
    """No closures: _kill_function swaps __code__, so a cell would raise."""

    def ProcessNativeHotfix(self):
        CALLS.append('ran')
        return 'blob'


def _sandbox():
    source = Path(__file__).resolve().parents[1] / 'pyexec/bs_runtime.py'
    module = ast.parse(source.read_text(encoding='utf-8-sig'))
    wanted_assigns = {'_NOOP_CODE', 'BLOCK_WORDS', 'WHITELIST_RPC', 'KILL_RPC_METHODS'}
    wanted_funcs = {'_kill_function', '_client_ac_replacement', '_blocked_method'}
    nodes = [n for n in module.body
             if (isinstance(n, ast.Assign)
                 and any(isinstance(t, ast.Name) and t.id in wanted_assigns for t in n.targets))
             or (isinstance(n, ast.FunctionDef) and n.name in wanted_funcs)]
    ns = {}
    exec(compile(ast.Module(body=nodes, type_ignores=[]), str(source), 'exec'), ns)
    return ns


class HardKillTests(unittest.TestCase):
    def setUp(self):
        del CALLS[:]

    def test_bound_method_captured_before_kill_becomes_noop(self):
        ns = _sandbox()
        timer = Timer()
        member = RealMember()
        timer.add_timer(0.5, member.ProcessNativeHotfix)
        self.assertEqual(timer.fn(), 'blob')
        self.assertEqual(CALLS, ['ran'])
        self.assertTrue(ns['_kill_function'](RealMember.ProcessNativeHotfix))
        self.assertIsNone(timer.fn())
        self.assertEqual(CALLS, ['ran'])

    def test_kill_keeps_accepting_any_signature(self):
        ns = _sandbox()

        class Member:
            def AddNativeHotfix(self, content, extra=None):
                return content

        member = Member()
        self.assertTrue(ns['_kill_function'](Member.AddNativeHotfix))
        self.assertIsNone(member.AddNativeHotfix('x', extra=1))
        self.assertIsNone(Member.AddNativeHotfix(member))

    def test_distance_timer_captured_before_kill_stops_upload(self):
        ns = _sandbox()
        del SENT[:]
        timer = Timer()
        timer.add_timer(10, CombatMember().TickCalcDistance)
        self.assertEqual(timer.fn(), 'uploaded')
        self.assertEqual(SENT, ['CallServer'])
        self.assertTrue(ns['_kill_function'](CombatMember.TickCalcDistance))
        self.assertIsNone(timer.fn())
        self.assertEqual(SENT, ['CallServer'])
        self.assertTrue(ns['_kill_function'](CombatMember.RecordDistanceDiff))
        self.assertIsNone(CombatMember().RecordDistanceDiff('x'))
        self.assertEqual(SENT, ['CallServer'])

    def test_replacement_returns_consumable_types(self):
        ns = _sandbox()
        serial = ns['_client_ac_replacement']('GeneratePhyDriveSerial')()
        self.assertIsInstance(serial, str)
        self.assertTrue(serial)
        crc = ns['_client_ac_replacement']('GetTextCRC')()
        self.assertEqual(len(crc), 3)
        self.assertIsNone(ns['_client_ac_replacement']('SetDeviceLocalMark')())

    def test_essential_data_checksum_still_reaches_server(self):
        ns = _sandbox()
        self.assertFalse(ns['_blocked_method']('OnAntiCheckEssentialData'))
        self.assertTrue(ns['_blocked_method']('UploadDistanceDiff'))

    def test_every_antiplugin_reason_is_blocked(self):
        # The extracted anti-cheat surface only ever emits these three reasons.
        ns = _sandbox()
        for reason in ('OnRecoilEnter', 'EnvVolumeRGB', 'StoryTickTrace'):
            self.assertTrue(ns['_blocked_method']('AntiPlugin'),
                            'AntiPlugin sink must stay blocked for ' + reason)
        self.assertTrue(ns['_blocked_method']('StoryTickTrace'))

    def test_aim_follow_log_is_killed_at_the_instance(self):
        ns = _sandbox()
        self.assertIn('ReportAssistAimFollowLog', ns['KILL_RPC_METHODS'])
        self.assertIn('ResetAssistAimFollowLogData', ns['KILL_RPC_METHODS'])
        self.assertTrue(ns['_blocked_method']('ReportAssistAimFollowLog'))

    def test_story_tick_latch_is_armed_not_disarmed(self):
        # doAdd returns early only when the flag is truthy; False leaves the
        # AIMUpdate/EspUpdate scan armed for any path that restores doAdd.
        source = Path(__file__).resolve().parents[1] / 'pyexec/bs_runtime.py'
        text = source.read_text(encoding='utf-8-sig')
        self.assertIn('genv.StoryTickTrace = True', text)
        self.assertNotIn('genv.StoryTickTrace = False', text)


if __name__ == '__main__':
    unittest.main()
