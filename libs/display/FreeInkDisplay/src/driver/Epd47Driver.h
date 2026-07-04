#pragma once

// Raw-parallel EPD driver via the vendor LilyGo-EPD47 library.
//
// For the LilyGo T5 ePaper 4.7 S3 v2.4 (non-Pro): an ED047TC1 960x540 16-gray
// panel with NO on-glass controller, whose row latch (LE), frame start (STV),
// MODE/OE and power rails all sit behind a 74HCT4094 shift register. LovyanGFX's
// Bus_EPD needs those as direct GPIOs, so this board cannot use LgfxEpdDriver —
// instead this driver wraps the vendor library (github.com/Xinyuan-LilyGO/
// LilyGo-EPD47), which bit-bangs the shift register per row and clocks pixel
// data over the S3 LCD peripheral: the exact code path the stock demos use, so
// the routing is proven on real hardware.
//
// Like the other external-bus drivers (M5OfficialDriver, LgfxEpdDriver), the
// vendor library owns the panel end to end: usesExternalBus() == true, the
// facade never brings up EpdBus, and power sequencing (epd_poweron/poweroff)
// lives inside the vendor code — no board-supplied power hooks are needed.
//
// Selection: linked only when -DFREEINK_DRIVER_EPD47=1 (derived from
// FREEINK_DEVICE_LILYGO_EPD47), whose env must add the LilyGo-EPD47 library to
// lib_deps. NOTE the vendor library is GPL-3.0: it stays an external dependency
// of that env only (never vendored into the MIT SDK) and makes distributed
// firmware binaries for this board GPL-3.0 combined works — see
// docs/lilygo-t5-epd47-v24.md.

#include "PanelDriver.h"

namespace freeink {

class Epd47Driver : public PanelDriver {
 public:
  uint32_t spiHz() const override { return 0; }  // vendor lib owns the bus
  BusyPolarity busyPolarity() const override { return BusyPolarity::ActiveLow; }
  bool usesExternalBus() const override { return true; }
  PanelGeometry geometry() const override;

  void begin(EpdBus& bus) override;
  void deepSleep(EpdBus& bus) override;
  void display(EpdBus& bus, const uint8_t* fb, const uint8_t* prev, RefreshMode mode, bool turnOff) override;

  // 16-gray path: the facade streams LSB/MSB 1-bpp planes (whole or in strips);
  // displayGray combines them with the B/W base into a 4-bpp frame for the
  // vendor library's grayscale draw.
  bool supportsStripGrayscale() const override { return true; }
  // This panel has no on-glass controller RAM: displayGray() clears and composites
  // the whole frame itself, so the app's pre-grayscale BW panel refresh is a
  // redundant extra full-screen flash. Opt out of it.
  bool grayscaleNeedsBwPrime() const override { return false; }
  void copyGrayscaleLsb(EpdBus& bus, const uint8_t* lsb) override;
  void copyGrayscaleMsb(EpdBus& bus, const uint8_t* msb) override;
  void writeGrayscalePlaneStrip(EpdBus& bus, GrayPlane plane, const uint8_t* rows, uint16_t yStart,
                                uint16_t numRows) override;
  void displayGray(EpdBus& bus, const uint8_t* fb, bool turnOff, const unsigned char* lut, bool factoryMode) override;
  void setGrayscaleRefreshMode(RefreshMode mode) override { _grayRefreshMode = mode; }

 private:
  // Clear strength for the next displayGray() (set by the app's refresh-frequency
  // cadence). Defaults to Fast; consumed each grayscale draw.
  RefreshMode _grayRefreshMode = RefreshMode::Fast;
};

PanelDriver& epd47Driver();

}  // namespace freeink
