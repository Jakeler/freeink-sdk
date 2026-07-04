#include "Epd47Driver.h"

#include <BoardConfig.h>

#include <cstring>

#if FREEINK_DRIVER_EPD47
#include <Arduino.h>     // delay() in deepSleep power sequencing
#include <epd_driver.h>  // vendor LilyGo-EPD47 (GPL-3.0); in lib_deps only on this device's env
#include <esp_heap_caps.h>
#endif

namespace freeink {

#if FREEINK_DRIVER_EPD47
namespace {

// 4-bpp staging frame the vendor library draws from (two pixels per byte, low
// nibble = even x, from epd_draw_pixel), plus the two 1-bpp planes the facade
// streams for grayscale. Allocated once in begin(); PSRAM (the staging frame
// alone is EPD_WIDTH/2 * EPD_HEIGHT = ~259 KB).
uint8_t* g_staging = nullptr;
uint8_t* g_lsb = nullptr;
uint8_t* g_msb = nullptr;
uint16_t g_w = 0, g_h = 0, g_wb = 0;
bool g_powered = false;

// 4-bpp gray levels for the (base, lsb, msb) combination, matching the
// LgfxEpdDriver mapping: a set base bit is white; otherwise msb/lsb pick
// light/dark; clear is black.
constexpr uint8_t kGrayWhite = 0xF, kGrayLight = 0xA, kGrayDark = 0x5, kGrayBlack = 0x0;

// 1-bpp nibble (4 pixels, MSB = leftmost) -> two 4-bpp staging bytes with
// bit set = white. Byte layout per epd_draw_pixel: even x in the low nibble.
constexpr uint16_t bwNibbleToStaging(uint8_t nib) {
  // nib bit3 = x+0, bit2 = x+1, bit1 = x+2, bit0 = x+3
  const uint8_t byte0 = static_cast<uint8_t>(((nib & 0x8) ? 0x0F : 0) | ((nib & 0x4) ? 0xF0 : 0));  // x+0, x+1
  const uint8_t byte1 = static_cast<uint8_t>(((nib & 0x2) ? 0x0F : 0) | ((nib & 0x1) ? 0xF0 : 0));  // x+2, x+3
  return static_cast<uint16_t>(byte0 | (byte1 << 8));
}

constexpr auto makeBwLut() {
  struct Lut {
    uint16_t v[16];
  } lut{};
  for (uint8_t i = 0; i < 16; ++i) lut.v[i] = bwNibbleToStaging(i);
  return lut;
}
constexpr auto kBwLut = makeBwLut();

void ensurePower(bool on) {
  if (on == g_powered) return;
  if (on) {
    epd_poweron();
  } else {
    // Two-step off: epd_poweroff() stages the waveform rails down gently, but
    // its END STATE drives the 4094's power_disable + ep_scan_direction lines
    // HIGH, which burns current in the rail-gating circuitry for as long as
    // the latch holds it — bench-measured on real v2.4 hardware: ~46 mA extra
    // while awake, ~12 mA even through deep sleep. epd_poweroff_all() (the
    // all-zeros latch) fully clears it to the quiescent floor (~0.86 mA deep
    // sleep, same as a never-powered panel). epd_poweron() rebuilds every bit
    // it needs from the zero state, so this is safe between page turns — it's
    // the same poweroff_all-then-poweron-again cycle the vendor demo uses.
    epd_poweroff();
    epd_poweroff_all();
  }
  g_powered = on;
}

// Expand a 1-bpp B/W frame (bit set = white) into the 4-bpp staging frame.
void fillStagingBw(const uint8_t* fb) {
  if (!g_staging || !fb) return;
  uint16_t* dst = reinterpret_cast<uint16_t*>(g_staging);
  const uint32_t totalBytes = static_cast<uint32_t>(g_wb) * g_h;
  for (uint32_t i = 0; i < totalBytes; ++i) {
    const uint8_t b = fb[i];
    *dst++ = kBwLut.v[b >> 4];
    *dst++ = kBwLut.v[b & 0xF];
  }
}

inline uint8_t grayValue(uint8_t base, uint8_t lsb, uint8_t msb, uint8_t mask) {
  if (base & mask) return kGrayWhite;
  const bool l = lsb & mask, m = msb & mask;
  if (m && l) return kGrayDark;
  if (m) return kGrayLight;
  if (l) return kGrayDark;
  return kGrayBlack;
}

// Combine the B/W base + buffered LSB/MSB planes into the 4-bpp staging frame.
void fillStagingGray(const uint8_t* base) {
  if (!g_staging || !g_lsb || !g_msb || !base) return;
  uint8_t* dst = g_staging;
  const uint32_t totalBytes = static_cast<uint32_t>(g_wb) * g_h;
  for (uint32_t i = 0; i < totalBytes; ++i) {
    const uint8_t b = base[i], l = g_lsb[i], m = g_msb[i];
    // 8 pixels -> 4 staging bytes; even x in the low nibble.
    for (uint8_t p = 0; p < 4; ++p) {
      const uint8_t maskEven = 0x80 >> (2 * p);
      const uint8_t maskOdd = 0x80 >> (2 * p + 1);
      *dst++ = static_cast<uint8_t>(grayValue(b, l, m, maskEven) | (grayValue(b, l, m, maskOdd) << 4));
    }
  }
}

void drawStaging(DrawMode_t mode) { epd_draw_image(epd_full_screen(), g_staging, mode); }

// Deghost the whole panel before a draw, trading flash count against ghosting.
// One epd_clear_area_cycles cycle = 4 dark + 4 light pushes, i.e. the panel
// visibly flashes to black THEN to white — read by the eye as two flashes. The
// Fast path skips the black flush entirely (white-only settle): a single light
// flash that clears prior ink well enough for text, leaving mild ghosting that
// the periodic Full clear (driven off the reader's refresh-frequency counter)
// mops up. `grayLevels` keeps a minimum full cycle for the 4-bpp grayscale draw,
// whose LUT assumes a white-cleared glass — a white-only settle there skews the
// gray shades, not just ghosts.
void clearForMode(RefreshMode mode, bool grayLevels) {
  const Rect_t full = epd_full_screen();
  switch (mode) {
    case RefreshMode::Full:
      epd_clear();  // 4 cycles @ 50us: strongest deghost
      break;
    case RefreshMode::Half:
      epd_clear_area_cycles(full, 1, 50);  // one black+white cycle
      break;
    default:  // Fast
      if (grayLevels) {
        epd_clear_area_cycles(full, 1, 50);  // gray needs a real white base
      } else {
        // Light deghost, the middle ground between a white-only settle (no flash
        // but visible ghosting) and a full black+white cycle (Half). A few dark
        // pushes darken the glass only partway — a brief faint-gray flash, not
        // full black — which knocks old ink down far better than white-only;
        // the white pushes then settle toward white before BLACK_ON_WHITE draws.
        // Tune kDarkPushes up toward 4 for less ghosting / more flash, down to 0
        // for the old white-only behavior.
        constexpr int kDarkPushes = 2, kWhitePushes = 4;
        for (int i = 0; i < kDarkPushes; ++i) epd_push_pixels(full, 50, 0);
        for (int i = 0; i < kWhitePushes; ++i) epd_push_pixels(full, 50, 1);
      }
      break;
  }
}

}  // namespace
#endif  // FREEINK_DRIVER_EPD47

PanelGeometry Epd47Driver::geometry() const {
  const uint16_t w = BoardConfig::ACTIVE.displayWidth;
  const uint16_t h = BoardConfig::ACTIVE.displayHeight;
  const uint16_t wb = w / 8;
  return {w, h, wb, static_cast<uint32_t>(wb) * h};
}

void Epd47Driver::begin(EpdBus& bus) {
  (void)bus;
#if FREEINK_DRIVER_EPD47
  static bool inited = false;
  if (!inited) {
    epd_init();  // vendor init: shift register, LCD bus, RMT, conversion LUT
    inited = true;
  }
  g_w = BoardConfig::ACTIVE.displayWidth;
  g_h = BoardConfig::ACTIVE.displayHeight;
  g_wb = g_w / 8;
  const size_t stagingBytes = static_cast<size_t>(g_w / 2) * g_h;
  const size_t planeBytes = static_cast<size_t>(g_wb) * g_h;
  if (!g_staging) g_staging = static_cast<uint8_t*>(heap_caps_malloc(stagingBytes, MALLOC_CAP_SPIRAM));
  if (!g_lsb) g_lsb = static_cast<uint8_t*>(heap_caps_malloc(planeBytes, MALLOC_CAP_SPIRAM));
  if (!g_msb) g_msb = static_cast<uint8_t*>(heap_caps_malloc(planeBytes, MALLOC_CAP_SPIRAM));
#endif
}

void Epd47Driver::display(EpdBus& bus, const uint8_t* fb, const uint8_t* prev, RefreshMode mode, bool turnOff) {
  (void)bus;
  (void)prev;
#if FREEINK_DRIVER_EPD47
  if (!g_staging) return;
  fillStagingBw(fb);
  ensurePower(true);
  // Every vendor demo (drawImages/demo/screen_repair) flashes the area before
  // epd_draw_image — this panel has no on-glass controller to hold a waveform
  // history, so a draw with no preceding clear just overlays new ink on
  // whatever was already there and never actually clears. RefreshMode trades off
  // how thorough that flash is; see clearForMode (Fast = one light settle,
  // Full = a complete deghost).
  clearForMode(mode, /*grayLevels=*/false);
  drawStaging(BLACK_ON_WHITE);
  // Always power the panel down, ignoring turnOff: the app-facing default is
  // turnOffScreen=false everywhere (tuned for on-glass-controller panels where
  // staying powered preserves controller RAM). This panel is controller-less
  // and bistable — rails on between updates buy nothing and cost ~70 mA awake
  // (and ~12 mA through sleep if left in the epd_poweroff() latch state);
  // ensurePower(true) re-ramps in under a millisecond on the next draw.
  (void)turnOff;
  ensurePower(false);
#else
  (void)fb;
  (void)mode;
  (void)turnOff;
#endif
}

void Epd47Driver::copyGrayscaleLsb(EpdBus& bus, const uint8_t* lsb) {
  (void)bus;
#if FREEINK_DRIVER_EPD47
  if (g_lsb && lsb) memcpy(g_lsb, lsb, static_cast<size_t>(g_wb) * g_h);
#else
  (void)lsb;
#endif
}

void Epd47Driver::copyGrayscaleMsb(EpdBus& bus, const uint8_t* msb) {
  (void)bus;
#if FREEINK_DRIVER_EPD47
  if (g_msb && msb) memcpy(g_msb, msb, static_cast<size_t>(g_wb) * g_h);
#else
  (void)msb;
#endif
}

void Epd47Driver::writeGrayscalePlaneStrip(EpdBus& bus, GrayPlane plane, const uint8_t* rows, uint16_t yStart,
                                           uint16_t numRows) {
  (void)bus;
#if FREEINK_DRIVER_EPD47
  uint8_t* dstPlane = (plane == GrayPlane::Lsb) ? g_lsb : g_msb;
  if (!dstPlane || !rows) return;
  const uint32_t offset = static_cast<uint32_t>(yStart) * g_wb;
  memcpy(dstPlane + offset, rows, static_cast<size_t>(numRows) * g_wb);
#else
  (void)plane;
  (void)rows;
  (void)yStart;
  (void)numRows;
#endif
}

void Epd47Driver::displayGray(EpdBus& bus, const uint8_t* fb, bool turnOff, const unsigned char* lut,
                              bool factoryMode) {
  (void)bus;
  (void)lut;
  (void)factoryMode;
#if FREEINK_DRIVER_EPD47
  if (!g_staging) return;
  fillStagingGray(fb);  // combine base + LSB/MSB planes -> 4-level gray
  ensurePower(true);
  // Sole deghost of the page turn: grayscaleNeedsBwPrime() is false, so the app
  // skips the pre-grayscale BW panel refresh and this is the only clear before
  // the draw. Strength comes from the app's refresh-frequency cadence via
  // setGrayscaleRefreshMode(): Fast/Half do one white+black cycle (a single
  // deghost, half the old 2-cycle flashing) and Full runs epd_clear() to fully
  // mop up accumulated ghosting every N pages. grayLevels=true keeps a real
  // white base so the 4-bpp LUT renders correct shades.
  clearForMode(_grayRefreshMode, /*grayLevels=*/true);
  _grayRefreshMode = RefreshMode::Fast;  // consume; default back to quick
  drawStaging(BLACK_ON_WHITE);
  // Unconditional power-down — see display() above for why turnOff is ignored
  // on this controller-less panel.
  (void)turnOff;
  ensurePower(false);
#else
  (void)fb;
  (void)turnOff;
#endif
}

void Epd47Driver::deepSleep(EpdBus& bus) {
  (void)bus;
#if FREEINK_DRIVER_EPD47
  // End on the vendor's all-zeros latch. IMPORTANT (bench-measured on real
  // v2.4 hardware): the epd_poweroff() end state (power_disable +
  // ep_scan_direction lines driven HIGH by the 4094) is NOT equivalent to the
  // all-zeros latch — it burns ~12 mA straight through deep sleep, vs
  // ~0.86 mA for all-zeros. If the panel is somehow still powered, stage the
  // rails down gently first; normally ensurePower(false) already left the
  // latch at all-zeros and this is just a defensive re-latch.
  if (g_powered) {
    epd_poweroff();
    g_powered = false;
    delay(150);  // let the panel rail caps bleed before the final latch
  }
  epd_poweroff_all();  // vendor deep-sleep latch state (all-off, quiescent)
#endif
}

PanelDriver& epd47Driver() {
  static Epd47Driver instance;
  return instance;
}

}  // namespace freeink
