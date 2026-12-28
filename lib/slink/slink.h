// S-LiNK 2.0 デバイス側のプロトコル処理（機種に依存しない部分）。
//
// 規格: s-link-spec の「S-LiNK 2.0 規格書」「機能表」文書の版 0.6。
// コメント中の「§」は規格書の箇条番号。
//
//   メッセージ: F0 00 40 08 02 <コマンド> <payload_length> <ペイロード...> F7
//
// Arduino にも ESP32 にも依存しない。パソコンでもコンパイルでき、tests/ の試験は
// この同じコードを模擬の機器につないで確かめる。
//
// 実装するコマンド: HELLO / MODEL_ID / DEVICE_ID / FIRMWARE_VERSION / CAPABILITY /
//   CHANNEL_STATUS / CHANNEL_ELECTRICAL / PORT_NAME / KEEPALIVE / READ / WRITE /
//   PORT_RELEASE と、応答の ACK / ERROR。
// 実装しないもの: 入力値の変化通知（INPUT_SUBSCRIBE / INPUT_UNSUBSCRIBE には
//   UNSUPPORTED_COMMAND を返す）と PENDING（すべて 100 ms 以内に応答する前提）。
//
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace slink {

// --- 規格の版 ---------------------------------------------------------------
const uint8_t VERSION_MINOR = 2;
const uint16_t FUNCTION_TABLE_REVISION = 1;

// --- コマンド番号（§5.1）----------------------------------------------------
const uint8_t CMD_HELLO = 0x00;
const uint8_t CMD_MODEL_ID = 0x01;
const uint8_t CMD_DEVICE_ID = 0x02;
const uint8_t CMD_FIRMWARE_VERSION = 0x03;
const uint8_t CMD_CAPABILITY = 0x04;
const uint8_t CMD_CHANNEL_STATUS = 0x05;
const uint8_t CMD_CHANNEL_ELECTRICAL = 0x06;
const uint8_t CMD_PORT_NAME = 0x07;
const uint8_t CMD_KEEPALIVE = 0x08;
const uint8_t CMD_ACK = 0x09;
const uint8_t CMD_ERROR = 0x0A;
const uint8_t CMD_PENDING = 0x0B;
const uint8_t CMD_READ = 0x10;
const uint8_t CMD_INPUT_SUBSCRIBE = 0x11;
const uint8_t CMD_INPUT_UNSUBSCRIBE = 0x12;
const uint8_t CMD_INPUT_EVENT = 0x13;
const uint8_t CMD_WRITE = 0x20;
const uint8_t CMD_PORT_RELEASE = 0x21;

// --- エラーコード（§5.14）---------------------------------------------------
enum Error {
    OK = 0x00,  // エラーなし（メッセージには現れない）
    BAD_REQUEST = 0x01,
    UNSUPPORTED_FUNCTION_ID = 0x02,
    BAD_PORT = 0x03,
    NOT_PRESENT = 0x04,
    MEASURE_FAILED = 0x05,
    ROLE_CONFLICT = 0x06,
    BUSY = 0x07,
    DEVICE_RESET = 0x08,
    UNSUPPORTED_COMMAND = 0x09,
    CANCELLED = 0x0A,
    CHANNEL_DISABLED = 0x0B,
};

const uint16_t FID_NONE = 0x3FFF;  // function_id「該当なし」
const uint8_t PORT_NONE = 0x7F;    // port「該当なし」
const size_t MAX_PAYLOAD = 66;
const size_t DESCRIPTOR_BYTES = 8;
const size_t MAX_DESCRIPTORS = (MAX_PAYLOAD - 5) / DESCRIPTOR_BYTES;  // 7
const uint32_t LINK_TIMEOUT_MS = 2000;  // §8

// --- 機能番号（機能表から、よく使うもの）--------------------------------------
const uint16_t FID_DIGITAL_IN = 0x0100;
const uint16_t FID_DIGITAL_IN_PU = 0x0101;
const uint16_t FID_ANALOG_IN = 0x0102;
const uint16_t FID_VOLT = 0x0200;
const uint16_t FID_TEMP = 0x0304;
const uint16_t FID_ACCEL = 0x0403;
const uint16_t FID_GYRO = 0x0404;
const uint16_t FID_BUTTON = 0x0500;
const uint16_t FID_LEVEL = 0x1000;
const uint16_t FID_SERVO = 0x1001;
const uint16_t FID_VOLT_OUT = 0x1002;
const uint16_t FID_RELAY = 0x1003;
const uint16_t FID_MOTOR = 0x1004;
const uint16_t FID_PUMP = 0x1005;
const uint16_t FID_FAN = 0x1006;
const uint16_t FID_VIBRATOR = 0x1007;
const uint16_t FID_ELECTROMAG = 0x1008;
const uint16_t FID_SOLENOID = 0x1009;
const uint16_t FID_STEPPER = 0x100A;
const uint16_t FID_RGB = 0x100B;
const uint16_t FID_HEATER = 0x100C;

// --- flags（§5.8）-----------------------------------------------------------
const uint8_t FLAG_OUTPUT = 0x01;         // bit0: 出力
const uint8_t FLAG_ON_OFF_ONLY = 0x04;    // bit2: 0 と最大値だけを受け付ける
const uint8_t FLAG_BUILTIN = 0x08;        // bit4-3 = 01: 内蔵
const uint8_t FLAG_EXTERNAL = 0x10;       // bit4-3 = 10: 外付け
const uint8_t FLAG_NON_NEGATIVE = 0x20;   // bit5: 符号付きの欄に 0 以上だけ

// チャンネル（CAPABILITY のディスクリプター 1 個分）
struct Channel {
    uint16_t functionId;
    uint8_t port;
    uint8_t flags;
    uint8_t bits;          // A/D の分解能。該当なしは 0
    uint16_t referenceMv;  // A/D の基準電圧。該当なしは 0
    int8_t exponent;       // 値 × 10^exponent が物理量
};

// 利用状況（§5.9）
enum ChannelStatus {
    STATUS_UNKNOWN = 0,
    STATUS_AVAILABLE = 1,
    STATUS_NOT_CONNECTED = 2,
    STATUS_DISABLED = 3,
};

// 割り当て先の状態（§7）
enum PortState {
    RELEASED = 0,
    INPUT_STATE = 1,
    OUTPUT_STATE = 2,
};

// 信号端子の電気特性（§5.10）。mask に、値を入れた項目のビットを立てる
struct Electrical {
    uint8_t mask;
    int32_t inputMinMv, inputMaxMv;    // bit0
    int32_t outputMinMv, outputMaxMv;  // bit1
    uint32_t sourceMaxMa;              // bit2
    uint32_t sinkMaxMa;                // bit3
    uint16_t pullMv;                   // bit4
    uint32_t pullOhm;                  // bit4
    Electrical();
};

// 送るペイロードを組み立てる（§4.3 の符号化）
class Payload {
public:
    Payload() : length_(0), overflow_(false) {}
    void u7(uint32_t v);
    void s7(int32_t v);
    void u14(uint32_t v);
    void u28(uint32_t v);
    void s28(int32_t v);   // 範囲外は端の値にする
    void ascii(const char *s);
    void text(const char *utf8);
    const uint8_t *data() const { return buffer_; }
    size_t length() const { return length_; }
    bool overflow() const { return overflow_; }

private:
    uint8_t buffer_[MAX_PAYLOAD];
    size_t length_;
    bool overflow_;
};

// WRITE の値（機能表の payload の欄を、送信順に復元したもの）
struct WriteValue {
    int32_t field[4];
    uint8_t count;
};

// 機器ごとの部分。機種の実装が、これを継承する。
class Board {
public:
    virtual ~Board() {}

    // チャンネル一覧。接続中は変えない（capability_revision は 0 のまま）
    virtual size_t channelCount() const = 0;
    virtual const Channel &channel(size_t index) const = 0;

    // 任意コマンドを実装しているか。実装しないコマンドには UNSUPPORTED_COMMAND を返す
    virtual bool supports(uint8_t command) const { (void)command; return true; }

    // 文字列。ASCII（0x20-0x7E）で 1〜64 byte
    virtual const char *modelId() const = 0;
    virtual const char *deviceId() const = 0;
    virtual const char *firmwareVersion() const = 0;

    // 割り当て先の名前。UTF-8 で 30 byte 以内
    virtual const char *portName(uint8_t port) const { (void)port; return ""; }
    virtual ChannelStatus status(size_t index) const;
    virtual void electrical(size_t index, Electrical &e) const { (void)index; (void)e; }

    // 値を読み、out に値の部分だけを積む。失敗は NOT_PRESENT / MEASURE_FAILED などで返す
    virtual Error read(size_t index, Payload &out) = 0;
    // 出力を駆動する。値の長さと値域は、呼ぶ前に確認ずみ
    virtual Error write(size_t index, const WriteValue &value) = 0;
    // 駆動を止め、端子を高インピーダンスに戻す
    virtual void release(uint8_t port) = 0;

    virtual uint32_t millis() = 0;
    // 1 メッセージ分のバイト列（F0 〜 F7）を送る
    virtual void send(const uint8_t *bytes, size_t length) = 0;
};

class Device {
public:
    explicit Device(Board &board);

    // 受信した MIDI のバイト列を渡す。USB の受信単位を SysEx の境界とみなさない（§4.4）
    void receive(uint8_t byte);
    void receive(const uint8_t *bytes, size_t length);

    // 通信途絶の監視（§8）。くり返し呼ぶ
    void poll();
    // 出力状態の割り当て先を解放する。USB の切断・サスペンドを検出したときにも呼べる（§9 の 28）
    void releaseOutputs();
    // 切断時に、組み立て途中の受信データを捨てる（§5.14.1）
    void resetReceiver();

    PortState portState(uint8_t port) const;
    bool capabilityRead() const { return capabilityRead_; }
    // 形式の整ったリクエストを 2 秒以内に受けているか
    bool linkAlive();

private:
    Board &board_;

    // 受信バッファ: off 1（Manufacturer ID の先頭）から F7 の直前まで
    //   添字 0-2 = 00 40 08、3 = Protocol ID、4 = コマンド、5 = payload_length、6- = ペイロード
    static const size_t RX_HEADER = 6;
    static const size_t RX_MAX = RX_HEADER + MAX_PAYLOAD;
    uint8_t rx_[RX_MAX];
    size_t rxLength_;
    bool rxOverflow_;
    bool inSysex_;

    uint8_t tid0_, tid1_;        // 受信中リクエストの transaction_id（そのまま返す）
    bool capabilityRead_;        // 起動後、CAPABILITY(index = 0) に正常レスポンスを返したか
    bool everReceived_;
    uint32_t lastRequestTime_;
    uint8_t portState_[PORT_NONE];

    void processMessage();
    void touch();
    void begin(Payload &p) const;
    void sendMessage(uint8_t command, const Payload &p);
    void sendError(uint8_t command, uint16_t functionId, uint8_t port, Error code);
    void sendAck(uint8_t command, uint16_t functionId, uint8_t port);
    void sendText(uint8_t command, const char *s);

    // (function_id, port) のチャンネルの位置。-1 = 機能番号がどこにもない、-2 = その組がない
    int findChannel(uint16_t functionId, uint8_t port) const;
    bool hasPort(uint8_t port) const;

    void handleCapability(uint8_t index);
    void handleChannelStatus();
    void handleChannelElectrical(uint16_t functionId, uint8_t port);
    void handlePortName(uint8_t port);
    void handleRead(uint16_t functionId, uint8_t port);
    void handleWrite(uint16_t functionId, uint8_t port, const uint8_t *value, size_t length);
    void handlePortRelease(uint8_t port);
};

// WRITE の値を、機能表の定義で復元して確かめる（§5.18、§6.3）。
// 長さ・値域・flags の bit2 / bit5 に合わなければ BAD_REQUEST。
// 機能表にない出力機能（非公式の番号など）には対応していない。BAD_REQUEST にする。
Error decodeWrite(const Channel &channel, const uint8_t *value, size_t length, WriteValue &out);

}  // namespace slink
