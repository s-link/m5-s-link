// M5StickS3 のチャンネル一覧と、値の換算。
//
// 端子やセンサーに触る部分は Hardware に切り出してある。実機では src/main.cpp が
// M5Unified と Arduino で実装し、tests/ の試験では模擬の Hardware につなぐ。
// このファイルは Arduino に依存しない。
//
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "slink.h"

namespace m5sticks3 {

// --- 割り当て先（port）-------------------------------------------------------
//   0: Grove 端子の G9（黄色の線）   1: Grove 端子の G10（白の線）
//   2: ボタン A   3: ボタン B   4: 加速度   5: 角速度   6: 電池の電圧
const uint8_t PORT_G9 = 0;
const uint8_t PORT_G10 = 1;
const uint8_t PIN_PORTS = 2;
const uint8_t PORT_BUTTON_A = 2;
const uint8_t PORT_BUTTON_B = 3;
const uint8_t PORT_ACCEL = 4;
const uint8_t PORT_GYRO = 5;
const uint8_t PORT_BATTERY = 6;
const uint8_t PORT_COUNT = 7;

// --- 値の換算 ---------------------------------------------------------------
// ANALOG_IN: 校正ずみの電圧（mV）を、12 bit・基準 3300 mV の A/D 値に直して返す。
// ESP32-S3 の A/D は 3.1 V 付近で頭打ちになるので、上端の値までは届かない。
const uint8_t ADC_BITS = 12;
const uint16_t ADC_REFERENCE_MV = 3300;
const uint32_t ADC_MAX = 4095;
// DIGITAL_IN_PU: ESP32-S3 の内蔵プルアップは公称 45 kΩ（データシートの代表値）
const uint16_t PULLUP_MV = 3300;
const uint32_t PULLUP_OHM = 45000;
// LEVEL: exponent -2（0.01 %）。0〜10000 を PWM のデューティ 0〜4095 に直す
const int8_t LEVEL_EXPONENT = -2;
const int32_t LEVEL_MAX = 10000;
const uint32_t PWM_MAX = 4095;
// SERVO: exponent -1（0.1 度）。0〜1800 をパルス幅 500〜2500 µs に直す
const int8_t SERVO_EXPONENT = -1;
const int32_t SERVO_MAX = 1800;
const uint32_t SERVO_MIN_US = 500;
const uint32_t SERVO_MAX_US = 2500;
// ACCEL: exponent -3（0.001 m/s²）。センサーの値は g
const int8_t ACCEL_EXPONENT = -3;
const float STANDARD_GRAVITY = 9.80665f;
// GYRO: exponent -2（0.01 度/秒）
const int8_t GYRO_EXPONENT = -2;
// VOLT: exponent -3（mV）
const int8_t VOLT_EXPONENT = -3;

// 端子とセンサーの操作。pin は 0 = G9、1 = G10
class Hardware {
public:
    virtual ~Hardware() {}
    virtual uint32_t millis() = 0;
    virtual void send(const uint8_t *bytes, size_t length) = 0;

    virtual uint32_t analogReadMilliVolts(uint8_t pin) = 0;
    virtual bool digitalRead(uint8_t pin, bool pullUp) = 0;
    virtual void pwmWrite(uint8_t pin, uint32_t duty) = 0;      // 0〜PWM_MAX
    virtual void servoWrite(uint8_t pin, uint32_t pulseUs) = 0;
    virtual void pinRelease(uint8_t pin) = 0;                   // 高インピーダンスに戻す

    virtual bool buttonPressed(uint8_t button) = 0;             // 0 = A、1 = B
    virtual bool readAccel(float g[3]) = 0;                     // 読めなければ false
    virtual bool readGyro(float dps[3]) = 0;
    virtual int32_t batteryMilliVolts() = 0;                    // 読めなければ負
};

class Board : public slink::Board {
public:
    // deviceId は、個体ごとに固定の ASCII 文字列。呼び出し側が保持する
    Board(Hardware &hardware, const char *deviceId);

    size_t channelCount() const override;
    const slink::Channel &channel(size_t index) const override;
    const char *modelId() const override;
    const char *deviceId() const override;
    const char *firmwareVersion() const override;
    const char *portName(uint8_t port) const override;
    void electrical(size_t index, slink::Electrical &e) const override;
    slink::Error read(size_t index, slink::Payload &out) override;
    slink::Error write(size_t index, const slink::WriteValue &value) override;
    void release(uint8_t port) override;
    uint32_t millis() override;
    void send(const uint8_t *bytes, size_t length) override;

private:
    Hardware &hardware_;
    const char *deviceId_;
};

}  // namespace m5sticks3
