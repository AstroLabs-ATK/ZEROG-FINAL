// ZERO-G HUD core: frame-rate meter, CPU-load meter, small bitmap font and an overlay that draws into an ABGR8888 framebuffer.
// Header-only and platform-free: the Vita plugin only feeds it timestamps, idle clocks and the framebuffer pointer.
// Safety rules: the overlay only writes inside [0,width) x [0,height) of the buffer it was given, never reads outside it,
// and does nothing for any pixel format other than ABGR8888 (the format the Vita's display calls 0).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace zerog {
namespace hud {

constexpr uint32_t kHudMagic = 0x5A474855u;  // 'ZGHU'

struct Config {                 // saved by the settings app, read by the plugin
  uint32_t magic = kHudMagic;
  uint8_t enabled = 1;
  uint8_t corner = 0;           // 0 top-left, 1 top-right (one line along the top edge)
  uint8_t scale = 1;            // 1..3 pixel multiplier
  uint8_t showFps = 1, showCpu = 1, showTemp = 1;
  uint8_t celsius = 1;          // 0 = Fahrenheit
  uint8_t pad[2] = {0, 0};
};
inline void sanitize(Config& c) {
  if (c.magic != kHudMagic) c = Config();
  if (c.corner > 1) c.corner = 0;
  if (c.scale < 1) c.scale = 1;
  if (c.scale > 3) c.scale = 3;
  c.enabled = c.enabled ? 1 : 0; c.showFps = c.showFps ? 1 : 0; c.showCpu = c.showCpu ? 1 : 0; c.showTemp = c.showTemp ? 1 : 0; c.celsius = c.celsius ? 1 : 0;
}

// ---- frame rate: average over the last ~0.5 s of frame presents, plus the slowest frame in that window ----
class FpsMeter {
 public:
  // Call once per presented frame with a monotonic microsecond timestamp.
  void frame(uint64_t nowUs) {
    if (last_ != 0 && nowUs > last_) {
      const uint32_t dt = uint32_t(nowUs - last_ > 1000000 ? 1000000 : nowUs - last_);
      sum_ += dt; ++n_; if (dt > worst_) worst_ = dt;
      if (sum_ >= 500000) { fps_ = float(n_) * 1e6f / float(sum_); worstMs_ = float(worst_) * 1e-3f; sum_ = 0; n_ = 0; worst_ = 0; }
    }
    last_ = nowUs;
  }
  // No frames for over a second means the game stopped presenting (menu, loading): report 0.
  float fps(uint64_t nowUs) const { return (last_ == 0 || nowUs - last_ > 1000000) ? 0.f : fps_; }
  float worstFrameMs() const { return worstMs_; }
 private:
  uint64_t last_ = 0; uint32_t sum_ = 0, n_ = 0, worst_ = 0; float fps_ = 0.f, worstMs_ = 0.f;
};

// ---- CPU load: per core from the idle-clock counters (microseconds of idle time) ----
class CpuMeter {
 public:
  static constexpr int kCores = 4;
  // idleUs[i] = cumulative idle time of core i; activeMask bit i = core i usable by the running game. Call about twice a second.
  void sample(uint64_t nowUs, const uint64_t idleUs[kCores], uint32_t activeMask) {
    if (lastNow_ != 0 && nowUs > lastNow_) {
      const double dt = double(nowUs - lastNow_);
      double sum = 0; int n = 0;
      for (int i = 0; i < kCores; ++i) {
        if (!(activeMask & (1u << i))) { pct_[i] = -1.f; continue; }
        double idle = idleUs[i] >= lastIdle_[i] ? double(idleUs[i] - lastIdle_[i]) : 0.0;
        double u = 100.0 * (1.0 - idle / dt);
        pct_[i] = float(u < 0 ? 0 : (u > 100 ? 100 : u));
        sum += pct_[i]; ++n;
      }
      avg_ = n ? float(sum / n) : 0.f;
      peak_ = 0.f; for (int i = 0; i < kCores; ++i) if (pct_[i] > peak_) peak_ = pct_[i];
    }
    lastNow_ = nowUs; for (int i = 0; i < kCores; ++i) lastIdle_[i] = idleUs[i];
  }
  float average() const { return avg_; }   // mean over the active cores
  float busiest() const { return peak_; }  // busiest single core: what limits a mostly single-threaded game
  float core(int i) const { return (i >= 0 && i < kCores) ? pct_[i] : -1.f; }
 private:
  uint64_t lastNow_ = 0, lastIdle_[kCores] = {0, 0, 0, 0}; float pct_[kCores] = {-1, -1, -1, -1}, avg_ = 0.f, peak_ = 0.f;
};

// ---- 5x7 font, drawn from readable art so it can be checked by eye ----
struct Glyph { char ch; const char* rows[7]; };
inline const Glyph* glyphTable(int* n) {
  static const Glyph g[] = {
    {'0',{".###.","#...#","#..##","#.#.#","##..#","#...#",".###."}}, {'1',{"..#..",".##..","..#..","..#..","..#..","..#..",".###."}},
    {'2',{".###.","#...#","....#","...#.","..#..",".#...","#####"}}, {'3',{".###.","#...#","....#","..##.","....#","#...#",".###."}},
    {'4',{"...#.","..##.",".#.#.","#..#.","#####","...#.","...#."}}, {'5',{"#####","#....","####.","....#","....#","#...#",".###."}},
    {'6',{"..##.",".#...","#....","####.","#...#","#...#",".###."}}, {'7',{"#####","....#","...#.","..#..",".#...",".#...",".#..."}},
    {'8',{".###.","#...#","#...#",".###.","#...#","#...#",".###."}}, {'9',{".###.","#...#","#...#",".####","....#","...#.",".##.."}},
    {'A',{".###.","#...#","#...#","#####","#...#","#...#","#...#"}}, {'B',{"####.","#...#","#...#","####.","#...#","#...#","####."}},
    {'C',{".###.","#...#","#....","#....","#....","#...#",".###."}}, {'D',{"####.","#...#","#...#","#...#","#...#","#...#","####."}},
    {'E',{"#####","#....","#....","####.","#....","#....","#####"}}, {'F',{"#####","#....","#....","####.","#....","#....","#...."}},
    {'G',{".###.","#...#","#....","#.###","#...#","#...#",".####"}}, {'H',{"#...#","#...#","#...#","#####","#...#","#...#","#...#"}},
    {'I',{".###.","..#..","..#..","..#..","..#..","..#..",".###."}}, {'K',{"#...#","#..#.","#.#..","##...","#.#..","#..#.","#...#"}},
    {'L',{"#....","#....","#....","#....","#....","#....","#####"}}, {'M',{"#...#","##.##","#.#.#","#.#.#","#...#","#...#","#...#"}},
    {'N',{"#...#","##..#","#.#.#","#..##","#...#","#...#","#...#"}}, {'O',{".###.","#...#","#...#","#...#","#...#","#...#",".###."}},
    {'P',{"####.","#...#","#...#","####.","#....","#....","#...."}}, {'R',{"####.","#...#","#...#","####.","#.#..","#..#.","#...#"}},
    {'S',{".####","#....","#....",".###.","....#","....#","####."}}, {'T',{"#####","..#..","..#..","..#..","..#..","..#..","..#.."}},
    {'U',{"#...#","#...#","#...#","#...#","#...#","#...#",".###."}}, {'V',{"#...#","#...#","#...#","#...#","#...#",".#.#.","..#.."}},
    {'W',{"#...#","#...#","#...#","#.#.#","#.#.#","##.##","#...#"}}, {'X',{"#...#","#...#",".#.#.","..#..",".#.#.","#...#","#...#"}},
    {'Y',{"#...#","#...#",".#.#.","..#..","..#..","..#..","..#.."}}, {'Z',{"#####","....#","...#.","..#..",".#...","#....","#####"}},
    {'%',{"##..#","##..#","...#.","..#..",".#...","#..##","#..##"}}, {'.',{".....",".....",".....",".....",".....",".##..",".##.."}},
    {':',{".....",".##..",".##..",".....",".##..",".##..","....."}}, {'-',{".....",".....",".....","#####",".....",".....","....."}},
    {'/',{"....#","....#","...#.","..#..",".#...","#....","#...."}}, {'+',{".....","..#..","..#..","#####","..#..","..#..","....."}},
    {'*',{".##..","#..#.","#..#.",".##..",".....",".....","....."}},   // degree sign for temperatures
    {' ',{".....",".....",".....",".....",".....",".....","....."}},
  };
  *n = int(sizeof g / sizeof g[0]);
  return g;
}
inline const Glyph* findGlyph(char c) {
  int n; const Glyph* t = glyphTable(&n);
  if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  for (int i = 0; i < n; ++i) if (t[i].ch == c) return &t[i];
  return nullptr;
}
constexpr int kGlyphW = 5, kGlyphH = 7, kAdvance = 7;   // text is drawn bold: each glyph is 6 px wide (5 + 1 smear), 1 px gap
inline int textWidth(const char* s, int scale) { return int(std::strlen(s)) * kAdvance * scale - scale; }

constexpr uint32_t kMagenta = 0xFF7814C8u;   // ABGR: deep vintage magenta, RGB(200, 20, 120)
constexpr uint32_t kOutline = 0xFF000000u;

// ---- framebuffer drawing (ABGR8888 only) ----
struct Surface { uint32_t* px; int width, height, pitchPx; };

inline void fillRect(const Surface& s, int x, int y, int w, int h, uint32_t abgr, int alphaPct) {
  if (!s.px || alphaPct <= 0) return;
  const int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > s.width ? s.width : x + w, y1 = y + h > s.height ? s.height : y + h;
  const uint32_t a = uint32_t(alphaPct > 100 ? 100 : alphaPct);
  for (int yy = y0; yy < y1; ++yy) {
    uint32_t* row = s.px + size_t(yy) * size_t(s.pitchPx);
    for (int xx = x0; xx < x1; ++xx) {
      const uint32_t d = row[xx];
      auto mix = [&](int sh) { uint32_t sc = (abgr >> sh) & 255, dc = (d >> sh) & 255; return ((sc * a + dc * (100 - a)) / 100) << sh; };
      row[xx] = 0xFF000000u | mix(0) | mix(8) | mix(16);
    }
  }
}
// Bold text: every lit pixel is smeared one pixel to the right; `outline` adds a 1 px dark edge so it stays readable on any scene.
inline void drawGlyphs(const Surface& s, int x, int y, const char* str, int scale, uint32_t abgr) {
  for (; *str; ++str, x += kAdvance * scale) {
    const Glyph* g = findGlyph(*str);
    if (!g) continue;
    for (int r = 0; r < kGlyphH; ++r)
      for (int c = 0; c < kGlyphW; ++c)
        if (g->rows[r][c] == '#') fillRect(s, x + c * scale, y + r * scale, 2 * scale, scale, abgr, 100);
  }
}
inline void drawText(const Surface& s, int x, int y, const char* str, int scale, uint32_t abgr, bool outline = true) {
  if (outline) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) if (dx || dy) drawGlyphs(s, x + dx * scale, y + dy * scale, str, scale, kOutline);
  drawGlyphs(s, x, y, str, scale, abgr);
}

