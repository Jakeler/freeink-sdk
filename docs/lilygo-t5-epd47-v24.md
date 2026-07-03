# LilyGo T5 ePaper 4.7 S3 v2.4 (non-Pro "EPD47")

The LilyGo T5-ePaper-S3 (the non-Pro board LilyGo ships as
[LilyGo-EPD47](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47)) carries the same
**ED047TC1 960×540 16-gray raw parallel panel** as the T5 S3 Pro
([lilygo-t5s3-support.md](lilygo-t5s3-support.md)) on an ESP32-S3-WROOM-1-N16R8,
but with a much simpler power topology:

- **No TPS65185 PMIC, no PCA9535 IO expander.** An LT1945 boost plus linear
  regulators generate the waveform rails (+15/−15/+22/−20 V).
- A **74HCT4094 shift register** (DATA=GPIO13, CLK=GPIO12, STR=GPIO0) gates the
  rails (SMPS enable, POS, NEG) and holds the panel's static control lines
  (MODE, OE, scan direction).
- **v2.4 revision requirement:** v2.4 routes the two fast timing lines to direct
  GPIOs via 0R resistors — **LE→GPIO48, STV→GPIO45** — which is what lets
  LovyanGFX's `Bus_EPD` drive this board. Earlier revisions (v2.3 and the
  classic ESP32 T5 4.7) keep LE/STV behind the shift register, which `Bus_EPD`
  cannot drive; they are **not supported** by this profile. Verify with a
  continuity check (module pin IO48 → panel FPC LE, IO45 → STV) before first
  flash.

## Display

`FREEINK_DEVICE_LILYGO_EPD47` derives `FREEINK_DRIVER_LGFX_EPD`, the same
`LgfxEpdDriver` as the Pro. The board-support lib
**`libs/hardware/BoardT5Epd47`** supplies `lilygoT5Epd47LgfxConfig()`, which the
driver picks up automatically from the device flag. Its power hooks bit-bang the
74HCT4094 with the vendor driver's rail sequence (from LilyGo-EPD47
`src/ed047tc1.c`): SMPS on → ~100 µs → NEG → ~500 µs → POS → MODE/OE held high
for the powered window. This mirrors how the Pro holds OE/MODE via its PCA9535
(`BoardT5S3/src/LilyGoT5S3LgfxConfig.cpp`), including the dummy `pinOe`/`pinPwr`
GPIO handed to `Bus_EPD`.

**GPIO0 caveat:** the shift-register strobe shares GPIO0 with the BOOT button.
The strobe idles HIGH; pressing BOOT only freezes the latch momentarily, and
every `powerOn` re-pushes the full register state, so this is benign — but GPIO0
must never be configured as a runtime input on this board. Flashing is
unaffected (BOOT is sampled at reset, before the hooks run).

## Peripherals

- **Touch** — GT911 on SDA=18/SCL=17, INT=47; the reset line (T_RST) is not
  routed, so the backend relies on the reset-less probe path (as on M5Paper).
  `synthesizeConfirm` is on: the board has a single physical key, so tap is the
  primary confirm.
- **Buttons** — the user KEY (GPIO21, RTC-capable) doubles as `BTN_DOWN` and
  `BTN_POWER` (hold-to-sleep + ext1 deep-sleep wake), the Sticky/M5Paper
  dual-role pattern.
- **Battery** — plain ADC divider on GPIO14 (assumed ×2.0 — verify);
  HX6610S charger with no I2C, so no gauge/charge-status wiring.
- **SD** — SPI: SCLK=11, MISO=16, MOSI=15, CS=42.
- **RTC** — PCF8563 (0x51) on the touch I2C bus; recorded in the profile's
  sensors config, `FREEINK_CAP_RTC` stays opt-in.
- **No frontlight.**

## Build

See `[env:lilygo_epd47]` in `platformio.sample.ini`: `-DFREEINK_DEVICE_LILYGO_EPD47=1`,
`m5stack/M5GFX` in `lib_deps`, and `board_build.arduino.memory_type = qio_opi`
(+`-DBOARD_HAS_PSRAM`) — the driver's 8-bit gray canvas (~518 KB) and grayscale
planes live in PSRAM.

`FREEINK_DEVICE_LILYGO` (Pro) and `FREEINK_DEVICE_LILYGO_EPD47` cannot share one
binary: a single static `LgfxEpdConfig` backs the driver, so there is no runtime
swap the way X3/X4 share the C3 binary.
