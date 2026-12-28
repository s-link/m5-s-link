// S-LiNK 2.0 デバイス側のプロトコル処理。説明は slink.h。
// SPDX-License-Identifier: Apache-2.0
#include "slink.h"

namespace slink {

// --- 符号化（§4.3）-----------------------------------------------------------

Electrical::Electrical()
    : mask(0), inputMinMv(0), inputMaxMv(0), outputMinMv(0), outputMaxMv(0),
      sourceMaxMa(0), sinkMaxMa(0), pullMv(0), pullOhm(0) {}

void Payload::u7(uint32_t v) {
    if (length_ < MAX_PAYLOAD) buffer_[length_++] = (uint8_t)(v & 0x7F);
    else overflow_ = true;
}

void Payload::s7(int32_t v) {
    if (v > 63) v = 63;
    if (v < -64) v = -64;
    u7((uint32_t)(v < 0 ? v + 0x80 : v));
}

void Payload::u14(uint32_t v) {
    u7(v);
    u7(v >> 7);
}

void Payload::u28(uint32_t v) {
    if (v > 0x0FFFFFFFu) v = 0x0FFFFFFFu;
    u7(v);
    u7(v >> 7);
    u7(v >> 14);
    u7(v >> 21);
}

void Payload::s28(int32_t v) {
    if (v > 134217727) v = 134217727;
    if (v < -134217727 - 1) v = -134217727 - 1;
    u28((uint32_t)(v < 0 ? v + 0x10000000 : v));
}

void Payload::ascii(const char *s) {
    for (; *s; s++) u7((uint8_t)*s);
}

void Payload::text(const char *utf8) {
    for (; *utf8; utf8++) {
        uint8_t b = (uint8_t)*utf8;
        u7(b & 0x0F);  // 下位 4 bit を先に
        u7(b >> 4);
    }
}

static uint32_t getU14(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 7); }

static int32_t getS28(const uint8_t *p) {
    int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 7) | ((uint32_t)p[2] << 14) |
                          ((uint32_t)p[3] << 21));
    return v >= 0x8000000 ? v - 0x10000000 : v;
}

// --- WRITE の値（§5.18、§6.3、機能表）----------------------------------------

// base × 10^(-exponent) を返す。機能表の説明欄が定める範囲（物理量）を、送受信する整数に直す。
// 例: 100 %、exponent = -2 → 10000
static int64_t scaled(int32_t base, int8_t exponent) {
    int64_t v = base;
    for (int e = exponent; e < 0; e++) v *= 10;
    for (int e = exponent; e > 0; e--) v /= 10;
    return v;
}

Error decodeWrite(const Channel &channel, const uint8_t *value, size_t length, WriteValue &out) {
    out.count = 0;
    bool isSigned = false;      // 先頭の欄が符号付きか
    bool hasRange = false;      // 機能表の説明欄が有効範囲を定めているか
    int32_t rangeMax = 0;       // その上限（物理量）。符号付きの機能では下限は −rangeMax
    switch (channel.functionId) {
    case FID_LEVEL:
    case FID_PUMP:
    case FID_FAN:
    case FID_VIBRATOR:
    case FID_ELECTROMAG:
        if (length != 2) return BAD_REQUEST;
        out.field[0] = (int32_t)getU14(value);
        out.count = 1;
        hasRange = true;
        rangeMax = 100;
        break;
    case FID_SERVO:
        if (length != 2) return BAD_REQUEST;
        out.field[0] = (int32_t)getU14(value);
        out.count = 1;
        hasRange = true;
        rangeMax = 180;
        break;
    case FID_MOTOR:
    case FID_HEATER:
        if (length != 4) return BAD_REQUEST;
        out.field[0] = getS28(value);
        out.count = 1;
        isSigned = true;
        hasRange = true;
        rangeMax = 100;
        break;
    case FID_VOLT_OUT:
        if (length != 4) return BAD_REQUEST;
        out.field[0] = getS28(value);
        out.count = 1;
        isSigned = true;
        break;
    case FID_RELAY:
    case FID_SOLENOID:
        if (length != 1) return BAD_REQUEST;
        if (value[0] > 1) return BAD_REQUEST;  // boolean は 0 と 1
        out.field[0] = value[0];
        out.count = 1;
        return OK;
    case FID_STEPPER:  // angle S28 / speed U14
        if (length != 6) return BAD_REQUEST;
        out.field[0] = getS28(value);
        out.field[1] = (int32_t)getU14(value + 4);
        out.count = 2;
        isSigned = true;
        break;
    case FID_RGB:  // index U14 / r / g / b U7
        if (length != 5) return BAD_REQUEST;
        out.field[0] = (int32_t)getU14(value);
        out.field[1] = value[2];
        out.field[2] = value[3];
        out.field[3] = value[4];
        out.count = 4;
        return OK;
    default:
        return BAD_REQUEST;
    }

    int64_t v = out.field[0];
    if (isSigned && (channel.flags & FLAG_NON_NEGATIVE) && v < 0) return BAD_REQUEST;
    if (hasRange) {
        int64_t max = scaled(rangeMax, channel.exponent);
        int64_t min = isSigned ? -max : 0;
        if (v < min || v > max) return BAD_REQUEST;  // 丸めず、範囲外は退ける
        if ((channel.flags & FLAG_ON_OFF_ONLY) && v != 0 && v != max) return BAD_REQUEST;
    }
    return OK;
}

