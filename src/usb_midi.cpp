// USB-MIDI 機器としての入出力。説明は usb_midi.h。
// SPDX-License-Identifier: Apache-2.0
#include "usb_midi.h"

#include <Arduino.h>
#include <string.h>

#include "USB.h"
#include "esp32-hal-tinyusb.h"

extern "C" {
#include "tusb.h"
}

namespace usb_midi {

static const char *interface_name = "S-LiNK";

// MIDI インターフェースのディスクリプターを組み立てる（USB の構成に 1 つ足す）
static uint16_t load_descriptor(uint8_t *dst, uint8_t *itf) {
    uint8_t str_index = tinyusb_add_string_descriptor(interface_name);
    uint8_t ep = tinyusb_get_free_duplex_endpoint();
    TU_VERIFY(ep != 0);
    uint8_t descriptor[TUD_MIDI_DESC_LEN] = {
        TUD_MIDI_DESCRIPTOR(*itf, str_index, ep, (uint8_t)(0x80 | ep), 64),
    };
    *itf += 2;  // Audio Control と MIDI Streaming の 2 つを使う
    memcpy(dst, descriptor, TUD_MIDI_DESC_LEN);
    return TUD_MIDI_DESC_LEN;
}

void begin(const char *productName, const char *serialNumber) {
    interface_name = productName;
    tinyusb_enable_interface(USB_INTERFACE_MIDI, TUD_MIDI_DESC_LEN, load_descriptor);
    USB.productName(productName);
    USB.manufacturerName("S-LiNK");
    USB.serialNumber(serialNumber);
    USB.begin();
}

bool mounted() { return tud_mounted() && !tud_suspended(); }

size_t read(uint8_t *buffer, size_t capacity) {
    if (!tud_midi_mounted()) return 0;
    return tud_midi_stream_read(buffer, capacity);
}

void write(const uint8_t *bytes, size_t length) {
    if (!tud_midi_mounted()) return;
    size_t done = 0;
    uint32_t start = millis();
    // 送信バッファが詰まっていたら少し待つ。パソコンが受け取らないときは、あきらめて捨てる
    while (done < length && millis() - start < 50) {
        uint32_t n = tud_midi_stream_write(0, bytes + done, length - done);
        done += n;
        if (n == 0) delay(1);
    }
}

}  // namespace usb_midi
