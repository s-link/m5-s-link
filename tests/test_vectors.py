"""規格のテストベクタ（tools/spec/test-vectors.json）との照合。

プロトコル処理（lib/slink）を、テストベクタの例の機器（tools/host/sim.cpp の VectorBoard）に
つないで、session の全ステップを順に流す。応答のバイト列が、1 byte も違わないことを確かめる。
"""
import json
import os
import unittest

from tests.support import ROOT, Sim, tohex, unhex

VECTORS = os.path.join(ROOT, 'tools', 'spec', 'test-vectors.json')


class VectorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(VECTORS, encoding='utf-8') as f:
            cls.vectors = json.load(f)

    def test_version(self):
        self.assertEqual(self.vectors['spec'], 'S-LiNK 2.0')
        self.assertEqual(self.vectors['document_version'], '0.6')
        self.assertEqual(self.vectors['version_minor'], 2)
        self.assertEqual(self.vectors['function_table_revision'], 1)

    def test_session(self):
        """session の全ステップ。順番に意味があるので、1 台に続けて送る。"""
        sim = Sim('vectors')
        self.addCleanup(sim.close)
        steps = self.vectors['session']['exchanges']
        self.assertEqual(len(steps), 19)
        for step in steps:
            with self.subTest(step=step['step'], name=step['name']):
                actual = sim.send(step['request']['bytes'])
                self.assertEqual(tohex(actual), step['response']['bytes'])

    def test_rejected_write_does_not_drive(self):
        """step 12（範囲外の WRITE）は、出力を動かさない。"""
        sim = Sim('vectors')
        self.addCleanup(sim.close)
        for step in self.vectors['session']['exchanges'][:12]:
            sim.send(step['request']['bytes'])
        self.assertEqual(sim.log(), 'motor 5000, motor -5000')

    def test_receiving(self):
        """受信の例（System Real Time が途中に入る）。"""
        for example in self.vectors['receiving']:
            with self.subTest(name=example['name']):
                plain = Sim('vectors')
                mixed = Sim('vectors')
                self.addCleanup(plain.close)
                self.addCleanup(mixed.close)
                expected = plain.send(example['message'])
                self.assertTrue(expected)
                self.assertEqual(mixed.send(example['stream']), expected)

    def test_spec_examples(self):
        """規格書に載っているリクエストとレスポンスの組のうち、例の機器で再現できるもの。"""
        sim = Sim('vectors')
        self.addCleanup(sim.close)
        hello = unhex('F0 00 40 08 02 00 02 01 00 F7')
        self.assertEqual(tohex(sim.send(hello)), 'F0 00 40 08 02 00 05 01 00 02 01 00 F7')
        self.assertEqual(tohex(sim.send('F0 00 40 08 02 02 02 02 00 F7')),
                         'F0 00 40 08 02 02 04 02 00 41 31 F7')


if __name__ == '__main__':
    unittest.main()
