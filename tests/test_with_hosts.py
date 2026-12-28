"""別々に書かれたホスト側ライブラリを、模擬環境のファームウェアにつないで確かめる。

- s-link-js（JavaScript）: tools/test_with_s-link-js.mjs を Node.js で動かす
- s-link-py（Python）: この試験の中で、直接つなぐ

ライブラリの場所は、環境変数 SLINK_JS_DIR / SLINK_PY_DIR か、隣のフォルダ（../s-link-js、
../s-link-py）。無いとき、Node.js が無いときは、その試験を飛ばす。
"""
import json
import os
import shutil
import subprocess
import sys
import unittest

from tests.support import ROOT, Sim, build, tohex

JS_DIR = os.environ.get('SLINK_JS_DIR') or os.path.join(ROOT, '..', 's-link-js')
PY_DIR = os.environ.get('SLINK_PY_DIR') or os.path.join(ROOT, '..', 's-link-py')

CHANNELS = [
    ('ANALOG_IN', 0), ('DIGITAL_IN', 0), ('DIGITAL_IN_PU', 0), ('LEVEL', 0), ('SERVO', 0),
    ('ANALOG_IN', 1), ('DIGITAL_IN', 1), ('DIGITAL_IN_PU', 1), ('LEVEL', 1), ('SERVO', 1),
    ('BUTTON', 2), ('BUTTON', 3), ('ACCEL', 4), ('GYRO', 5), ('VOLT', 6),
]


@unittest.skipUnless(shutil.which('node') and os.path.isfile(os.path.join(JS_DIR, 'src', 's-link.js')),
                     'Node.js か s-link-js が無い')
class SLinkJsTest(unittest.TestCase):
    def test_library_can_use_the_firmware(self):
        script = os.path.join(ROOT, 'tools', 'test_with_s-link-js.mjs')
        done = subprocess.run(['node', script, build(), JS_DIR], stdout=subprocess.PIPE,
                              universal_newlines=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stdout)
        r = json.loads(done.stdout)
        self.assertEqual(r['modelId'], 'education.s-link.m5-s-link.sticks3')
        self.assertEqual(r['deviceId'], '0123456789AB')
        self.assertEqual(r['firmwareVersion'], '0.1.0')
        self.assertEqual([c.split(':')[0] for c in r['channels']], ['%s@%d' % c for c in CHANNELS])
        self.assertEqual(r['channels'][0], 'ANALOG_IN@0:G9:read:external:unknown')
        self.assertEqual(r['channels'][4], 'SERVO@0:G9:write:external:unknown')
        self.assertEqual(r['channels'][14], 'VOLT@6:電池の電圧:read:builtin:available')
        self.assertEqual(r['values']['ANALOG_IN@0'], 2048)
        self.assertEqual(r['values']['BUTTON@2'], True)
        self.assertEqual(r['values']['BUTTON@3'], False)
        self.assertEqual(r['values']['ACCEL@4'], {'x': 0, 'y': 0, 'z': 9.807})
        self.assertEqual(r['values']['VOLT@6'], 3.987)
        self.assertEqual(r['electrical'], {'pullMv': 3300, 'pullOhm': 45000})
        self.assertEqual(r['driven'], 'servo G9 1500, pwm G10 2048')   # 90 度、50 %
        self.assertIn('ROLE_CONFLICT', r['roleConflict'])
        self.assertEqual(r['released'], 'release G9')
        self.assertEqual(r['afterRelease'], False)


class _Clock:
    """ライブラリの時刻と、模擬環境の時計を、いっしょに進める時計。"""

    def __init__(self, sim, deliver):
        self.sim = sim
        self.deliver = deliver
        self.ms = 0
        self.pending = []
        self.listeners = []

    def now(self):
        return self.ms / 1000.0

    def add_listener(self, callback):
        self.listeners.append(callback)

    def flush(self):
        pending, self.pending = self.pending, []
        for data in pending:
            self.deliver(data)

    def advance(self, seconds):
        self.flush()
        for _ in range(int(round(seconds * 1000))):
            data = self.sim.idle(1)
            self.ms += 1
            if data:
                self.pending.append(bytes(data))
            self.flush()
            for listener in list(self.listeners):
                listener()

    def sleep(self, seconds):
        self.advance(max(seconds, 0.001))


@unittest.skipUnless(os.path.isfile(os.path.join(PY_DIR, 'slink', '__init__.py')), 's-link-py が無い')
class SLinkPyTest(unittest.TestCase):
    def setUp(self):
        sys.path.insert(0, os.path.abspath(PY_DIR))
        self.addCleanup(sys.path.remove, os.path.abspath(PY_DIR))
        import slink
        self.slink = slink
        self.sim = Sim('m5sticks3')
        self.addCleanup(self.sim.close)
        test = self

        class Output:
            def send(self, data):
                reply = test.sim.send(tohex(data))
                if reply:
                    test.clock.pending.append(bytes(reply))   # 応答は、時計が進むときに届ける

        class Input:
            callback = None

            def set_callback(self, callback):
                self.callback = callback

        self.input = Input()
        self.clock = _Clock(self.sim, lambda data: self.input.callback and self.input.callback(data))
        self.connection = slink.Connection(Output(), self.input, self.clock)
        self.clock.add_listener(self.connection.tick)

    def test_library_can_use_the_firmware(self):
        c = self.connection
        self.sim.set('analog', 0, 1650)
        self.sim.set('button', 1, 1)
        self.sim.set('accel', 0, 0, 1)
        self.sim.set('gyro', 12.34, 0, 0)
        self.sim.set('battery', 3987)
        c.initialize()
        self.assertEqual([(ch.name, ch.port) for ch in c.channels], CHANNELS)
        self.assertEqual(c.port_name(0), 'G9')
        self.assertEqual(c.port_name(6), '電池の電圧')

        analog = c.read('ANALOG_IN', 0)
        self.assertEqual(analog.raw['value'], 2048)
        self.assertAlmostEqual(analog.millivolts, 2048 * 3300 / 4095)
        self.assertEqual(c.read('BUTTON', 2).raw['value'], 0)
        self.assertEqual(c.read('BUTTON', 3).raw['value'], 1)
        self.assertAlmostEqual(c.read('ACCEL', 4).values['z'], 9.807)
        self.assertAlmostEqual(c.read('GYRO', 5).values['x'], 12.34)
        self.assertAlmostEqual(c.read('VOLT', 6).value, 3.987)

        self.sim.log()
        c.write('SERVO', 0, 90)
        c.write('LEVEL', 1, 50)
        self.assertEqual(self.sim.log(), 'servo G9 1500, pwm G10 2048')
        with self.assertRaises(self.slink.DeviceError) as caught:
            c.read('ANALOG_IN', 0)
        self.assertEqual(caught.exception.name, 'ROLE_CONFLICT')

    def test_keepalive_keeps_outputs(self):
        """ライブラリが KEEPALIVE を送っている間は、出力が保たれる。止めると 2 秒で解放される。"""
        c = self.connection
        c.initialize()
        c.write('SERVO', 0, 90)
        self.sim.log()
        self.clock.advance(5.0)
        self.assertEqual(self.sim.log(), '')
        self.assertEqual(self.sim.state(0), 'output')
        self.clock.listeners.remove(c.tick)   # ホストが止まった
        self.clock.advance(2.5)
        self.assertEqual(self.sim.log(), 'release G9')
        self.assertEqual(self.sim.state(0), 'released')


if __name__ == '__main__':
    unittest.main()