// --- Board の既定 -----------------------------------------------------------

ChannelStatus Board::status(size_t index) const {
    // 内蔵のチャンネルは「利用可」、端子は接続先を識別できないので「不明」
    return (channel(index).flags & FLAG_BUILTIN) ? STATUS_AVAILABLE : STATUS_UNKNOWN;
}

// --- Device -----------------------------------------------------------------

Device::Device(Board &board)
    : board_(board), rxLength_(0), rxOverflow_(false), inSysex_(false), tid0_(0), tid1_(0),
      capabilityRead_(false), everReceived_(false), lastRequestTime_(0) {
    for (size_t i = 0; i < PORT_NONE; i++) portState_[i] = RELEASED;
}

void Device::receive(const uint8_t *bytes, size_t length) {
    for (size_t i = 0; i < length; i++) receive(bytes[i]);
}

// 受信 1 byte の処理（§4.4 の受信手順 1-2 と、SysEx の途中のステータスの扱い）
void Device::receive(uint8_t b) {
    if (b >= 0xF8) return;  // System Real Time は位置も長さも変えない
    if (b == 0xF0) {
        inSysex_ = true;
        rxLength_ = 0;
        rxOverflow_ = false;
        return;
    }
    if (!inSysex_) return;  // S-LiNK 以外の MIDI メッセージは読み飛ばす
    if (b == 0xF7) {
        inSysex_ = false;
        processMessage();
        return;
    }
    if (b & 0x80) {  // ほかのステータス: 途中の SysEx は応答せず破棄（§5.14.1）
        inSysex_ = false;
        return;
    }
    if (rxLength_ < RX_MAX) rx_[rxLength_++] = b;
    else rxOverflow_ = true;  // 上限超過。以後は蓄積せず F7 まで読み捨てる
}

void Device::resetReceiver() {
    inSysex_ = false;
    rxLength_ = 0;
    rxOverflow_ = false;
}

void Device::touch() {
    lastRequestTime_ = board_.millis();
    everReceived_ = true;
}

bool Device::linkAlive() {
    return everReceived_ && (uint32_t)(board_.millis() - lastRequestTime_) < LINK_TIMEOUT_MS;
}

void Device::poll() {
    // 形式の整ったリクエストが 2 秒途絶えたら、出力状態の割り当て先を解放する（§8）
    if ((uint32_t)(board_.millis() - lastRequestTime_) >= LINK_TIMEOUT_MS) releaseOutputs();
}

void Device::releaseOutputs() {
    for (uint8_t p = 0; p < PORT_NONE; p++) {
        if (portState_[p] == OUTPUT_STATE) {
            board_.release(p);
            portState_[p] = RELEASED;
        }
    }
}

PortState Device::portState(uint8_t port) const {
    return port < PORT_NONE ? (PortState)portState_[port] : RELEASED;
}

// --- 送信 -------------------------------------------------------------------

void Device::begin(Payload &p) const {
    p.u7(tid0_);
    p.u7(tid1_);
}

void Device::sendMessage(uint8_t command, const Payload &p) {
    uint8_t message[8 + MAX_PAYLOAD];
    size_t n = p.length();
    message[0] = 0xF0;
    message[1] = 0x00;
    message[2] = 0x40;
    message[3] = 0x08;
    message[4] = 0x02;
    message[5] = command;
    message[6] = (uint8_t)n;
    for (size_t i = 0; i < n; i++) message[7 + i] = p.data()[i];
    message[7 + n] = 0xF7;
    board_.send(message, n + 8);
}

