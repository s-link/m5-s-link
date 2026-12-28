"""M5StickS3 の構成（lib/board）での、プロトコル処理の試験。

模擬環境（tools/host/sim.cpp）で、実機と同じコードにリクエストのバイト列を与え、
返ってきたバイト列を規格書の記載と照合する。「§」は規格書の箇条番号。
端子の電気的な動作と USB-MIDI の経路は対象外（実機で確かめる）。
"""
import unittest

from tests.support import Sim, ack, error, from_s28, msg, s28, u14, u28

BAD_REQUEST, UNSUPPORTED_FUNCTION_ID, BAD_PORT, MEASURE_FAILED = 1, 2, 3, 5
ROLE_CONFLICT, DEVICE_RESET, UNSUPPORTED_COMMAND = 6, 8, 9
HELLO, MODEL_ID, DEVICE_ID, FIRMWARE_VERSION, CAPABILITY = 0x00, 0x01, 0x02, 0x03, 0x04
CHANNEL_STATUS, CHANNEL_ELECTRICAL, PORT_NAME, KEEPALIVE = 0x05, 0x06, 0x07, 0x08
READ, WRITE, PORT_RELEASE = 0x10, 0x20, 0x21
NONE = 0x3FFF
ANALOG_IN, DIGITAL_IN, DIGITAL_IN_PU = 0x0102, 0x0100, 0x0101
VOLT, ACCEL, GYRO, BUTTON = 0x0200, 0x0403, 0x0404, 0x0500
LEVEL, SERVO, MOTOR = 0x1000, 0x1001, 0x1004
TOTAL = 15


def read(tid, fid, port):
    return msg(READ, u14(tid) + u14(fid) + [port])


def write(tid, fid, port, value):
    return msg(WRITE, u14(tid) + u14(fid) + [port] + list(value))


def read_ok(tid, fid, port, value):
    return msg(READ, u14(tid) + u14(fid) + [port] + list(value))


CAPABILITY_0 = msg(CAPABILITY, [1, 0, 0])


class Base(unittest.TestCase):
    ready = True  # CAPABILITY(index=0) を済ませておくか

    def setUp(self):
        self.d = Sim('m5sticks3')
        self.addCleanup(self.d.close)
        if self.ready:
            self.d.send(CAPABILITY_0)

    def bytes_equal(self, actual, expected):
        self.assertEqual(' '.join('%02X' % b for b in actual), ' '.join('%02X' % b for b in expected))


