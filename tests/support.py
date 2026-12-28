"""模擬環境（tools/host/sim.cpp）をコンパイルして動かすための道具。

実機と同じ lib/slink・lib/board のコードを、パソコンの C++ コンパイラーでコンパイルする。
コンパイラーは環境変数 CXX（無ければ c++）。
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = [
    'tools/host/sim.cpp',
    'lib/slink/slink.cpp',
    'lib/board/m5sticks3_board.cpp',
]
_binary = None


def build():
    """模擬環境をコンパイルして、実行ファイルの場所を返す（1 回だけ）。"""
    global _binary
    if _binary is None:
        out = os.path.join(tempfile.mkdtemp(prefix='m5-s-link-'), 'sim')
        command = [os.environ.get('CXX', 'c++'), '-std=c++11', '-Wall', '-Wextra', '-Werror',
                   '-Ilib/slink', '-Ilib/board', '-o', out] + SOURCES
        subprocess.run(command, cwd=ROOT, check=True)
        _binary = out
    return _binary


def unhex(text):
    return [int(token, 16) for token in text.split()]


def tohex(values):
    return ' '.join('%02X' % v for v in values)


class Sim:
    """模擬環境の 1 台。kind は 'm5sticks3' か 'vectors'。"""

    def __init__(self, kind='m5sticks3'):
        self.process = subprocess.Popen([build(), kind], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, universal_newlines=True)

    def _call(self, line):
        self.process.stdin.write(line + '\n')
        self.process.stdin.flush()
        return self.process.stdout.readline().rstrip('\n')

    def send(self, data):
        """バイト列（リストか 16 進数の文字列）を受信させ、送信されたバイト列を返す。"""
        if not isinstance(data, str):
            data = tohex(data)
        return unhex(self._call('send ' + data))

    def idle(self, ms):
        return unhex(self._call('idle %d' % ms))

    def log(self):
        """端子の操作の記録を返して、消す。"""
        return self._call('log')

    def set(self, name, *values):
        result = self._call('set %s %s' % (name, ' '.join(str(v) for v in values)))
        assert result == 'ok', result

    def state(self, port):
        return self._call('state %d' % port)

    def alive(self):
        return self._call('alive') == '1'

    def close(self):
        self.process.stdin.close()
        self.process.wait()
        self.process.stdout.close()


# --- メッセージの組み立て ------------------------------------------------------

def u14(v):
    return [v & 0x7F, (v >> 7) & 0x7F]


def u28(v):
    return [v & 0x7F, (v >> 7) & 0x7F, (v >> 14) & 0x7F, (v >> 21) & 0x7F]


def s28(v):
    return u28(v + 0x10000000 if v < 0 else v)


def from_s28(b):
    v = b[0] | (b[1] << 7) | (b[2] << 14) | (b[3] << 21)
    return v - 0x10000000 if v >= 0x8000000 else v


def msg(command, payload):
    return [0xF0, 0x00, 0x40, 0x08, 0x02, command, len(payload)] + list(payload) + [0xF7]


def error(tid, command, fid, port, code):
    return msg(0x0A, u14(tid) + [command] + u14(fid) + [port, code])


def ack(tid, command, fid, port):
    return msg(0x09, u14(tid) + [command] + u14(fid) + [port])


if __name__ == '__main__':
    print(build())
    sys.exit(0)
