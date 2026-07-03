# LilyGo T5 ePaper 4.7 S3 v2.4 (non-Pro "EPD47")

The LilyGo T5-ePaper-S3 (the non-Pro board LilyGo ships as
[LilyGo-EPD47](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47)) carries the same
**ED047TC1 960×540 16-gray raw parallel panel** as the T5 S3 Pro
([lilygo-t5s3-support.md](lilygo-t5s3-support.md)) on an ESP32-S3-WROOM-1-N16R8,
but with a much simpler power topology:

- **No TPS65185 PMIC, no PCA9535 IO expander.** An LT1945 boost plus linear
  regulators generate the waveform rails (+15/−15/+22/−20 V).
- A **74HCT4094 shift register** (DATA=GPIO13, CLK=GPIO12, STR=GPIO0) gates the
  rails (SMPS enable, POS, NEG) **and carries the panel's control lines** —
  including the row latch (LE, re-pushed twice per row during a scan), frame
  start (STV), MODE, OE, and scan direction.
- Only the pixel path is direct: data D0–D7 = GPIO 8,1,2,3,4,5,6,7 over the S3
  LCD peripheral, STH=40, CKH=41, and CKV=38 via RMT.

**Routing note (verified by continuity probing on real v2.4 hardware):** the
v2.4 schematic shows optional 0R links routing LE→GPIO48 / STV→GPIO45, but they
are **not populated** on production boards — GPIO45/48 go to the unused P4
header. LE/STV are driven through the shift register, exactly as the vendor
demos do.

## Display

`FREEINK_DEVICE_LILYGO_EPD47` derives `FREEINK_DRIVER_EPD47` →
**`Epd47Driver`**, an external-bus `PanelDriver` that wraps the **vendor
LilyGo-EPD47 library** (`epd_init` / `epd_poweron` / `epd_clear` /
`epd_draw_image`) — the same proven code path as the stock demos, including the
per-row shift-register latch and the rail power sequencing (no board-supplied
power hooks needed). The driver stages frames in a 4-bpp PSRAM buffer
(960·540/2 ≈ 259 KB):

- `display()` expands the 1-bpp framebuffer (bit set = white) into the staging
  frame; Full = 4-cycle flash clear + draw, Half = 1-cycle clear + draw, Fast =
  flicker-free lighten+darken double draw (ghost-prone; tune at bring-up).
- The 16-gray path combines the B/W base with the streamed LSB/MSB planes into
  four gray nibbles (0x0/0x5/0xA/0xF) and draws after a full clear.

**License:** LilyGo-EPD47 is **GPL-3.0** (the SDK is MIT). It therefore stays an
external `lib_deps` entry of this device's env only — never vendored into the
SDK — and distributed firmware binaries for this board are GPL-3.0 combined
works. If that is unacceptable for a release channel, the LGPL
[epdiy](https://github.com/vroland/epdiy) project (the library's ancestor) is
the alternative backend to evaluate.

**GPIO0 caveat:** the shift-register strobe shares GPIO0 with the BOOT button.
The strobe idles HIGH; pressing BOOT only freezes the latch momentarily and the
vendor driver re-pushes register state on every power/frame sequence, so this is
benign — but GPIO0 must never be configured as a runtime input on this board.
Flashing is unaffected (BOOT is sampled at reset).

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

See `[env:lilygo_epd47]` in `platformio.sample.ini`:
`-DFREEINK_DEVICE_LILYGO_EPD47=1`, the LilyGo-EPD47 library in `lib_deps`
(pinned to a commit), and `board_build.arduino.memory_type = qio_opi`
(+`-DBOARD_HAS_PSRAM`) — the 4-bpp staging frame and grayscale planes live in
PSRAM. The vendor library's declared dependencies (Button2, SensorLib) are
installed by PIO but never linked (nothing includes them); its bundled zlib /
libjpeg / font objects are likewise never pulled in by the linker.

## Modded boards (LovyanGFX path)

For boards hardware-modded with the schematic's optional 0R bridges (SR LE/STV
route cut, LE=GPIO48 / STV=GPIO45 stuffed), the **`BoardT5Epd47`** board-support
lib provides `lilygoT5Epd47LgfxConfig()` — shift-register power hooks + the
direct-GPIO pin map — so `LgfxEpdDriver` can drive the panel via LovyanGFX
instead: add the lib to `lib_deps` and build with
`-DFREEINK_LGFX_EPD_CONFIG=lilygoT5Epd47LgfxConfig` (plus M5GFX) instead of the
device flag's default driver. Untested on real hardware.