class FramingTest(Base):
    """メッセージの受信（§4.1、§4.4、§5.14.1）。"""
    ready = False

    def test_silent_after_boot(self):
        self.bytes_equal(self.d.idle(5000), [])

    def test_hello(self):
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 02 01 00 F7'),
                         [0xF0, 0, 0x40, 8, 2, 0, 5, 1, 0, 2, 1, 0, 0xF7])

    def test_real_time_inside(self):
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 02 01 F8 00 F7'), msg(HELLO, [1, 0, 2, 1, 0]))

    def test_transaction_id_is_echoed(self):
        self.bytes_equal(self.d.send(msg(HELLO, u14(0x3ABC))), msg(HELLO, u14(0x3ABC) + [2, 1, 0]))

    def test_two_requests_at_once(self):
        self.bytes_equal(self.d.send(msg(HELLO, u14(5)) + msg(KEEPALIVE, u14(6))),
                         msg(HELLO, u14(5) + [2, 1, 0]) + msg(KEEPALIVE, u14(6)))

    def test_split_message(self):
        self.bytes_equal(self.d.send('F0 00 40 08 02 00'), [])
        self.bytes_equal(self.d.send('02 07 00 F7'), msg(HELLO, [7, 0, 2, 1, 0]))

    def test_not_for_us(self):
        self.bytes_equal(self.d.send('F0 00 40 09 02 00 02 01 00 F7'), [])   # 他社の SysEx
        self.bytes_equal(self.d.send('F0 00 40 08 01 0D F7'), [])            # 知らない Protocol ID
        self.bytes_equal(self.d.send(ack(1, WRITE, LEVEL, 0)), [])           # デバイス送信専用
        self.bytes_equal(self.d.send(msg(0x13, [0] * 20)), [])               # INPUT_EVENT
        self.bytes_equal(self.d.send([0x90, 0x3C, 0x40, 0xE0, 0x00, 0x40]), [])  # Note On など

    def test_interrupted_sysex(self):
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 02 01 90 00 F7'), [])
        self.bytes_equal(self.d.send(msg(HELLO, u14(9))), msg(HELLO, [9, 0, 2, 1, 0]))

    def test_new_f0_restarts(self):
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 F0 00 40 08 02 00 02 03 00 F7'),
                         msg(HELLO, [3, 0, 2, 1, 0]))

    def test_bad_length(self):
        bad = error(1, HELLO, NONE, 0x7F, BAD_REQUEST)
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 03 01 00 F7'), bad)      # 宣言が実際より大きい
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 02 01 00 00 F7'), bad)   # 宣言が実際より小さい
        self.bytes_equal(self.d.send([0xF0, 0, 0x40, 8, 2, HELLO, 67, 2, 0] + [0] * 65 + [0xF7]),
                         error(2, HELLO, NONE, 0x7F, BAD_REQUEST))                # 66 を超える宣言
        self.bytes_equal(self.d.send([0xF0, 0, 0x40, 8, 2, HELLO, 66, 3, 0] + [0] * 200 + [0xF7]),
                         error(3, HELLO, NONE, 0x7F, BAD_REQUEST))                # 実際が 66 を超える

    def test_bad_length_does_not_read_fields(self):
        """長さが不正なら、function_id と port は「該当なし」（§5.14、§5.14.1）。"""
        self.bytes_equal(self.d.send('F0 00 40 08 02 10 05 13 00 04 06 00 00 F7'),
                         error(19, READ, NONE, 0x7F, BAD_REQUEST))

    def test_no_reply_without_transaction_id(self):
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 02 01 F7'), [])
        self.bytes_equal(self.d.send('F0 00 40 08 02 00 F7'), [])
        self.bytes_equal(self.d.send(msg(HELLO, [1])), [])

    def test_exactly_66_bytes(self):
        self.bytes_equal(self.d.send(msg(HELLO, [4, 0] + [0] * 64)), msg(HELLO, [4, 0, 2, 1, 0]))

    def test_unsupported_commands(self):
        subscribe = msg(0x11, [1, 0] + u14(BUTTON) + [2, 1, 0, 0, 0, 0, 0])
        self.bytes_equal(self.d.send(subscribe), error(1, 0x11, NONE, 0x7F, UNSUPPORTED_COMMAND))
        self.bytes_equal(self.d.send(msg(0x12, [1, 0] + [0] * 9)), error(1, 0x12, NONE, 0x7F, UNSUPPORTED_COMMAND))
        self.bytes_equal(self.d.send(msg(0x30, u14(8))), error(8, 0x30, NONE, 0x7F, UNSUPPORTED_COMMAND))

    def test_missing_fields(self):
        # 機能番号が 1 byte しか届いていない → 該当なし
        self.bytes_equal(self.d.send(msg(READ, [1, 0, 2])), error(1, READ, NONE, 0x7F, BAD_REQUEST))
        # 機能番号は届いたが port がない → 機能番号を返す（§5.14 の例）
        self.bytes_equal(self.d.send(msg(READ, [1, 0] + u14(ANALOG_IN))),
                         error(1, READ, ANALOG_IN, 0x7F, BAD_REQUEST))
        self.bytes_equal(self.d.send(msg(WRITE, [1, 0] + u14(LEVEL))),
                         error(1, WRITE, LEVEL, 0x7F, BAD_REQUEST))
        self.bytes_equal(self.d.send(msg(CAPABILITY, [1, 0])), error(1, CAPABILITY, NONE, 0x7F, BAD_REQUEST))
        self.bytes_equal(self.d.send(msg(PORT_NAME, [1, 0])), error(1, PORT_NAME, NONE, 0x7F, BAD_REQUEST))
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [1, 0])),
                         error(1, PORT_RELEASE, NONE, 0x7F, BAD_REQUEST))

    def test_extra_bytes_are_ignored(self):
        """定義より長いリクエストは、後ろを読み飛ばす（§5.14.2）。WRITE は除く。"""
        self.bytes_equal(self.d.send(msg(HELLO, [1, 0, 5, 5])), msg(HELLO, [1, 0, 2, 1, 0]))
        self.bytes_equal(self.d.send(msg(CAPABILITY, [1, 0, 14, 9])),
                         msg(CAPABILITY, [1, 0, TOTAL, 14, 8] + u14(VOLT) + [6, 0x08, 0, 0, 0, 0x7D]))
        self.d.send(CAPABILITY_0)
        self.bytes_equal(self.d.send(msg(READ, u14(2) + u14(BUTTON) + [2, 0x55])), read_ok(2, BUTTON, 2, [0]))
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [3, 0, 2, 1, 1])), ack(3, PORT_RELEASE, NONE, 2))
        self.bytes_equal(self.d.send(write(4, LEVEL, 0, u14(0) + [0])), error(4, WRITE, LEVEL, 0, BAD_REQUEST))


