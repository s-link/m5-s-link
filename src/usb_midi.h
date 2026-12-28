// USB-MIDI 機器としての入出力（ESP32-S3 の TinyUSB）。
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace usb_midi {

// USB を開始する。productName は、パソコンに MIDI 機器として見える名前
void begin(const char *productName, const char *serialNumber);
// パソコンにつながって、使える状態か
bool mounted();
// 受信した MIDI のバイト列を取り出す（USB-MIDI Event Packet のヘッダーは除かれている）
size_t read(uint8_t *buffer, size_t capacity);
// MIDI のバイト列（SysEx 1 メッセージ）を送る。Cable Number は 0
void write(const uint8_t *bytes, size_t length);

}  // namespace usb_midi
