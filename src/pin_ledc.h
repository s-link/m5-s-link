// G9・G10 の出力（LEVEL、SERVO）に使う LEDC（PWM）のチャンネルの割り当て。
//
// 規格書 5.18・箇条 7 のとおり、端子の出力は port ごとに独立でなければならない。
// LEDC では、周波数と分解能を持つのは「タイマー」で、チャンネルはタイマーを借りて
// デューティーだけを持つ。Arduino core（arduino-esp32 2.x）の ledcSetup() は、
// チャンネルからタイマーを (チャンネル / 2) % 4 で決める（esp32-hal-ledc.c）。
// チャンネル 0 と 1 は同じタイマー 0 になるので、G9 を LEVEL（1 kHz・12 bit）、
// G10 を SERVO（50 Hz・14 bit）にすると、あとから設定した側が、先の側の周波数と
// 分解能を書きかえてしまう。そのため、端子ごとに別のタイマーになるチャンネルを選ぶ。
//
// 画面のバックライトは、M5GFX が LEDC のチャンネル 7（タイマー 3）を使う
// （M5GFX.cpp の board_M5StickS3 の _set_pwm_backlight(GPIO_NUM_38, 7, 256, false, 16)）。
// これとも重ならないようにする。
//
// このファイルは Arduino に依存しない。tests/test_pin_ledc.py が、パソコンで
// コンパイルして割り当てを確かめる。
//
// SPDX-License-Identifier: Apache-2.0
#ifndef M5_SLINK_PIN_LEDC_H
#define M5_SLINK_PIN_LEDC_H

#include <stdint.h>

#include "m5sticks3_board.h"

namespace pin_ledc {

// ESP32-S3 の LEDC は、チャンネル 8 つ（0〜7）、タイマー 4 つ（0〜3）
constexpr uint8_t CHANNEL_COUNT = 8;

// 端子ごとのチャンネル。G9 = チャンネル 0（タイマー 0）、G10 = チャンネル 2（タイマー 1）
constexpr uint8_t CHANNEL[m5sticks3::PIN_PORTS] = {0, 2};

// 画面のバックライト（M5GFX）が使っているチャンネル
constexpr uint8_t BACKLIGHT_CHANNEL = 7;

// Arduino core の ledcSetup() が、チャンネルに割り当てるタイマー
constexpr uint8_t timerOf(uint8_t channel) { return (channel / 2) % 4; }

static_assert(m5sticks3::PIN_PORTS == 2, "端子の数が変わったら、下の確認も直す");
static_assert(CHANNEL[0] < CHANNEL_COUNT && CHANNEL[1] < CHANNEL_COUNT,
              "LEDC のチャンネルは 0〜7");
static_assert(timerOf(CHANNEL[0]) != timerOf(CHANNEL[1]),
              "G9 と G10 は、別々の LEDC タイマーを使う（規格書 5.18、箇条 7）");
static_assert(timerOf(CHANNEL[0]) != timerOf(BACKLIGHT_CHANNEL) &&
              timerOf(CHANNEL[1]) != timerOf(BACKLIGHT_CHANNEL),
              "画面のバックライトと同じ LEDC タイマーを使わない");

}  // namespace pin_ledc

#endif
