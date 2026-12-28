// M5StickS3 のチャンネル一覧と、値の換算。説明は m5sticks3_board.h。
// SPDX-License-Identifier: Apache-2.0
#include "m5sticks3_board.h"

#include "version.h"

using namespace slink;

namespace m5sticks3 {

// Grove 端子は、つなぐものが機器の外にあるので「外付け」と宣言する
#define PIN_CHANNELS(port)                                                          \
    {FID_ANALOG_IN, port, FLAG_EXTERNAL, ADC_BITS, ADC_REFERENCE_MV, 0},            \
    {FID_DIGITAL_IN, port, FLAG_EXTERNAL, 0, 0, 0},                                 \
    {FID_DIGITAL_IN_PU, port, FLAG_EXTERNAL, 0, 0, 0},                              \
    {FID_LEVEL, port, FLAG_EXTERNAL | FLAG_OUTPUT, 0, 0, LEVEL_EXPONENT},           \
    {FID_SERVO, port, FLAG_EXTERNAL | FLAG_OUTPUT, 0, 0, SERVO_EXPONENT}

static const Channel CHANNELS[] = {
    PIN_CHANNELS(PORT_G9),
    PIN_CHANNELS(PORT_G10),
    {FID_BUTTON, PORT_BUTTON_A, FLAG_BUILTIN, 0, 0, 0},
    {FID_BUTTON, PORT_BUTTON_B, FLAG_BUILTIN, 0, 0, 0},
    {FID_ACCEL, PORT_ACCEL, FLAG_BUILTIN, 0, 0, ACCEL_EXPONENT},
    {FID_GYRO, PORT_GYRO, FLAG_BUILTIN, 0, 0, GYRO_EXPONENT},
    {FID_VOLT, PORT_BATTERY, FLAG_BUILTIN, 0, 0, VOLT_EXPONENT},
};
static const size_t CHANNEL_COUNT = sizeof(CHANNELS) / sizeof(CHANNELS[0]);

// PORT_NAME が返す名前。本体の印字（G9 / G10）と合わせる（§9 の 27）
static const char *const PORT_NAMES[PORT_COUNT] = {
    "G9", "G10", "ボタンA", "ボタンB", "加速度", "角速度", "電池の電圧",
};

static int32_t roundToInt(float v) {
    return (int32_t)(v >= 0 ? v + 0.5f : v - 0.5f);
}

Board::Board(Hardware &hardware, const char *deviceId)
    : hardware_(hardware), deviceId_(deviceId) {}

size_t Board::channelCount() const { return CHANNEL_COUNT; }
const Channel &Board::channel(size_t index) const { return CHANNELS[index]; }
const char *Board::modelId() const { return M5_SLINK_MODEL_ID; }
const char *Board::deviceId() const { return deviceId_; }
const char *Board::firmwareVersion() const { return M5_SLINK_FIRMWARE_VERSION; }
const char *Board::portName(uint8_t port) const { return port < PORT_COUNT ? PORT_NAMES[port] : ""; }
uint32_t Board::millis() { return hardware_.millis(); }
void Board::send(const uint8_t *bytes, size_t length) { hardware_.send(bytes, length); }

// 返すのは、DIGITAL_IN_PU の開放時電圧と等価抵抗だけ
void Board::electrical(size_t index, Electrical &e) const {
    if (CHANNELS[index].functionId == FID_DIGITAL_IN_PU) {
        e.mask = 0x10;
        e.pullMv = PULLUP_MV;
        e.pullOhm = PULLUP_OHM;
    }
}

Error Board::read(size_t index, Payload &out) {
    const Channel &c = CHANNELS[index];
    switch (c.functionId) {
    case FID_ANALOG_IN: {
        uint32_t mv = hardware_.analogReadMilliVolts(c.port);
        uint32_t value = (mv * ADC_MAX + ADC_REFERENCE_MV / 2) / ADC_REFERENCE_MV;
        out.u28(value > ADC_MAX ? ADC_MAX : value);
        return OK;
    }
    case FID_DIGITAL_IN:
        out.u7(hardware_.digitalRead(c.port, false) ? 1 : 0);
        return OK;
    case FID_DIGITAL_IN_PU:
        out.u7(hardware_.digitalRead(c.port, true) ? 1 : 0);
        return OK;
    case FID_BUTTON:
        out.u7(hardware_.buttonPressed(c.port == PORT_BUTTON_A ? 0 : 1) ? 1 : 0);
        return OK;
    case FID_ACCEL: {
        float g[3];
        if (!hardware_.readAccel(g)) return MEASURE_FAILED;
        for (int i = 0; i < 3; i++) out.s28(roundToInt(g[i] * STANDARD_GRAVITY * 1000.0f));
        return OK;
    }
    case FID_GYRO: {
        float dps[3];
        if (!hardware_.readGyro(dps)) return MEASURE_FAILED;
        for (int i = 0; i < 3; i++) out.s28(roundToInt(dps[i] * 100.0f));
        return OK;
    }
    case FID_VOLT: {
        int32_t mv = hardware_.batteryMilliVolts();
        if (mv < 0) return MEASURE_FAILED;
        out.s28(mv);
        return OK;
    }
    default:
        return BAD_REQUEST;
    }
}

Error Board::write(size_t index, const WriteValue &value) {
    const Channel &c = CHANNELS[index];
    const uint32_t v = (uint32_t)value.field[0];  // 値域は確認ずみ
    if (c.functionId == FID_LEVEL) {
        hardware_.pwmWrite(c.port, (v * PWM_MAX + LEVEL_MAX / 2) / LEVEL_MAX);
        return OK;
    }
    if (c.functionId == FID_SERVO) {
        hardware_.servoWrite(
            c.port, SERVO_MIN_US + (v * (SERVO_MAX_US - SERVO_MIN_US) + SERVO_MAX / 2) / SERVO_MAX);
        return OK;
    }
    return BAD_REQUEST;
}

void Board::release(uint8_t port) {
    if (port < PIN_PORTS) hardware_.pinRelease(port);
}

}  // namespace m5sticks3