void Device::sendError(uint8_t command, uint16_t functionId, uint8_t port, Error code) {
    Payload p;
    begin(p);
    p.u7(command);
    p.u14(functionId);
    p.u7(port);
    p.u7((uint32_t)code);
    sendMessage(CMD_ERROR, p);
}

void Device::sendAck(uint8_t command, uint16_t functionId, uint8_t port) {
    Payload p;
    begin(p);
    p.u7(command);
    p.u14(functionId);
    p.u7(port);
    sendMessage(CMD_ACK, p);
}

void Device::sendText(uint8_t command, const char *s) {
    Payload p;
    begin(p);
    p.ascii(s);
    sendMessage(command, p);
}

// --- チャンネルの検索 --------------------------------------------------------

int Device::findChannel(uint16_t functionId, uint8_t port) const {
    bool known = false;
    size_t total = board_.channelCount();
    for (size_t i = 0; i < total; i++) {
        const Channel &c = board_.channel(i);
        if (c.functionId == functionId) {
            if (c.port == port) return (int)i;
            known = true;
        }
    }
    return known ? -2 : -1;
}

bool Device::hasPort(uint8_t port) const {
    size_t total = board_.channelCount();
    for (size_t i = 0; i < total; i++) {
        if (board_.channel(i).port == port) return true;
    }
    return false;
}

// --- 各コマンド --------------------------------------------------------------

void Device::handleCapability(uint8_t index) {
    size_t total = board_.channelCount();
    if (total > 127) total = 127;
    // total = 0 では index = 0 に限り、ディスクリプター 0 個で応答する（§5.8）
    if (index >= total && !(total == 0 && index == 0)) {
        sendError(CMD_CAPABILITY, FID_NONE, PORT_NONE, BAD_REQUEST);
        return;
    }
    size_t n = total - index;
    if (n > MAX_DESCRIPTORS) n = MAX_DESCRIPTORS;
    Payload p;
    begin(p);
    p.u7((uint32_t)total);
    p.u7(index);
    p.u7(DESCRIPTOR_BYTES);
    for (size_t i = index; i < index + n; i++) {
        const Channel &c = board_.channel(i);
        p.u14(c.functionId);
        p.u7(c.port);
        p.u7(c.flags);
        p.u7(c.bits);
        p.u14(c.referenceMv);
        p.s7(c.exponent);
    }
    sendMessage(CMD_CAPABILITY, p);
    if (index == 0) capabilityRead_ = true;
}

// 利用状況（§5.9）。一覧は固定なので capability_revision は 0 のまま
void Device::handleChannelStatus() {
    if (!capabilityRead_) {
        sendError(CMD_CHANNEL_STATUS, FID_NONE, PORT_NONE, DEVICE_RESET);
        return;
    }
    size_t total = board_.channelCount();
    if (total > 127) total = 127;
    Payload p;
    begin(p);
    p.u14(0);
    p.u7((uint32_t)total);
    for (size_t i = 0; i < total; i += 3) {
        uint32_t b = 0;
        for (size_t j = 0; j < 3 && i + j < total; j++) {
            b |= ((uint32_t)board_.status(i + j) & 0x03) << (j * 2);
        }
        p.u7(b);
    }
    sendMessage(CMD_CHANNEL_STATUS, p);
}

// 信号端子の電気特性（§5.10）。端子の設定や駆動は変えない
void Device::handleChannelElectrical(uint16_t functionId, uint8_t port) {
    int ch = findChannel(functionId, port);
    if (ch == -1) {
        sendError(CMD_CHANNEL_ELECTRICAL, functionId, port, UNSUPPORTED_FUNCTION_ID);
        return;
    }
    if (ch == -2) {
        sendError(CMD_CHANNEL_ELECTRICAL, functionId, port, BAD_PORT);
        return;
    }
    Electrical e;
    board_.electrical((size_t)ch, e);
    Payload p;
    begin(p);
    p.u14(functionId);
    p.u7(port);
    p.u7(e.mask & 0x1F);
    if (e.mask & 0x01) { p.s28(e.inputMinMv); p.s28(e.inputMaxMv); }
    if (e.mask & 0x02) { p.s28(e.outputMinMv); p.s28(e.outputMaxMv); }
    if (e.mask & 0x04) p.u28(e.sourceMaxMa);
    if (e.mask & 0x08) p.u28(e.sinkMaxMa);
    if (e.mask & 0x10) { p.u14(e.pullMv); p.u28(e.pullOhm); }
    sendMessage(CMD_CHANNEL_ELECTRICAL, p);
}

