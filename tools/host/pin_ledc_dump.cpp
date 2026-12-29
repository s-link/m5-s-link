// src/pin_ledc.h の割り当てを書き出す（tests/test_pin_ledc.py が使う）。
// 1 行に「名前 チャンネル タイマー」。
//
// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>

#include "pin_ledc.h"

int main() {
    for (unsigned pin = 0; pin < m5sticks3::PIN_PORTS; pin++) {
        const unsigned channel = pin_ledc::CHANNEL[pin];
        printf("pin%u %u %u\n", pin, channel, (unsigned)pin_ledc::timerOf(channel));
    }
    printf("backlight %u %u\n", (unsigned)pin_ledc::BACKLIGHT_CHANNEL,
           (unsigned)pin_ledc::timerOf(pin_ledc::BACKLIGHT_CHANNEL));
    return 0;
}