class ResetTest(Base):
    """CAPABILITY(index=0) の前（§5.14.2 の 4）。"""
    ready = False

    def test_device_reset(self):
        self.bytes_equal(self.d.send(read(1, ANALOG_IN, 0)), error(1, READ, ANALOG_IN, 0, DEVICE_RESET))
        self.bytes_equal(self.d.send(write(1, SERVO, 0, u14(900))), error(1, WRITE, SERVO, 0, DEVICE_RESET))
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [1, 0, 0])),
                         error(1, PORT_RELEASE, NONE, 0, DEVICE_RESET))
        self.bytes_equal(self.d.send(msg(CHANNEL_STATUS, [1, 0])),
                         error(1, CHANNEL_STATUS, NONE, 0x7F, DEVICE_RESET))
        self.assertEqual(self.d.log(), '')   # 端子には触らない

    def test_order_reset_before_function(self):
        """DEVICE_RESET（4）は、UNSUPPORTED_FUNCTION_ID（5）より先。"""
        self.bytes_equal(self.d.send(read(1, 0x0305, 0)), error(1, READ, 0x0305, 0, DEVICE_RESET))

    def test_information_commands_work(self):
        self.bytes_equal(self.d.send(msg(CHANNEL_ELECTRICAL, [1, 0] + u14(ANALOG_IN) + [0])),
                         msg(CHANNEL_ELECTRICAL, [1, 0] + u14(ANALOG_IN) + [0, 0]))
        self.assertTrue(self.d.send(msg(PORT_NAME, [1, 0, 0])))
        self.assertEqual(self.d.log(), '')

    def test_only_index_0_clears(self):
        self.bytes_equal(self.d.send(msg(CAPABILITY, [1, 0, TOTAL])),
                         error(1, CAPABILITY, NONE, 0x7F, BAD_REQUEST))
        self.d.send(msg(CAPABILITY, [1, 0, 7]))
        self.bytes_equal(self.d.send(read(1, ANALOG_IN, 0)), error(1, READ, ANALOG_IN, 0, DEVICE_RESET))
        self.d.send(CAPABILITY_0)
        self.assertEqual(self.d.send(read(1, ANALOG_IN, 0))[5], READ)

    def test_hello_does_not_clear(self):
        self.d.send(msg(HELLO, [1, 0]))
        self.bytes_equal(self.d.send(read(1, ANALOG_IN, 0)), error(1, READ, ANALOG_IN, 0, DEVICE_RESET))


