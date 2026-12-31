// M5StickS3 を S-LiNK 2.0 デバイスにするファームウェア。
//
// プロトコルの処理は lib/slink、チャンネルの一覧と値の換算は lib/board にある。
// このファイルは、それらを実機の USB-MIDI・端子・センサー・画面につなぐ。
//
// SPDX-License-Identifier: Apache-2.0
#include <Arduino.h>
#include <M5Unified.h>
#include <esp_system.h>

#include "m5sticks3_board.h"
#include "pin_ledc.h"
#include "slink.h"
#include "usb_midi.h"
#include "version.h"

// Grove 端子（HY2.0-4P）の信号線。黄 = G9、白 = G10
static const uint8_t PIN_GPIO[m5sticks3::PIN_PORTS] = {9, 10};
// LEDC（PWM）のチャンネルは pin_ledc::CHANNEL（pin_ledc.h）。端子ごとに別々のタイマーを使う
static const uint32_t LEVEL_FREQUENCY_HZ = 1000;
static const uint8_t LEVEL_BITS = 12;
static const uint32_t SERVO_FREQUENCY_HZ = 50;
static const uint8_t SERVO_BITS = 14;
static const uint32_t SERVO_PERIOD_US = 1000000 / SERVO_FREQUENCY_HZ;

// 端子が今どの設定になっているか。設定が変わるときだけ切りかえる
enum StickPinMode { PIN_NONE, PIN_ANALOG, PIN_DIGITAL, PIN_DIGITAL_PULLUP, PIN_PWM, PIN_SERVO };

class StickHardware : public m5sticks3::Hardware {
public:
    StickHardware() {
        for (uint8_t i = 0; i < m5sticks3::PIN_PORTS; i++) mode_[i] = PIN_NONE;
    }

    uint32_t millis() override { return ::millis(); }
    void send(const uint8_t *bytes, size_t length) override { usb_midi::write(bytes, length); }

    uint32_t analogReadMilliVolts(uint8_t pin) override {
        setInput(pin, PIN_ANALOG, INPUT);
        return ::analogReadMilliVolts(PIN_GPIO[pin]);
    }

    bool digitalRead(uint8_t pin, bool pullUp) override {
        if (pullUp) setInput(pin, PIN_DIGITAL_PULLUP, INPUT_PULLUP);
        else setInput(pin, PIN_DIGITAL, INPUT);
        return ::digitalRead(PIN_GPIO[pin]) != 0;
    }

    void pwmWrite(uint8_t pin, uint32_t duty) override {
        setOutput(pin, PIN_PWM, LEVEL_FREQUENCY_HZ, LEVEL_BITS);
        // 12 bit の PWM は、4096 で常時オンになる。100 % は常時オンにする
        ledcWrite(pin_ledc::CHANNEL[pin], duty >= m5sticks3::PWM_MAX ? (1u << LEVEL_BITS) : duty);
    }

    void servoWrite(uint8_t pin, uint32_t pulseUs) override {
        setOutput(pin, PIN_SERVO, SERVO_FREQUENCY_HZ, SERVO_BITS);
        ledcWrite(pin_ledc::CHANNEL[pin], (pulseUs * (1u << SERVO_BITS) + SERVO_PERIOD_US / 2) / SERVO_PERIOD_US);
    }

    void pinRelease(uint8_t pin) override {
        if (mode_[pin] == PIN_PWM || mode_[pin] == PIN_SERVO) ledcDetachPin(PIN_GPIO[pin]);
        pinMode(PIN_GPIO[pin], INPUT);  // プルなしの入力 = 高インピーダンス
        mode_[pin] = PIN_NONE;
    }

    bool buttonPressed(uint8_t button) override {
        return button == 0 ? M5.BtnA.isPressed() : M5.BtnB.isPressed();
    }

    bool readAccel(float g[3]) override {
        if (!refreshImu(m5::IMU_Class::sensor_mask_accel)) return false;
        const auto &data = M5.Imu.getImuData();
        g[0] = data.accel.x;
        g[1] = data.accel.y;
        g[2] = data.accel.z;
        return true;
    }

    bool readGyro(float dps[3]) override {
        if (!refreshImu(m5::IMU_Class::sensor_mask_gyro)) return false;
        const auto &data = M5.Imu.getImuData();
        dps[0] = data.gyro.x;
        dps[1] = data.gyro.y;
        dps[2] = data.gyro.z;
        return true;
    }

    int32_t batteryMilliVolts() override {
        int32_t mv = M5.Power.getBatteryVoltage();
        return mv > 0 ? mv : -1;
    }

private:
    // センサーから新しい標本を取りこむ。M5.Imu.getAccel() / getGyro() は、前に読んでから
    // 新しい標本が出ていないと false を返す（値は前のものが残っている）。続けて読むと
    // 起きるので、それを測定の失敗にしない。一度も標本が取れていないときだけ false を返す。
    bool refreshImu(uint8_t mask) {
        if (!M5.Imu.isEnabled()) return false;
        imu_seen_ |= (uint8_t)M5.Imu.update();
        return (imu_seen_ & mask) != 0;
    }

    uint8_t imu_seen_ = 0;  // これまでに標本が取れたセンサー（sensor_mask_t のビット）

