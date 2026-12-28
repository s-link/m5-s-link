// ファームウェアのプロトコル処理を、パソコンの上で動かす模擬環境。
//
// lib/slink と lib/board の、実機と同じコードをコンパイルし、端子とセンサーだけを
// 模擬のものに差しかえる。tests/ の試験が、標準入出力ごしに操作する。
//
//   使い方: sim m5sticks3 | sim vectors
//     m5sticks3 … M5StickS3 の構成（lib/board）
//     vectors   … 規格のテストベクタ（test-vectors.json の session）の例の機器
//
//   標準入力の 1 行が 1 つの操作で、かならず 1 行を返す。
//     send <16 進数...>   バイト列を受信させる       → 送信したバイト列（16 進数。無ければ空行）
//     idle <ms>           時間を進める（1 ms きざみ）   → その間に送信したバイト列
//     log                 端子の操作の記録を返して消す → 「, 」区切り
//     set <名前> <値...>  模擬のセンサーの値を変える   → ok
//     state <port>        割り当て先の状態             → released / input / output
//     alive               通信が続いているか           → 1 / 0
//
// SPDX-License-Identifier: Apache-2.0
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "m5sticks3_board.h"
#include "slink.h"

using namespace slink;

static uint32_t now_ms = 0;
static std::vector<uint8_t> sent;
static std::vector<std::string> pin_log;

static std::string hex(const std::vector<uint8_t> &bytes) {
    std::string s;
    char buf[4];
    for (size_t i = 0; i < bytes.size(); i++) {
        snprintf(buf, sizeof(buf), "%02X", bytes[i]);
        if (i) s += ' ';
        s += buf;
    }
    return s;
}

// --- M5StickS3 の模擬のハードウェア -------------------------------------------
class MockHardware : public m5sticks3::Hardware {
public:
    uint32_t analog_mv[2];
    bool digital[2];
    bool button[2];
    float accel[3];
    float gyro[3];
    bool imu_ok;
    int32_t battery_mv;

    MockHardware() : imu_ok(true), battery_mv(4000) {
        for (int i = 0; i < 2; i++) { analog_mv[i] = 0; digital[i] = false; button[i] = false; }
        for (int i = 0; i < 3; i++) { accel[i] = 0; gyro[i] = 0; }
    }

    uint32_t millis() override { return now_ms; }
    void send(const uint8_t *bytes, size_t length) override { sent.insert(sent.end(), bytes, bytes + length); }

    uint32_t analogReadMilliVolts(uint8_t pin) override {
        log("analogRead", pin);
        return analog_mv[pin];
    }
    bool digitalRead(uint8_t pin, bool pullUp) override {
        log(pullUp ? "digitalRead(pull-up)" : "digitalRead", pin);
        return digital[pin];
    }
    void pwmWrite(uint8_t pin, uint32_t duty) override { log("pwm", pin, (long)duty); }
    void servoWrite(uint8_t pin, uint32_t pulseUs) override { log("servo", pin, (long)pulseUs); }
    void pinRelease(uint8_t pin) override { log("release", pin); }
    bool buttonPressed(uint8_t b) override { return button[b]; }
    bool readAccel(float g[3]) override {
        for (int i = 0; i < 3; i++) g[i] = accel[i];
        return imu_ok;
    }
    bool readGyro(float dps[3]) override {
        for (int i = 0; i < 3; i++) dps[i] = gyro[i];
        return imu_ok;
    }
    int32_t batteryMilliVolts() override { return battery_mv; }

private:
    static const char *name(uint8_t pin) { return pin == 0 ? "G9" : "G10"; }
    void log(const char *what, uint8_t pin) { pin_log.push_back(std::string(what) + " " + name(pin)); }
    void log(const char *what, uint8_t pin, long value) {
        pin_log.push_back(std::string(what) + " " + name(pin) + " " + std::to_string(value));
    }
};

