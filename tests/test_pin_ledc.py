"""G9・G10 の出力が、別々の LEDC タイマーに割り当たっていることの試験。

何を見ているか:
  規格書 5.18「割り当て先の出力は、最後に受理した WRITE の機能と値に従います」、
  箇条 7「入力・出力・解放の状態を port ごとに管理します」。
  LEDC（ESP32 の PWM）では、周波数と分解能はタイマーが持つ。Arduino core の ledcSetup() は、
  チャンネルからタイマーを (チャンネル / 2) % 4 で決めるので、G9 と G10 にチャンネル 0 と 1 を
  割り当てると同じタイマーになり、G9 = LEVEL（1 kHz）、G10 = SERVO（50 Hz）のように違う機能で
  使ったとき、あとから設定した側が、先の側の周波数と分解能を書きかえる（ホストには ACK が返る）。

  この試験は、src/main.cpp が使うチャンネルの割り当て（src/pin_ledc.h）をパソコンでコンパイルし、
  - G9 と G10 が別々のタイマーになること
  - 画面のバックライト（M5GFX が使うチャンネル 7・タイマー 3）と重ならないこと
  - src/main.cpp が、チャンネルの番号を自分で持たず、src/pin_ledc.h のものを使っていること
  を確かめる。割り当てを {0, 1} に戻すと落ちる。

見ていないこと:
  実機で、2 つの端子から別々の波形が出ること（実機で確かめる）。
  タイマーの決め方の式は Arduino core（arduino-esp32 2.x）の実装を写したもので、
  core を上げたときは、式が変わっていないかを人が確かめる。
"""
import os
import re
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def dump():
    """src/pin_ledc.h の割り当てを {名前: (チャンネル, タイマー)} で返す。"""
    out = os.path.join(tempfile.mkdtemp(prefix='m5-s-link-'), 'pin_ledc_dump')
    command = [os.environ.get('CXX', 'c++'), '-std=c++11', '-Wall', '-Wextra', '-Werror',
               '-Ilib/slink', '-Ilib/board', '-Isrc', '-o', out, 'tools/host/pin_ledc_dump.cpp']
    built = subprocess.run(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           universal_newlines=True)
    if built.returncode != 0:
        # 割り当てが決まりに合わないと、src/pin_ledc.h の static_assert でコンパイルが止まる
        raise AssertionError('src/pin_ledc.h をコンパイルできない:\n' + built.stderr)
    text = subprocess.run([out], check=True, stdout=subprocess.PIPE,
                          universal_newlines=True).stdout
    table = {}
    for line in text.splitlines():
        name, channel, timer = line.split()
        table[name] = (int(channel), int(timer))
    return table


class PinLedc(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.table = dump()

    def test_g9_and_g10_use_different_timers(self):
        """§5.18、§7: G9 と G10 は、周波数と分解能を別々に持てる。"""
        (ch0, timer0), (ch1, timer1) = self.table['pin0'], self.table['pin1']
        self.assertNotEqual(ch0, ch1)
        self.assertNotEqual(timer0, timer1)

    def test_channels_exist(self):
        """ESP32-S3 の LEDC のチャンネルは 0〜7。"""
        for name in ('pin0', 'pin1'):
            self.assertIn(self.table[name][0], range(8))

    def test_not_shared_with_backlight(self):
        """画面のバックライトのチャンネル・タイマーと重ならない。"""
        channel, timer = self.table['backlight']
        self.assertEqual((channel, timer), (7, 3))  # M5GFX の M5StickS3 の設定
        for name in ('pin0', 'pin1'):
            self.assertNotEqual(self.table[name][0], channel)
            self.assertNotEqual(self.table[name][1], timer)

    def test_main_uses_the_table(self):
        """src/main.cpp は、チャンネルの番号を src/pin_ledc.h から取る。"""
        with open(os.path.join(ROOT, 'src', 'main.cpp'), encoding='utf-8') as f:
            source = f.read()
        self.assertIn('#include "pin_ledc.h"', source)
        calls = re.findall(r'\bledc(?:Setup|Write|AttachPin)\(([^;]*)\);', source)
        self.assertTrue(calls)
        for arguments in calls:
            self.assertIn('pin_ledc::CHANNEL[pin]', arguments)
        # 数字をじかに書いたチャンネルが残っていない
        self.assertIsNone(re.search(r'\bledc(?:Setup|Write)\(\s*\d', source))
        self.assertIsNone(re.search(r'\bledcAttachPin\([^,]*,\s*\d', source))


if __name__ == '__main__':
    unittest.main()
