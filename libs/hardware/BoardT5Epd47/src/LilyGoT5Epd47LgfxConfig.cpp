// LgfxEpdConfig for the LilyGo T5 ePaper 4.7 S3 v2.4 (non-Pro).
//
// The panel's waveform rails come from an LT1945 boost + linear regulators gated
// by a 74HCT4094 shift register, which also holds the panel's static MODE/OE
// lines. The hooks below bit-bang that register with the power sequence from the
// vendor driver (LilyGo-EPD47 src/ed047tc1.c). LovyanGFX's Bus_EPD drives the
// fast timing lines directly (v2.4 routes LE=48 / STV=45 to GPIOs via 0R); OE and
// MODE are simply held high for the powered window, mirroring how the Pro board
// holds them via its PCA9535 expander (see BoardT5S3/LilyGoT5S3LgfxConfig.cpp).

#include <BoardT5Epd47Pins.h>
#include <LgfxEpdConfig.h>

namespace {

#define LUT_MAKE(d0, d1, d2, d3, d4, d5, d6, d7, d8, d9, da, db, dc, dd, de, df)                                \
  (uint32_t)((d0 << 0) | (d1 << 2) | (d2 << 4) | (d3 << 6) | (d4 << 8) | (d5 << 10) | (d6 << 12) | (d7 << 14) | \
             (d8 << 16) | (d9 << 18) | (da << 20) | (db << 22) | (dc << 24) | (dd << 26) | (de << 28) | (df << 30))

// Same ED047TC1 glass as the T5 S3 Pro — reuse its anti-aliasing overlay LUT
// (hold pure black/white; nudge only the 4-bit gray levels produced by AA).
constexpr uint32_t kAaOverlayLut[] = {
    LUT_MAKE(3, 1, 1, 1, 1, 1, 1, 3, 3, 2, 2, 2, 2, 2, 2, 3),
    LUT_MAKE(3, 3, 1, 1, 1, 1, 3, 3, 3, 3, 2, 2, 2, 2, 3, 3),
    0u,
};

#undef LUT_MAKE

// 74HCT4094 register image. Bits are pushed MSB-first in the vendor's order:
// OE, MODE, scan direction, STV, NEG rail, POS rail, power-disable, LE.
// On v2.4 the STV and LE outputs are not connected (0R moved to direct GPIOs),
// but the bits are kept so the image matches the vendor driver exactly.
struct CfgRegister {
  bool latchEnable = false;
  bool powerDisable = true;
  bool posPowerEnable = false;
  bool negPowerEnable = false;
  bool stv = true;
  bool scanDirection = true;
  bool mode = false;
  bool outputEnable = false;
};

CfgRegister cfgReg;

void pushCfgBit(bool bit) {
  digitalWrite(T5EPD47_CFG_CLK, LOW);
  digitalWrite(T5EPD47_CFG_DATA, bit ? HIGH : LOW);
  digitalWrite(T5EPD47_CFG_CLK, HIGH);
}

void pushCfg() {
  digitalWrite(T5EPD47_CFG_STR, LOW);
  pushCfgBit(cfgReg.outputEnable);
  pushCfgBit(cfgReg.mode);
  pushCfgBit(cfgReg.scanDirection);
  pushCfgBit(cfgReg.stv);
  pushCfgBit(cfgReg.negPowerEnable);
  pushCfgBit(cfgReg.posPowerEnable);
  pushCfgBit(cfgReg.powerDisable);
  pushCfgBit(cfgReg.latchEnable);
  digitalWrite(T5EPD47_CFG_STR, HIGH);
}

bool prepareEpdPower() {
  pinMode(T5EPD47_CFG_DATA, OUTPUT);
  pinMode(T5EPD47_CFG_CLK, OUTPUT);
  pinMode(T5EPD47_CFG_STR, OUTPUT);
  cfgReg = CfgRegister{};  // all rails off (powerDisable=1), MODE/OE low
  pushCfg();
  return true;
}

// Rail sequencing and delays from the vendor driver (ed047tc1.c epd_poweron):
// enable the SMPS, then the negative rails, then the positive rails.
bool epdPowerOn() {
  cfgReg.scanDirection = true;
  cfgReg.powerDisable = false;
  pushCfg();
  delayMicroseconds(100);
  cfgReg.negPowerEnable = true;
  pushCfg();
  delayMicroseconds(500);
  cfgReg.posPowerEnable = true;
  pushCfg();
  delayMicroseconds(100);
  cfgReg.stv = true;
  // Hold the static panel control lines high for the powered window; Bus_EPD
  // owns the per-frame timing on the direct GPIOs.
  cfgReg.mode = true;
  cfgReg.outputEnable = true;
  pushCfg();
  digitalWrite(T5EPD47_EP_STV, HIGH);
  return true;
}

void epdPowerOff() {
  cfgReg.outputEnable = false;
  cfgReg.mode = false;
  cfgReg.posPowerEnable = false;
  pushCfg();
  delayMicroseconds(10);
  cfgReg.negPowerEnable = false;
  pushCfg();
  delayMicroseconds(100);
  cfgReg.powerDisable = true;
  cfgReg.stv = false;
  pushCfg();
  digitalWrite(T5EPD47_EP_STV, LOW);
}

}  // namespace

namespace freeink {

const LgfxEpdConfig& lilygoT5Epd47LgfxConfig() {
  static const LgfxEpdConfig cfg = {
      {T5EPD47_EP_D0, T5EPD47_EP_D1, T5EPD47_EP_D2, T5EPD47_EP_D3, T5EPD47_EP_D4, T5EPD47_EP_D5, T5EPD47_EP_D6,
       T5EPD47_EP_D7},
      T5EPD47_EP_STH,
      T5EPD47_EP_STV,
      T5EPD47_DUMMY_GPIO,  // OE is a shift-register bit held by the hooks
      T5EPD47_EP_LE,
      T5EPD47_EP_CKH,
      T5EPD47_EP_CKV,
      T5EPD47_DUMMY_GPIO,  // power rails are shift-register bits held by the hooks
      16000000,
      8,
      0,
      {&prepareEpdPower, &epdPowerOn, &epdPowerOff},
      nullptr,
      0,
      nullptr,
      0,
      nullptr,
      0,
      kAaOverlayLut,
      sizeof(kAaOverlayLut) / sizeof(kAaOverlayLut[0]),
  };
  return cfg;
}

}  // namespace freeink