class InformationTest(Base):
    def test_capability(self):
        channels = []
        for index in range(0, TOTAL, 7):
            n = min(7, TOTAL - index)
            r = self.d.send(msg(CAPABILITY, [2, 0, index]))
            self.assertEqual(len(r), 13 + 8 * n)
            self.bytes_equal(r[:12], [0xF0, 0, 0x40, 8, 2, CAPABILITY, 5 + 8 * n, 2, 0, TOTAL, index, 8])
            for i in range(12, len(r) - 1, 8):
                c = r[i:i + 8]
                exp = c[7] - 0x80 if c[7] >= 0x40 else c[7]
                channels.append('%x@%d:%d:%d:%d:%d' % (c[0] | (c[1] << 7), c[2], c[3], c[4],
                                                       c[5] | (c[6] << 7), exp))

        # flags: 16 = 外付けの入力、17 = 外付けの出力、8 = 内蔵の入力
        def pin(p):
            return ['102@%d:16:12:3300:0' % p, '100@%d:16:0:0:0' % p, '101@%d:16:0:0:0' % p,
                    '1000@%d:17:0:0:-2' % p, '1001@%d:17:0:0:-1' % p]
        self.assertEqual(channels, pin(0) + pin(1) + [
            '500@2:8:0:0:0', '500@3:8:0:0:0', '403@4:8:0:0:-3', '404@5:8:0:0:-2', '200@6:8:0:0:-3'])

    def test_channel_status(self):
        # 端子の 10 チャンネルは「不明」(00)、内蔵の 5 チャンネルは「利用可」(01)
        self.bytes_equal(self.d.send(msg(CHANNEL_STATUS, [3, 0])),
                         msg(CHANNEL_STATUS, [3, 0, 0, 0, TOTAL, 0, 0, 0, 0x14, 0x15]))

    def test_channel_electrical(self):
        def electrical(fid, port):
            return self.d.send(msg(CHANNEL_ELECTRICAL, [3, 0] + u14(fid) + [port]))
        self.bytes_equal(electrical(DIGITAL_IN_PU, 1),
                         msg(CHANNEL_ELECTRICAL, [3, 0] + u14(DIGITAL_IN_PU) + [1, 0x10] + u14(3300) + u28(45000)))
        self.bytes_equal(electrical(SERVO, 1), msg(CHANNEL_ELECTRICAL, [3, 0] + u14(SERVO) + [1, 0]))
        self.bytes_equal(electrical(0x0305, 0), error(3, CHANNEL_ELECTRICAL, 0x0305, 0, UNSUPPORTED_FUNCTION_ID))
        self.bytes_equal(electrical(BUTTON, 0), error(3, CHANNEL_ELECTRICAL, BUTTON, 0, BAD_PORT))
        self.assertEqual(self.d.log(), '')

    def test_strings(self):
        def text(command):
            return bytes(self.d.send(msg(command, u14(3)))[9:-1]).decode('ascii')
        self.assertEqual(text(MODEL_ID), 'education.s-link.m5-s-link.sticks3')
        self.assertEqual(text(DEVICE_ID), '0123456789AB')
        self.assertEqual(text(FIRMWARE_VERSION), '0.1.0')

    def test_port_names(self):
        names = []
        for port in range(7):
            r = self.d.send(msg(PORT_NAME, [4, 0, port]))
            self.bytes_equal(r[5:10], [PORT_NAME, len(r) - 8, 4, 0, port])
            body = r[10:-1]
            raw = bytes(body[i] | (body[i + 1] << 4) for i in range(0, len(body), 2))
            self.assertLessEqual(len(raw), 30)
            names.append(raw.decode('utf-8'))
        self.assertEqual(names, ['G9', 'G10', 'ボタンA', 'ボタンB', '加速度', '角速度', '電池の電圧'])
        self.bytes_equal(self.d.send(msg(PORT_NAME, [4, 0, 7])), error(4, PORT_NAME, NONE, 7, BAD_PORT))
        self.bytes_equal(self.d.send(msg(PORT_NAME, [4, 0, 0x7F])), error(4, PORT_NAME, NONE, 0x7F, BAD_PORT))


class ReadTest(Base):
    def test_analog(self):
        self.d.set('analog', 1, 1650)
        self.bytes_equal(self.d.send(read(5, ANALOG_IN, 1)), read_ok(5, ANALOG_IN, 1, u28(2048)))
        self.d.set('analog', 1, 3300)
        self.bytes_equal(self.d.send(read(5, ANALOG_IN, 1)), read_ok(5, ANALOG_IN, 1, u28(4095)))
        self.d.set('analog', 1, 5000)   # 上限でとめる
        self.bytes_equal(self.d.send(read(5, ANALOG_IN, 1)), read_ok(5, ANALOG_IN, 1, u28(4095)))
        self.assertEqual(self.d.state(1), 'input')

    def test_digital(self):
        self.d.set('digital', 0, 1)
        self.bytes_equal(self.d.send(read(5, DIGITAL_IN, 0)), read_ok(5, DIGITAL_IN, 0, [1]))
        self.assertEqual(self.d.log(), 'digitalRead G9')
        self.bytes_equal(self.d.send(read(5, DIGITAL_IN_PU, 0)), read_ok(5, DIGITAL_IN_PU, 0, [1]))
        self.assertEqual(self.d.log(), 'digitalRead(pull-up) G9')

    def test_buttons(self):
        self.d.set('button', 1, 1)
        self.bytes_equal(self.d.send(read(5, BUTTON, 2)), read_ok(5, BUTTON, 2, [0]))
        self.bytes_equal(self.d.send(read(5, BUTTON, 3)), read_ok(5, BUTTON, 3, [1]))

    def test_accel(self):
        self.d.set('accel', 1, -1, 0)
        r = self.d.send(read(5, ACCEL, 4))
        self.assertEqual(len(r), 13 + 12)
        self.assertEqual([from_s28(r[12:16]), from_s28(r[16:20]), from_s28(r[20:24])], [9807, -9807, 0])

    def test_gyro(self):
        self.d.set('gyro', 12.34, -250, 0)
        r = self.d.send(read(5, GYRO, 5))
        self.assertEqual([from_s28(r[12:16]), from_s28(r[16:20]), from_s28(r[20:24])], [1234, -25000, 0])

    def test_imu_failure(self):
        self.d.set('imu', 0)
        self.bytes_equal(self.d.send(read(5, ACCEL, 4)), error(5, READ, ACCEL, 4, MEASURE_FAILED))
        self.bytes_equal(self.d.send(read(5, GYRO, 5)), error(5, READ, GYRO, 5, MEASURE_FAILED))
        self.assertEqual(self.d.state(4), 'released')   # 失敗したときは状態を変えない

    def test_battery(self):
        self.d.set('battery', 3987)
        self.bytes_equal(self.d.send(read(5, VOLT, 6)), read_ok(5, VOLT, 6, s28(3987)))
        self.d.set('battery', -1)
        self.bytes_equal(self.d.send(read(5, VOLT, 6)), error(5, READ, VOLT, 6, MEASURE_FAILED))

    def test_errors(self):
        self.bytes_equal(self.d.send(read(5, 0x0305, 0)), error(5, READ, 0x0305, 0, UNSUPPORTED_FUNCTION_ID))
        self.bytes_equal(self.d.send(read(5, BUTTON, 0)), error(5, READ, BUTTON, 0, BAD_PORT))
        self.bytes_equal(self.d.send(read(5, ANALOG_IN, 0x7F)), error(5, READ, ANALOG_IN, 0x7F, BAD_PORT))
        self.bytes_equal(self.d.send(read(5, SERVO, 0)), error(5, READ, SERVO, 0, BAD_REQUEST))
        self.assertEqual(self.d.log(), '')