void Device::handlePortName(uint8_t port) {
    if (!hasPort(port)) {
        sendError(CMD_PORT_NAME, FID_NONE, port, BAD_PORT);
        return;
    }
    Payload p;
    begin(p);
    p.u7(port);
    p.text(board_.portName(port));
    sendMessage(CMD_PORT_NAME, p);
}

void Device::handleRead(uint16_t functionId, uint8_t port) {
    if (!capabilityRead_) {
        sendError(CMD_READ, functionId, port, DEVICE_RESET);
        return;
    }
    int ch = findChannel(functionId, port);
    if (ch == -1) {
        sendError(CMD_READ, functionId, port, UNSUPPORTED_FUNCTION_ID);
        return;
    }
    if (ch == -2) {
        sendError(CMD_READ, functionId, port, BAD_PORT);
        return;
    }
    if (board_.channel((size_t)ch).flags & FLAG_OUTPUT) {
        sendError(CMD_READ, functionId, port, BAD_REQUEST);  // 出力機能への READ
        return;
    }
    if (portState_[port] == OUTPUT_STATE) {
        sendError(CMD_READ, functionId, port, ROLE_CONFLICT);
        return;
    }
    Payload p;
    begin(p);
    p.u14(functionId);
    p.u7(port);
    Error e = board_.read((size_t)ch, p);
    if (e != OK) {
        sendError(CMD_READ, functionId, port, e);  // 失敗したときは状態を変えない（§7.1）
        return;
    }
    portState_[port] = INPUT_STATE;
    sendMessage(CMD_READ, p);
}

void Device::handleWrite(uint16_t functionId, uint8_t port, const uint8_t *value, size_t length) {
    if (!capabilityRead_) {
        sendError(CMD_WRITE, functionId, port, DEVICE_RESET);
        return;
    }
    int ch = findChannel(functionId, port);
    if (ch == -1) {
        sendError(CMD_WRITE, functionId, port, UNSUPPORTED_FUNCTION_ID);
        return;
    }
    if (ch == -2) {
        sendError(CMD_WRITE, functionId, port, BAD_PORT);
        return;
    }
    const Channel &c = board_.channel((size_t)ch);
    if (!(c.flags & FLAG_OUTPUT)) {
        sendError(CMD_WRITE, functionId, port, BAD_REQUEST);  // 入力機能への WRITE
        return;
    }
    WriteValue v;
    Error e = decodeWrite(c, value, length, v);
    if (e == OK) e = board_.write((size_t)ch, v);
    if (e != OK) {
        sendError(CMD_WRITE, functionId, port, e);
        return;
    }
    portState_[port] = OUTPUT_STATE;
    sendAck(CMD_WRITE, functionId, port);
}

void Device::handlePortRelease(uint8_t port) {
    if (!capabilityRead_) {
        sendError(CMD_PORT_RELEASE, FID_NONE, port, DEVICE_RESET);
        return;
    }
    if (!hasPort(port)) {
        sendError(CMD_PORT_RELEASE, FID_NONE, port, BAD_PORT);
        return;
    }
    if (portState_[port] != RELEASED) {
        board_.release(port);
        portState_[port] = RELEASED;
    }
    sendAck(CMD_PORT_RELEASE, FID_NONE, port);
}

// --- 1 メッセージの処理 ------------------------------------------------------

static bool isDeviceOnlyCommand(uint8_t cmd) {
    return cmd == CMD_ACK || cmd == CMD_ERROR || cmd == CMD_PENDING || cmd == CMD_INPUT_EVENT;
}

