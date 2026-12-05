// Tests for include/zerog/hud.h
#include <chrono>
#include <vector>
#include <cmath>
#include "harness.h"
#include "zerog/hud.h"
using namespace zerog::hud;

void run_hud() {
  // HU1 fps meter: steady rates, stall, irregular frames
  { FpsMeter m; uint64_t t = 1000; for (int i = 0; i < 200; ++i) { t += 16667; m.frame(t); }
    const float a = m.fps(t);
    FpsMeter m30; t = 5; for (int i = 0; i < 100; ++i) { t += 33333; m30.frame(t); }
    FpsMeter mj; t = 5; for (int i = 0; i < 200; ++i) { t += (i % 10 == 9) ? 50000 : 16000; mj.frame(t); }
    TRUE_("HU1a", "hud", "60 fps stream reads 59.5..60.5", a > 59.5f && a < 60.5f);
    TRUE_("HU1b", "hud", "30 fps stream reads 29.5..30.5", m30.fps(t) > 29.5f && m30.fps(100000000ull) == 0.f);
    TRUE_("HU1c", "hud", "no frame for >1 s reads 0 (menu/loading)", m.fps(t + 1100000) == 0.f);
    TRUE_("HU1d", "hud", "the slowest frame in the window is reported (50 ms hitch)", mj.worstFrameMs() > 49.f && mj.worstFrameMs() < 51.f);
    FpsMeter z; z.frame(0); z.frame(0); z.frame(10);
    TRUE_("HU1e", "hud", "zero or repeated timestamps do not crash or divide by zero", std::isfinite(z.fps(10))); }
  // HU2 cpu meter
  { CpuMeter m; uint64_t idle[4] = {0, 0, 0, 0}; uint64_t t = 1000000;
    m.sample(t, idle, 0xF);
    t += 500000; idle[0] += 250000; idle[1] += 500000; idle[2] += 0; idle[3] += 400000;
    m.sample(t, idle, 0x7);   // core 3 not available to the game
    TRUE_("HU2a", "hud", "per-core load from idle deltas: 50, 0, 100", std::fabs(m.core(0) - 50) < 0.1f && std::fabs(m.core(1)) < 0.1f && std::fabs(m.core(2) - 100) < 0.1f);
    TRUE_("HU2b", "hud", "an unavailable core is excluded (-1) from the average", m.core(3) < 0 && std::fabs(m.average() - 50) < 0.1f && std::fabs(m.busiest() - 100) < 0.1f);
    uint64_t back[4] = {0, 0, 0, 0}; m.sample(t + 500000, back, 0xF);   // counters went backwards
    bool ok = true; for (int i = 0; i < 4; ++i) ok = ok && m.core(i) >= 0 && m.core(i) <= 100;
    TRUE_("HU2c", "hud", "counters that go backwards give a value in 0..100, not garbage", ok);
    uint64_t huge[4] = {1u << 30, 1u << 30, 1u << 30, 1u << 30}; m.sample(t + 600000, huge, 0xF);
    TRUE_("HU2d", "hud", "idle time larger than elapsed time clamps to 0 %", m.core(0) == 0.f); }
  // HU3 font table
  { int n; const Glyph* g = glyphTable(&n); bool ok = n > 30;
    for (int i = 0; i < n; ++i) for (int r = 0; r < 7; ++r) ok = ok && g[i].rows[r] && std::strlen(g[i].rows[r]) == 5;
    bool uniq = true; for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) uniq = uniq && g[i].ch != g[j].ch;
    TRUE_("HU3a", "hud", "every glyph is 5 wide x 7 tall and characters are unique", ok && uniq);
    bool distinct = true; for (int i = 0; i < n; ++i) for (int j = i + 1; j < n; ++j) { bool same = true; for (int r = 0; r < 7; ++r) same = same && !std::strcmp(g[i].rows[r], g[j].rows[r]); distinct = distinct && !same; }
    TRUE_("HU3b", "hud", "no two glyph shapes are identical", distinct); }
  // HU4 text formatting only uses characters that have glyphs
  { Config c; Readout r; r.fps = 59.6f; r.cpuBusiest = 87.4f; r.tempC = 38.2f; bool ok = true; char line[64];
    for (int cel = 0; cel < 2; ++cel) for (int mask = 1; mask < 8; ++mask) {
      c.celsius = cel; c.showFps = mask & 1; c.showCpu = (mask >> 1) & 1; c.showTemp = (mask >> 2) & 1;
      ok = ok && formatLine(c, r, line, sizeof line) == 1; for (const char* p = line; *p; ++p) ok = ok && findGlyph(*p); }
    TRUE_("HU4a", "hud", "all 14 item/unit combinations use only drawable characters", ok);
    c = Config(); formatLine(c, r, line, sizeof line);
    TRUE_("HU4b", "hud", "default line reads '60 FPS  CPU 87%  38*C' (no GPU item)", !std::strcmp(line, "60 FPS  CPU 87%  38*C"));
    c.celsius = 0; formatLine(c, r, line, sizeof line); TRUE_("HU4c", "hud", "Fahrenheit conversion (38.2 C = 101 F)", std::strstr(line, "101*F") != nullptr);
    c.celsius = 1; r.tempC = -100; formatLine(c, r, line, sizeof line); TRUE_("HU4d", "hud", "missing temperature shows a placeholder", std::strstr(line, "--*C") != nullptr);
    c.showFps = c.showCpu = c.showTemp = 0; TRUE_("HU4e", "hud", "nothing enabled draws nothing", formatLine(c, r, line, sizeof line) == 0); }
  // HU5 drawing never writes outside the surface; the result has magenta text and no background box
  { bool ok = true; int drawn = 0, boxed = 0;
    const int sizes[][2] = {{960, 544}, {640, 368}, {64, 64}, {100, 70}};
    for (auto& sz : sizes) for (int side = 0; side < 2; ++side) for (int scale = 1; scale <= 3; ++scale) {
      const int w = sz[0], h = sz[1], pitch = ((w + 63) / 64) * 64 + 64, guard = 4096;
      std::vector<uint32_t> buf(size_t(guard) + size_t(pitch) * h + guard, 0x12345678u);
      Surface s{buf.data() + guard, w, h, pitch};
      Config c; c.corner = uint8_t(side); c.scale = uint8_t(scale); Readout r; r.fps = 60; r.cpuBusiest = 100; r.tempC = 45;
      draw(s, c, r);
      for (int i = 0; i < guard; ++i) ok = ok && buf[size_t(i)] == 0x12345678u && buf[buf.size() - 1 - size_t(i)] == 0x12345678u;
      for (int y = 0; y < h; ++y) for (int x = w; x < pitch; ++x) ok = ok && buf[size_t(guard) + size_t(y) * pitch + x] == 0x12345678u;
      bool any = false, mag = false; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { uint32_t v = buf[size_t(guard) + size_t(y) * pitch + x]; if (v != 0x12345678u) { any = true; if (v == kMagenta) mag = true; else if (v != kOutline) ++boxed; } }
      drawn += any && mag; }
    TRUE_("HU5a", "hud", "no write outside the visible area, across 4 sizes x 2 sides x 3 scales", ok);
    TRUE_("HU5b", "hud", "it draws magenta text in every case", drawn == 4 * 2 * 3);
    TRUE_("HU5c", "hud", "only magenta and the dark edge are written: no background box, no grey", boxed == 0); }
  // HU5d text is bold: every lit glyph pixel is smeared sideways, so a 1 px vertical stroke is at least 2 px wide
  { std::vector<uint32_t> buf(64 * 64, 0); Surface s{buf.data(), 64, 64, 64}; drawText(s, 10, 10, "1", 1, kMagenta, false);
    int minRun = 99; for (int y = 10; y < 17; ++y) { int run = 0, best = 99; for (int x = 0; x < 64; ++x) { if (buf[size_t(y) * 64 + x] == kMagenta) ++run; else if (run) { best = std::min(best, run); run = 0; } } if (best < minRun) minRun = best; }
    TRUE_("HU5d", "hud", "strokes are at least 2 px wide (bold)", minRun >= 2); }
  // HU6 fillRect clipping with extreme rectangles; disabled / bad surfaces
  { std::vector<uint32_t> buf(64 * 64, 0); Surface s{buf.data(), 64, 64, 64};
    fillRect(s, -1000, -1000, 5000, 5000, 0xFFFFFFFFu, 100); bool all = true; for (uint32_t v : buf) all = all && v == 0xFFFFFFFFu;
    fillRect(s, 60, 60, 1 << 28, 1 << 28, 0xFF000000u, 50); fillRect(s, 1 << 30, 5, 10, 10, 0, 100); fillRect(s, -5, -5, -5, -5, 0, 100);
    TRUE_("HU6a", "hud", "huge, negative and far-off rectangles are clipped safely", all);
    std::vector<uint32_t> b2(64 * 64, 7); Surface s2{b2.data(), 64, 64, 64}; Config c; c.enabled = 0; draw(s2, c, Readout());
    Surface bad{nullptr, 960, 544, 960}; c.enabled = 1; draw(bad, c, Readout()); Surface small{b2.data(), 32, 32, 32}; draw(small, c, Readout());
    Surface badPitch{b2.data(), 64, 64, 10}; draw(badPitch, c, Readout()); bool same = true; for (uint32_t v : b2) same = same && v == 7;
    TRUE_("HU6b", "hud", "disabled, null, tiny or inconsistent surfaces are left untouched", same); }
  // HU7 config
  { Config c; c.magic = 5; c.corner = 9; c.scale = 0; sanitize(c);
    Config d; d.scale = 7; d.corner = 1; sanitize(d);
    TRUE_("HU7", "hud", "sanitize resets a wrong header and clamps side and size", c.magic == kHudMagic && c.corner == 0 && c.scale == 1 && d.scale == 3 && d.corner == 1); }
  // HU8 PC cost of one overlay draw
  { std::vector<uint32_t> buf(960 * 544, 0); Surface s{buf.data(), 960, 544, 960}; Config c; Readout r; r.fps = 60; r.cpuBusiest = 50; r.tempC = 36;
    auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 200; ++i) draw(s, c, r); double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 200;
    INFO_("HU8", "hud", "PC cost of one overlay draw (scale 1)", us, "us"); }
}