class WriteTest(Base):
    def test_servo(self):
        self.bytes_equal(self.d.send(write(6, SERVO, 0, u14(900))), ack(6, WRITE, SERVO, 0))
        self.d.send(write(6, SERVO, 0, u14(0)))
        self.d.send(write(6, SERVO, 0, u14(1800)))
        self.assertEqual(self.d.log(), 'servo G9 1500, servo G9 500, servo G9 2500')
        self.assertEqual(self.d.state(0), 'output')

    def test_level(self):
        self.bytes_equal(self.d.send(write(6, LEVEL, 1, u14(5000))), ack(6, WRITE, LEVEL, 1))
        self.d.send(write(6, LEVEL, 1, u14(10000)))
        self.d.send(write(6, LEVEL, 1, u14(0)))
        self.assertEqual(self.d.log(), 'pwm G10 2048, pwm G10 4095, pwm G10 0')

    def test_role_conflict(self):
        self.d.send(write(6, SERVO, 0, u14(900)))
        self.bytes_equal(self.d.send(read(5, ANALOG_IN, 0)), error(5, READ, ANALOG_IN, 0, ROLE_CONFLICT))
        self.assertEqual(self.d.state(0), 'output')
        self.assertEqual(self.d.send(read(5, ANALOG_IN, 1))[5], READ)   # ほかの端子は読める

    def test_last_write_wins(self):
        self.d.send(write(6, SERVO, 0, u14(900)))
        self.bytes_equal(self.d.send(write(6, LEVEL, 0, u14(5000))), ack(6, WRITE, LEVEL, 0))
        self.assertEqual(self.d.log(), 'servo G9 1500, pwm G9 2048')

    def test_rejected(self):
        cases = [
            (write(6, LEVEL, 0, u14(10001)), error(6, WRITE, LEVEL, 0, BAD_REQUEST)),        # 範囲外
            (write(6, SERVO, 0, u14(1801)), error(6, WRITE, SERVO, 0, BAD_REQUEST)),
            (write(6, SERVO, 0, [90, 0, 0]), error(6, WRITE, SERVO, 0, BAD_REQUEST)),        # 値が長い
            (write(6, SERVO, 0, [90]), error(6, WRITE, SERVO, 0, BAD_REQUEST)),              # 値が短い
            (write(6, SERVO, 0, []), error(6, WRITE, SERVO, 0, BAD_REQUEST)),                # 値がない
            (write(6, ANALOG_IN, 1, u14(1)), error(6, WRITE, ANALOG_IN, 1, BAD_REQUEST)),    # 入力機能
            (write(6, MOTOR, 0, s28(0)), error(6, WRITE, MOTOR, 0, UNSUPPORTED_FUNCTION_ID)),
            (write(6, SERVO, 2, u14(900)), error(6, WRITE, SERVO, 2, BAD_PORT)),
        ]
        for request, expected in cases:
            self.bytes_equal(self.d.send(request), expected)
        self.assertEqual(self.d.log(), '')              # 退けた WRITE では端子を動かさない
        self.assertEqual(self.d.state(0), 'released')   # 状態も変えない

    def test_port_release(self):
        self.d.send(write(6, SERVO, 0, u14(900)))
        self.d.log()
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [7, 0, 0])), ack(7, PORT_RELEASE, NONE, 0))
        self.assertEqual(self.d.log(), 'release G9')
        self.assertEqual(self.d.state(0), 'released')
        self.assertEqual(self.d.send(read(5, ANALOG_IN, 0))[5], READ)
        # 解放状態でも、内蔵センサーでも成功する
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [7, 0, 1])), ack(7, PORT_RELEASE, NONE, 1))
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [7, 0, 4])), ack(7, PORT_RELEASE, NONE, 4))
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [7, 0, 7])), error(7, PORT_RELEASE, NONE, 7, BAD_PORT))
        self.bytes_equal(self.d.send(msg(PORT_RELEASE, [7, 0, 0x7F])),
                         error(7, PORT_RELEASE, NONE, 0x7F, BAD_PORT))

    def test_input_to_output(self):
        self.d.send(read(5, DIGITAL_IN_PU, 1))
        self.assertEqual(self.d.state(1), 'input')
        self.bytes_equal(self.d.send(write(6, LEVEL, 1, u14(10000))), ack(6, WRITE, LEVEL, 1))
        self.assertEqual(self.d.state(1), 'output')