// --- テストベクタの例の機器（test-vectors.json の session.device）---------------
class VectorBoard : public Board {
public:
    size_t channelCount() const override { return 5; }
    const Channel &channel(size_t i) const override {
        static const Channel channels[] = {
            {FID_TEMP, 0, FLAG_BUILTIN, 0, 0, -2},             // 内蔵の温度センサー。23.50 ℃
            {FID_ACCEL, 1, FLAG_BUILTIN, 0, 0, -4},            // 内蔵の加速度センサー
            {FID_ANALOG_IN, 2, FLAG_EXTERNAL, 12, 3300, 0},    // 外付け端子のアナログ入力。値 2048
            {FID_TEMP, 2, FLAG_EXTERNAL, 0, 0, -2},            // 温度プローブ。つながっていない
            {FID_MOTOR, 3, FLAG_EXTERNAL | FLAG_OUTPUT, 0, 0, -2},
        };
        return channels[i];
    }
    bool supports(uint8_t command) const override { return command != CMD_PORT_NAME; }
    const char *modelId() const override { return "org.example.vectors"; }
    const char *deviceId() const override { return "A1"; }
    const char *firmwareVersion() const override { return "1.0"; }
    Error read(size_t i, Payload &out) override {
        switch (i) {
        case 0: out.s28(2350); return OK;
        case 1: out.s28(1234); out.s28(-567); out.s28(98066); return OK;
        case 2: out.u28(2048); return OK;
        case 3: return NOT_PRESENT;
        default: return BAD_REQUEST;
        }
    }
    Error write(size_t, const WriteValue &v) override {
        pin_log.push_back("motor " + std::to_string((long)v.field[0]));
        return OK;
    }
    void release(uint8_t port) override { pin_log.push_back("release " + std::to_string((int)port)); }
    uint32_t millis() override { return now_ms; }
    void send(const uint8_t *bytes, size_t length) override { sent.insert(sent.end(), bytes, bytes + length); }
};

int main(int argc, char **argv) {
    const std::string kind = argc > 1 ? argv[1] : "m5sticks3";
    MockHardware hardware;
    m5sticks3::Board stick(hardware, "0123456789AB");
    VectorBoard vector;
    Board *board;
    if (kind == "m5sticks3") board = &stick;
    else if (kind == "vectors") board = &vector;
    else {
        fprintf(stderr, "usage: sim m5sticks3|vectors\n");
        return 2;
    }
    Device device(*board);

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        std::string result;
        if (op == "send") {
            std::string token;
            sent.clear();
            while (in >> token) device.receive((uint8_t)strtoul(token.c_str(), nullptr, 16));
            device.poll();
            result = hex(sent);
        } else if (op == "idle") {
            long ms = 0;
            in >> ms;
            sent.clear();
            for (long t = 0; t < ms; t++) {
                now_ms += 1;
                device.poll();
            }
            result = hex(sent);
        } else if (op == "log") {
            for (size_t i = 0; i < pin_log.size(); i++) {
                if (i) result += ", ";
                result += pin_log[i];
            }
            pin_log.clear();
        } else if (op == "set") {
            std::string name;
            in >> name;
            if (name == "analog") { int pin; in >> pin >> hardware.analog_mv[pin & 1]; }
            else if (name == "digital") { int pin, v; in >> pin >> v; hardware.digital[pin & 1] = v != 0; }
            else if (name == "button") { int b, v; in >> b >> v; hardware.button[b & 1] = v != 0; }
            else if (name == "accel") in >> hardware.accel[0] >> hardware.accel[1] >> hardware.accel[2];
            else if (name == "gyro") in >> hardware.gyro[0] >> hardware.gyro[1] >> hardware.gyro[2];
            else if (name == "imu") { int v; in >> v; hardware.imu_ok = v != 0; }
            else if (name == "battery") in >> hardware.battery_mv;
            else { result = "unknown"; }
            if (result.empty()) result = "ok";
        } else if (op == "state") {
            int port = 0;
            in >> port;
            PortState s = device.portState((uint8_t)port);
            result = s == RELEASED ? "released" : s == INPUT_STATE ? "input" : "output";
        } else if (op == "alive") {
            result = device.linkAlive() ? "1" : "0";
        } else {
            result = "unknown";
        }
        std::cout << result << std::endl;
    }
    return 0;
}