// F7 まで受信した 1 メッセージを処理する（§4.4 の受信手順 3-4、§5.14.2 の判定順）
void Device::processMessage() {
    // Manufacturer ID と Protocol ID が違うものは、S-LiNK 2.0 として扱わない
    if (rxLength_ < 4) return;
    if (rx_[0] != 0x00 || rx_[1] != 0x40 || rx_[2] != 0x08) return;
    if (rx_[3] != 0x02) return;
    if (rxLength_ < 5) return;
    const uint8_t cmd = rx_[4];
    // 実際のペイロード長。長さフィールドがなければ負
    const int length = (int)rxLength_ - (int)RX_HEADER;
    if (length >= 2) {
        tid0_ = rx_[RX_HEADER];
        tid1_ = rx_[RX_HEADER + 1];
    }

    // 長さが不正（§5.14.1）。transaction_id を読み取れるリクエストにだけ BAD_REQUEST を返す。
    // transaction_id より後ろの byte は解釈しない。監視時間は更新しない
    if (rxOverflow_ || length < 0 || rx_[5] > MAX_PAYLOAD || (int)rx_[5] != length) {
        if (!isDeviceOnlyCommand(cmd) && length >= 2) {
            sendError(cmd, FID_NONE, PORT_NONE, BAD_REQUEST);
        }
        return;
    }
    // 判定順 1: デバイス送信専用のコマンドと、transaction_id を読み取れない短いメッセージは破棄
    if (isDeviceOnlyCommand(cmd) || length < 2) return;

    // ここから先は「形式の整ったリクエスト」。ERROR を返す場合も監視時間を更新する（§8）
    touch();

    // 判定順 2: 未対応のコマンド。ペイロードは解釈しない
    const bool known = cmd == CMD_HELLO || cmd == CMD_MODEL_ID || cmd == CMD_DEVICE_ID ||
                       cmd == CMD_FIRMWARE_VERSION || cmd == CMD_CAPABILITY ||
                       cmd == CMD_CHANNEL_STATUS || cmd == CMD_CHANNEL_ELECTRICAL ||
                       cmd == CMD_PORT_NAME || cmd == CMD_KEEPALIVE || cmd == CMD_READ ||
                       cmd == CMD_WRITE || cmd == CMD_PORT_RELEASE;
    const bool required = cmd == CMD_HELLO || cmd == CMD_CAPABILITY;
    if (!known || (!required && !board_.supports(cmd))) {
        sendError(cmd, FID_NONE, PORT_NONE, UNSUPPORTED_COMMAND);
        return;
    }

    // 判定順 3: 必須フィールドが足りない
    int need = 2;
    const bool hasFunction = cmd == CMD_READ || cmd == CMD_WRITE || cmd == CMD_CHANNEL_ELECTRICAL;
    if (cmd == CMD_CAPABILITY || cmd == CMD_PORT_NAME || cmd == CMD_PORT_RELEASE) need = 3;
    else if (hasFunction) need = 5;
    if (length < need) {
        // 機能番号の 2 byte が届いていれば、それを返す。port は「該当なし」（§5.14）
        uint16_t fid = FID_NONE;
        if (hasFunction && length >= 4) fid = (uint16_t)getU14(rx_ + RX_HEADER + 2);
        sendError(cmd, fid, PORT_NONE, BAD_REQUEST);
        return;
    }

    // 定義より長いリクエストは、後ろの byte を読み飛ばす（§5.14.2）。WRITE だけは、
    // port の後ろをすべて値として扱う
    const uint8_t a = rx_[RX_HEADER + 2];  // 3 番目の byte（index / port / function_id の下位）
    switch (cmd) {
    case CMD_HELLO: {
        Payload p;
        begin(p);
        p.u7(VERSION_MINOR);
        p.u14(FUNCTION_TABLE_REVISION);
        sendMessage(CMD_HELLO, p);
        break;
    }
    case CMD_MODEL_ID:
        sendText(CMD_MODEL_ID, board_.modelId());
        break;
    case CMD_DEVICE_ID:
        sendText(CMD_DEVICE_ID, board_.deviceId());
        break;
    case CMD_FIRMWARE_VERSION:
        sendText(CMD_FIRMWARE_VERSION, board_.firmwareVersion());
        break;
    case CMD_CAPABILITY:
        handleCapability(a);
        break;
    case CMD_CHANNEL_STATUS:
        handleChannelStatus();
        break;
    case CMD_PORT_NAME:
        handlePortName(a);
        break;
    case CMD_KEEPALIVE: {
        Payload p;
        begin(p);
        sendMessage(CMD_KEEPALIVE, p);
        break;
    }
    case CMD_PORT_RELEASE:
        handlePortRelease(a);
        break;
    default: {
        const uint16_t fid = (uint16_t)getU14(rx_ + RX_HEADER + 2);
        const uint8_t port = rx_[RX_HEADER + 4];
        if (cmd == CMD_READ) handleRead(fid, port);
        else if (cmd == CMD_CHANNEL_ELECTRICAL) handleChannelElectrical(fid, port);
        else handleWrite(fid, port, rx_ + RX_HEADER + 5, (size_t)(length - 5));
        break;
    }
    }
}

}  // namespace slink