struct Readout { float fps = 0, cpuAvg = 0, cpuBusiest = 0; int armMHz = 0; float tempC = -1; };

// One line: "60 FPS  CPU 45%  38*C". Returns 0 if nothing is enabled. Written without snprintf: the Vita plugin links no initialised libc.
inline char* putStr(char* p, char* end, const char* s) { while (*s && p + 1 < end) *p++ = *s++; *p = 0; return p; }
inline char* putInt(char* p, char* end, int v) {
  char t[12]; int n = 0; bool neg = v < 0; unsigned u = neg ? 0u - unsigned(v) : unsigned(v);
  do { t[n++] = char('0' + u % 10); u /= 10; } while (u && n < 11);
  if (neg && p + 1 < end) *p++ = '-';
  while (n && p + 1 < end) *p++ = t[--n];
  *p = 0; return p;
}
inline int roundi(float x) { return int(x + (x < 0 ? -0.5f : 0.5f)); }
inline int formatLine(const Config& c, const Readout& r, char* out, size_t n) {
  char* p = out; char* end = out + n; out[0] = 0;
  auto sep = [&]() { if (p != out) p = putStr(p, end, "  "); };
  if (c.showFps) { sep(); p = putInt(p, end, roundi(r.fps)); p = putStr(p, end, " FPS"); }
  if (c.showCpu) { sep(); p = putStr(p, end, "CPU "); p = putInt(p, end, roundi(r.cpuBusiest)); p = putStr(p, end, "%"); }
  if (c.showTemp) {
    sep();
    if (r.tempC < -50) p = putStr(p, end, "--*C");
    else if (c.celsius) { p = putInt(p, end, roundi(r.tempC)); p = putStr(p, end, "*C"); }
    else { p = putInt(p, end, roundi(r.tempC * 9.f / 5.f + 32.f)); p = putStr(p, end, "*F"); }
  }
  return out[0] ? 1 : 0;
}

// No background box: bold deep-magenta text with a thin dark edge, one line along the top of the screen.
inline void draw(const Surface& s, const Config& c, const Readout& r) {
  if (!c.enabled || !s.px || s.width < 64 || s.height < 64 || s.pitchPx < s.width) return;
  char line[64];
  if (!formatLine(c, r, line, sizeof line)) return;
  const int sc = c.scale, w = textWidth(line, sc) + sc, margin = 8;
  const int x = c.corner ? s.width - w - margin : margin, y = margin;
  drawText(s, x, y, line, sc, kMagenta, true);
}

}  // namespace hud
}  // namespace zerog