    StickPinMode mode_[m5sticks3::PIN_PORTS];

    void setInput(uint8_t pin, StickPinMode mode, uint8_t arduinoMode) {
        if (mode_[pin] == mode) return;
        if (mode_[pin] == PIN_PWM || mode_[pin] == PIN_SERVO) ledcDetachPin(PIN_GPIO[pin]);
        pinMode(PIN_GPIO[pin], arduinoMode);
        mode_[pin] = mode;
    }

    void setOutput(uint8_t pin, StickPinMode mode, uint32_t frequency, uint8_t bits) {
        if (mode_[pin] == mode) return;
        if (mode_[pin] == PIN_PWM || mode_[pin] == PIN_SERVO) ledcDetachPin(PIN_GPIO[pin]);
        ledcSetup(pin_ledc::CHANNEL[pin], frequency, bits);
        ledcWrite(pin_ledc::CHANNEL[pin], 0);
        ledcAttachPin(PIN_GPIO[pin], pin_ledc::CHANNEL[pin]);
        mode_[pin] = mode;
    }
};

static char device_id[13];  // チップ固有の MAC アドレス（16 進数 12 文字）
static StickHardware hardware;
static m5sticks3::Board board(hardware, device_id);
static slink::Device device(board);

// --- 画面 -------------------------------------------------------------------
// 変わったときだけ描く。描画に時間をかけて、応答（100 ms 以内）を遅らせないため
static int shown_state = -1;
static uint32_t last_display_check = 0;

static const char *stateName(slink::PortState s) {
    return s == slink::OUTPUT_STATE ? "出力" : s == slink::INPUT_STATE ? "入力" : "―";
}

// 前の起動が終わった理由。勝手に再起動したときに、原因（電圧の低下、異常終了など）を画面で見分ける
static const char *resetReasonName() {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "電源";
    case ESP_RST_SW: return "再起動";
    case ESP_RST_PANIC: return "異常終了";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "応答なし";
    case ESP_RST_BROWNOUT: return "電圧低下";
    case ESP_RST_DEEPSLEEP: return "休止";
    default: return "その他";
    }
}

static void drawScreen() {
    const bool mounted = usb_midi::mounted();
    const bool alive = device.linkAlive();
    const slink::PortState g9 = device.portState(m5sticks3::PORT_G9);
    const slink::PortState g10 = device.portState(m5sticks3::PORT_G10);
    const int state = (mounted ? 1 : 0) | (alive ? 2 : 0) | ((int)g9 << 2) | ((int)g10 << 4);
    if (state == shown_state) return;
    shown_state = state;

    auto &lcd = M5.Display;
    lcd.startWrite();
    lcd.fillScreen(TFT_BLACK);
    lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    lcd.setFont(&fonts::lgfxJapanGothic_24);
    lcd.setCursor(8, 6);
    lcd.print("S-LiNK 2.0");
    lcd.setFont(&fonts::lgfxJapanGothic_16);
    lcd.setCursor(8, 40);
    lcd.setTextColor(alive ? TFT_GREEN : TFT_LIGHTGREY, TFT_BLACK);
    lcd.print(alive ? "通信中" : mounted ? "USB 接続（待機中）" : "USB 未接続");
    lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    lcd.setCursor(8, 64);
    lcd.printf("G9: %s   G10: %s", stateName(g9), stateName(g10));
    lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    lcd.setCursor(8, 88);
    lcd.printf("ID %s", device_id);
    lcd.setCursor(8, 110);
    lcd.printf("v%s  起動: %s", M5_SLINK_FIRMWARE_VERSION, resetReasonName());
    lcd.endWrite();
}

// --- 初期化とループ ----------------------------------------------------------
void setup() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 0;     // シリアルは使わない
    cfg.internal_spk = false;
    cfg.internal_mic = false;
    cfg.output_power = true;     // Grove 端子へ 5 V を出す
    cfg.external_imu = false;    // Grove 端子（G9・G10）を I2C として使わない
    cfg.external_rtc = false;
    M5.begin(cfg);

    snprintf(device_id, sizeof(device_id), "%012llX", (unsigned long long)ESP.getEfuseMac());
    for (uint8_t pin = 0; pin < m5sticks3::PIN_PORTS; pin++) pinMode(PIN_GPIO[pin], INPUT);

    usb_midi::begin(M5_SLINK_PRODUCT_NAME, device_id);

    M5.Display.setRotation(1);   // 横向き
    M5.Display.setBrightness(96);
    drawScreen();
}

void loop() {
    static bool was_mounted = false;
    uint8_t buffer[64];
    size_t n;
    while ((n = usb_midi::read(buffer, sizeof(buffer))) > 0) device.receive(buffer, n);

    // USB が切れた・休止したときは、出力を解放する（規格書 §9 の 28）
    const bool mounted = usb_midi::mounted();
    if (was_mounted && !mounted) {
        device.releaseOutputs();
        device.resetReceiver();
    }
    was_mounted = mounted;

    device.poll();
    M5.update();   // ボタンの状態を更新する

    if (millis() - last_display_check >= 100) {
        last_display_check = millis();
        drawScreen();
    }
    delay(1);
}
