#pragma once

#include <Arduino.h>

// LilyGo T5 ePaper 4.7 S3 v2.4 (non-Pro), ESP32-S3-WROOM-1-N16R8.
// https://github.com/Xinyuan-LilyGO/LilyGo-EPD47 (schematic Screen-4.7-S3-V2.4)
//
// Same ED047TC1 raw parallel panel as the T5 S3 Pro, but no TPS65185 PMIC and no
// PCA9535 expander: an LT1945 boost + linear regulators generate the waveform
// rails, gated by a 74HCT4094 shift register that ALSO carries the panel's row
// latch (LE), frame start (STV) and MODE/OE lines.
//
// STOCK boards use the Epd47 driver (vendor LilyGo-EPD47 library) and need
// nothing from this lib. The v2.4 schematic shows optional 0R links routing LE
// to GPIO48 and STV to GPIO45, but continuity probing on real v2.4 hardware
// found them NOT populated (those GPIOs go to the spare P4 header). This lib is
// the config for boards MODDED with those bridges (shift-register LE/STV route
// cut, GPIO 0Rs stuffed), which lets LovyanGFX's Bus_EPD drive the panel via
// LgfxEpdDriver: build with -DFREEINK_LGFX_EPD_CONFIG=lilygoT5Epd47LgfxConfig
// and this lib in lib_deps, instead of -DFREEINK_DEVICE_LILYGO_EPD47's default.

#define T5EPD47_WIDTH 960
#define T5EPD47_HEIGHT 540

#define T5EPD47_GT911_ADDR 0x5D
#define T5EPD47_PCF8563_ADDR 0x51

#define T5EPD47_SDA 18
#define T5EPD47_SCL 17
#define T5EPD47_I2C_FREQ 400000
#define T5EPD47_TOUCH_INT 47  // GT911 reset (T_RST) is not routed to the MCU

#define T5EPD47_SD_SCLK 11
#define T5EPD47_SD_MISO 16
#define T5EPD47_SD_MOSI 15
#define T5EPD47_SD_CS 42

#define T5EPD47_KEY_BTN 21  // single user key (RTC-capable, deep-sleep wake)
#define T5EPD47_BOOT_BTN 0  // shared with the shift-register strobe — not a runtime input
#define T5EPD47_BAT_ADC 14  // battery divider

// EPD parallel bus (ESP32-S3 section of LilyGo-EPD47 src/ed047tc1.h).
#define T5EPD47_EP_D0 8
#define T5EPD47_EP_D1 1
#define T5EPD47_EP_D2 2
#define T5EPD47_EP_D3 3
#define T5EPD47_EP_D4 4
#define T5EPD47_EP_D5 5
#define T5EPD47_EP_D6 6
#define T5EPD47_EP_D7 7
#define T5EPD47_EP_STH 40  // source start pulse (SPH)
#define T5EPD47_EP_CKH 41  // source clock (CL)
#define T5EPD47_EP_CKV 38  // gate clock
#define T5EPD47_EP_STV 45  // gate start pulse — v2.4 direct GPIO (0R)
#define T5EPD47_EP_LE 48   // row latch — v2.4 direct GPIO (0R)

// 74HCT4094 shift register: power rails + static panel control lines.
#define T5EPD47_CFG_DATA 13
#define T5EPD47_CFG_CLK 12
#define T5EPD47_CFG_STR 0  // strobe, shared with the BOOT button (idles HIGH)

// Dummy output for Bus_EPD's pin_oe/pin_pwr: the real OE is a shift-register bit
// held by the power hooks (same pattern as the Pro's PCA9535-held OE with its
// T5S3_LORA_CS dummy — LovyanGFX expects a real GPIO here, so -1 is not used).
// GPIO10 is a spare header pin on this board (old "GPIO_MOSI"); GPIO39 is the
// other free header pin if 10 is ever repurposed.
#define T5EPD47_DUMMY_GPIO 10