class LinkTimeoutTest(Base):
    """通信が途絶えたとき（§8）。"""

    def setUp(self):
        super().setUp()
        self.d.send(write(1, SERVO, 0, u14(450)))
        self.d.send(write(1, LEVEL, 1, u14(10000)))
        self.d.log()

    def test_release_after_2_seconds(self):
        self.d.idle(1900)
        self.assertEqual(self.d.log(), '')
        self.assertTrue(self.d.alive())
        self.bytes_equal(self.d.send(msg(KEEPALIVE, u14(2))), msg(KEEPALIVE, u14(2)))
        self.d.idle(1900)
        self.assertEqual(self.d.log(), '')
        self.bytes_equal(self.d.idle(100), [])            # ACK などは送らない
        self.assertEqual(self.d.log(), 'release G9, release G10')
        self.assertFalse(self.d.alive())
        self.assertEqual(self.d.state(0), 'released')
        # 解放後は入力に使え、CAPABILITY の読み直しも要らない
        self.assertEqual(self.d.send(read(3, ANALOG_IN, 0))[5], READ)
        self.bytes_equal(self.d.send(write(4, SERVO, 0, u14(450))), ack(4, WRITE, SERVO, 0))

    def test_inputs_are_kept(self):
        self.d.send(read(1, BUTTON, 2))
        self.d.idle(3000)
        self.assertEqual(self.d.state(2), 'input')

    def test_malformed_does_not_refresh(self):
        for _ in range(30):
            self.d.idle(100)
            self.d.send('F0 00 40 08 02 00 03 01 00 F7')   # 長さが不正
        self.assertEqual(self.d.log(), 'release G9, release G10')

    def test_discarded_does_not_refresh(self):
        for _ in range(30):
            self.d.idle(100)
            self.d.send(ack(1, WRITE, LEVEL, 0))           # デバイス送信専用（判定順 1）
            self.d.send('F0 00 40 09 02 00 02 01 00 F7')   # S-LiNK 以外
        self.assertEqual(self.d.log(), 'release G9, release G10')

    def test_errors_refresh(self):
        """ERROR を返すリクエストでも、形式が整っていれば監視時間を更新する。"""
        requests = [
            write(4, SERVO, 0, u14(9999)),                 # 値域違反
            msg(0x30, u14(8)),                             # 未対応のコマンド
            msg(READ, [1, 0, 2]),                          # 必須フィールドの不足
            read(5, 0x0305, 0),                            # 未対応の機能
        ]
        for request in requests:
            for _ in range(30):
                self.d.idle(100)
                self.assertEqual(self.d.send(request)[5], 0x0A)
            self.assertEqual(self.d.log(), '')


if __name__ == '__main__':
    unittest.main()
