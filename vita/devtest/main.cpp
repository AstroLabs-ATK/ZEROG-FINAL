// ZERO-G TEST: controller, touch and motion tests, screen colour tests and a pixel finder for dead or stuck pixels.
//
// Honest limits: dead pixels cannot be repaired by software. The pixel finder only records where they are, in
// ux0:data/zerog_hud/pixels.txt. The HUD plugin can then lighten the four neighbours of a dark dot (960x544 frames only), which
// makes it less visible; it does not remove it. Stuck-bright pixels get no concealment. The pixel exerciser is EXPERIMENTAL: some
// people report that flashing colours can free a stuck pixel on LCD panels, but this is an OLED and there is no proof it helps.
// Nothing here has been run on a Vita until a log or your own report says so.
//
// Controls: hold SELECT and press left/right to change page. Hold SELECT + START for 1 s to quit.
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/motion.h>
#include <psp2/touch.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "../common/vitafs.h"
#include "zerog/devtest.h"
#include "zerog/palette.h"

namespace pal = zerog::pal;
namespace dt = zerog::devtest;

static const char* kRoot = "ux0:data/zerog_hud";
static const char* kPixels = "ux0:data/zerog_hud/pixels.txt";
static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

enum Page { kButtons, kTouch, kMotion, kColours, kPixelFinder, kExercise, kPages };
static const char* kPageNames[kPages] = {"Buttons and sticks", "Touch", "Motion", "Screen colours", "Pixel finder", "Pixel exerciser"};

// ---- buttons -------------------------------------------------------------------------------------------------------------------------
struct Btn { unsigned mask; const char* name; };
static const Btn kBtns[] = {{SCE_CTRL_UP, "Up"}, {SCE_CTRL_DOWN, "Down"}, {SCE_CTRL_LEFT, "Left"}, {SCE_CTRL_RIGHT, "Right"},
  {SCE_CTRL_TRIANGLE, "Triangle"}, {SCE_CTRL_CIRCLE, "Circle"}, {SCE_CTRL_CROSS, "Cross"}, {SCE_CTRL_SQUARE, "Square"},
  {SCE_CTRL_LTRIGGER, "L"}, {SCE_CTRL_RTRIGGER, "R"}, {SCE_CTRL_START, "Start"}, {SCE_CTRL_SELECT, "Select"}, {SCE_CTRL_PSBUTTON, "PS"}};
static const int kBtnN = int(sizeof kBtns / sizeof kBtns[0]);
static unsigned gSeen = 0;   // buttons that have been pressed at least once on this page

static void stickBox(float cx, float cy, int x, int y, const char* label) {
  vita2d_draw_rectangle(cx - 66, cy - 66, 132, 132, pal::panel);
  vita2d_draw_rectangle(cx - 66, cy, 132, 1, pal::dim); vita2d_draw_rectangle(cx, cy - 66, 1, 132, pal::dim);
  vita2d_draw_fill_circle(cx + (x - 128) * 66.f / 128.f, cy + (y - 128) * 66.f / 128.f, 6, pal::rubellite);
  char b[64]; snprintf(b, sizeof b, "%s  x %d  y %d", label, x, y); text(cx - 66, cy + 92, pal::text, 0.75f, b);
}

static dt::StickRest gRestL, gRestR;
static void drawButtons(const SceCtrlData& pad) {
  text(40, 70, pal::rubellite, 1.2f, "Buttons and sticks");
  for (int i = 0; i < kBtnN; ++i) {
    const int col = i % 5, row = i / 5; const float x = 40.f + col * 120.f, y = 100.f + row * 44.f;
    const bool on = (pad.buttons & kBtns[i].mask) != 0, seen = (gSeen & kBtns[i].mask) != 0;
    vita2d_draw_rectangle(x, y, 108, 34, on ? pal::emerald : (seen ? pal::panel : pal::recess));
    text(x + 8, y + 24, on ? pal::moonstone : (seen ? pal::text : pal::dim), 0.8f, kBtns[i].name);
  }
  stickBox(150, 340, pad.lx, pad.ly, "Left"); stickBox(450, 340, pad.rx, pad.ry, "Right");
  // rest test results
  const dt::StickRest* r[2] = {&gRestL, &gRestR}; const char* nm[2] = {"Left stick", "Right stick"};
  for (int i = 0; i < 2; ++i) {
    char b[160]; const float x = 640.f, y = 150.f + i * 80.f;
    if (r[i]->running) snprintf(b, sizeof b, "%s: measuring %.0f s, hands off", nm[i], dt::StickRest::kSeconds - r[i]->t);
    else if (r[i]->done()) snprintf(b, sizeof b, "%s: moved at most %d counts, rests %d off centre", nm[i], r[i]->worst(), r[i]->centreOffset());
    else snprintf(b, sizeof b, "%s: not measured", nm[i]);
    text(x, y, pal::text, 0.7f, b);
    if (r[i]->done()) text(x, y + 26, dt::driftClass(r[i]->worst()) == 0 ? pal::emerald : (dt::driftClass(r[i]->worst()) == 1 ? pal::citrine : pal::ruby), 0.7f, dt::driftText(dt::driftClass(r[i]->worst())));
  }
  text(640, 330, pal::dim, 0.7f, "Triangle: measure both sticks for 5 s.");
  text(640, 352, pal::dim, 0.7f, "Let go of the sticks first. The limits are");
  text(640, 374, pal::dim, 0.7f, "rules of thumb, not a Sony specification.");
  text(640, 410, pal::dim, 0.7f, "Dim names = never pressed on this page.");
}

// ---- touch ---------------------------------------------------------------------------------------------------------------------------
static int gMaxTouch[2] = {0, 0};
static void drawTouch() {
  text(40, 70, pal::rubellite, 1.2f, "Touch");
  const char* nm[2] = {"Front", "Back"}; const float w[2] = {1920.f, 1919.f}, h[2] = {1088.f, 890.f};
  for (int p = 0; p < 2; ++p) {
    SceTouchData td; memset(&td, 0, sizeof td); sceTouchPeek(p, &td, 1);
    const float bx = 40.f + p * 450.f, by = 110.f, bw = 420.f, bh = 340.f;
    vita2d_draw_rectangle(bx, by, bw, bh, pal::panel);
    const int n = int(td.reportNum); gMaxTouch[p] = std::max(gMaxTouch[p], n);
    for (int i = 0; i < n && i < SCE_TOUCH_MAX_REPORT; ++i)
      vita2d_draw_fill_circle(bx + td.report[i].x / w[p] * bw, by + td.report[i].y / h[p] * bh, 10, i == 0 ? pal::rubellite : pal::sapphire);
    char b[96]; snprintf(b, sizeof b, "%s panel: %d points now, most seen %d", nm[p], n, gMaxTouch[p]); text(bx, by + bh + 28, pal::text, 0.75f, b);
  }
  text(40, 520, pal::dim, 0.7f, "Drag across every corner and edge. A gap that does not register means a dead zone.");
}

// ---- motion --------------------------------------------------------------------------------------------------------------------------
static void drawMotion() {
  SceMotionState ms; memset(&ms, 0, sizeof ms); sceMotionGetState(&ms);
  text(40, 70, pal::rubellite, 1.2f, "Motion");
  char b[128];
  snprintf(b, sizeof b, "Accelerometer (g):  x %+.3f   y %+.3f   z %+.3f", ms.acceleration.x, ms.acceleration.y, ms.acceleration.z); text(40, 140, pal::text, 0.9f, b);
  snprintf(b, sizeof b, "Gyro (rad/s):  x %+.3f   y %+.3f   z %+.3f", ms.angularVelocity.x, ms.angularVelocity.y, ms.angularVelocity.z); text(40, 190, pal::text, 0.9f, b);
  const float mag = sqrtf(ms.acceleration.x * ms.acceleration.x + ms.acceleration.y * ms.acceleration.y + ms.acceleration.z * ms.acceleration.z);
  snprintf(b, sizeof b, "Total pull: %.3f g (about 1.000 when lying still)", mag); text(40, 240, pal::text, 0.9f, b);
  text(40, 320, pal::dim, 0.75f, "Lay the Vita flat and still: the gyro should read close to zero on all three axes.");
  text(40, 346, pal::dim, 0.75f, "Tilt it and the numbers should follow smoothly, with no jumps.");
}

// ---- screen colours ------------------------------------------------------------------------------------------------------------------
static const int kColourN = 12; static int gColour = 0; static float gHint = 3.f;
static const char* kColourNames[kColourN] = {"Black", "White", "Red", "Green", "Blue", "Grey 50%", "Grey ramp", "Colour ramp", "Grid", "Checker", "Cyan", "Magenta"};
static void drawColours() {
  static const uint32_t solid[kColourN] = {pal::rgb(0, 0, 0), pal::rgb(255, 255, 255), pal::rgb(255, 0, 0), pal::rgb(0, 255, 0), pal::rgb(0, 0, 255), pal::rgb(128, 128, 128), 0, 0, 0, 0, pal::rgb(0, 255, 255), pal::rgb(255, 0, 255)};
  const int c = gColour;
  if (c == 6) { for (int i = 0; i < 32; ++i) { const int v = i * 255 / 31; vita2d_draw_rectangle(i * 30.f, 0, 30, 544, pal::rgb(uint8_t(v), uint8_t(v), uint8_t(v))); } }
  else if (c == 7) { for (int i = 0; i < 32; ++i) { const int v = i * 255 / 31;
      vita2d_draw_rectangle(i * 30.f, 0, 30, 181, pal::rgb(uint8_t(v), 0, 0)); vita2d_draw_rectangle(i * 30.f, 181, 30, 182, pal::rgb(0, uint8_t(v), 0)); vita2d_draw_rectangle(i * 30.f, 363, 30, 181, pal::rgb(0, 0, uint8_t(v))); } }
  else if (c == 8) { vita2d_draw_rectangle(0, 0, 960, 544, pal::rgb(0, 0, 0)); for (int x = 0; x < 960; x += 40) vita2d_draw_rectangle(float(x), 0, 1, 544, pal::rgb(200, 200, 200)); for (int y = 0; y < 544; y += 40) vita2d_draw_rectangle(0, float(y), 960, 1, pal::rgb(200, 200, 200)); }
  else if (c == 9) { for (int y = 0; y < 544; y += 34) for (int x = 0; x < 960; x += 60) vita2d_draw_rectangle(float(x), float(y), 60, 34, ((x / 60 + y / 34) & 1) ? pal::rgb(255, 255, 255) : pal::rgb(0, 0, 0)); }
  else vita2d_draw_rectangle(0, 0, 960, 544, solid[c]);
  if (gHint > 0.f) { vita2d_draw_rectangle(0, 500, 960, 44, pal::withAlpha(pal::rgb(0, 0, 0), 0.7f)); char b[96]; snprintf(b, sizeof b, "%s   Cross next   Circle previous", kColourNames[c]); text(20, 530, pal::moonstone, 0.8f, b); }
}

// ---- pixel finder --------------------------------------------------------------------------------------------------------------------
static std::vector<dt::Mark> gMarks; static int gCx = 480, gCy = 272; static int gBg = 0; static std::string gNote;
static const uint32_t kBgCols[5] = {pal::rgb(255, 255, 255), pal::rgb(0, 0, 0), pal::rgb(255, 0, 0), pal::rgb(0, 255, 0), pal::rgb(0, 0, 255)};
static void saveMarks() { zgfs::mkdirs(kRoot); gNote = zgfs::writeText(kPixels, dt::serialize(gMarks)) ? "saved" : "COULD NOT SAVE pixels.txt"; }
static void drawFinder() {
  const uint32_t bg = kBgCols[gBg]; vita2d_draw_rectangle(0, 0, 960, 544, bg);
  const uint32_t ink = (gBg == 0 || gBg == 3) ? pal::rgb(0, 0, 0) : pal::rgb(255, 255, 255);   // crosshair colour that stays visible on this background
  for (const dt::Mark& m : gMarks) { const uint32_t c = m.kind == 'D' ? pal::rgb(255, 0, 255) : pal::rgb(0, 200, 200); vita2d_draw_rectangle(m.x - 6.f, m.y - 6.f, 13, 1, c); vita2d_draw_rectangle(m.x - 6.f, m.y + 6.f, 13, 1, c); vita2d_draw_rectangle(m.x - 6.f, m.y - 6.f, 1, 13, c); vita2d_draw_rectangle(m.x + 6.f, m.y - 6.f, 1, 13, c); }
  // four ticks with a gap in the middle, so the pixel under the cursor stays visible
  const float x = float(gCx), y = float(gCy);
  vita2d_draw_rectangle(x - 20, y, 14, 1, ink); vita2d_draw_rectangle(x + 7, y, 14, 1, ink); vita2d_draw_rectangle(x, y - 20, 1, 14, ink); vita2d_draw_rectangle(x, y + 7, 1, 14, ink);
  const bool top = gCy > 272; const float ty = top ? 20.f : 500.f; char b[160];
  vita2d_draw_rectangle(10, ty - 16, 940, 44, pal::withAlpha(pal::rgb(0, 0, 0), 0.75f));
  snprintf(b, sizeof b, "x %d  y %d   marked %d   %s", gCx, gCy, int(gMarks.size()), gNote.c_str()); text(20, ty + 6, pal::moonstone, 0.75f, b);
  text(20, ty + 24, pal::dim, 0.6f, "d-pad move 1 px (R held 10)   Cross dark dot   Square stuck bright   Triangle remove near   L background");
}

// ---- exerciser -----------------------------------------------------------------------------------------------------------------------
static bool gExRun = false; static float gExT = 0.f, gExHold = 0.f; static const float kExMax = 180.f;
static void drawExercise() {
  if (!gExRun) {
    vita2d_draw_rectangle(0, 0, 960, 544, pal::graphite);
    text(40, 70, pal::rubellite, 1.2f, "Pixel exerciser (EXPERIMENTAL)");
    text(40, 130, pal::citrine, 0.85f, "Read this first");
    const char* l[] = {"This flashes solid colours over the whole screen for up to 3 minutes, at 2 changes a second.",
      "Some people say it can free a stuck pixel on LCD panels. Your Vita has an OLED, and there is no proof it helps.",
      "It will not fix a dead pixel. Flashing colours can trigger people who are sensitive to flashing lights.",
      "Circle stops it at any moment. If you are not sure, do not run it."};
    for (int i = 0; i < 4; ++i) text(40, 170.f + i * 30.f, pal::text, 0.75f, l[i]);
    vita2d_draw_rectangle(40, 330, 400, 10, pal::recess); vita2d_draw_rectangle(40, 330, 400.f * std::min(1.f, gExHold / 2.f), 10, pal::rubellite);
    text(40, 370, pal::dim, 0.8f, "Hold Cross for 2 seconds to start.");
    return;
  }
  static const uint32_t c[6] = {pal::rgb(255, 0, 0), pal::rgb(0, 255, 0), pal::rgb(0, 0, 255), pal::rgb(255, 255, 255), pal::rgb(0, 0, 0), pal::rgb(255, 255, 0)};
  vita2d_draw_rectangle(0, 0, 960, 544, c[int(gExT / 0.5f) % 6]);
  char b[64]; snprintf(b, sizeof b, "%.0f s of %.0f   Circle stops", gExT, kExMax); vita2d_draw_rectangle(0, 510, 300, 30, pal::withAlpha(pal::rgb(0, 0, 0), 0.7f)); text(8, 532, pal::moonstone, 0.7f, b);
}

int main(int, char**) {
  zgfs::mkdirs(kRoot);
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf();
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG); sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG_WIDE);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START); sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
  sceMotionStartSampling();
  { std::string s; if (zgfs::readAll(kPixels, s, 64 * 1024)) gMarks = dt::parse(s); gNote = gMarks.empty() ? "no pixels marked yet" : "loaded the saved list"; }
  int page = kButtons; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt_ = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    const bool sel = (pad.buttons & SCE_CTRL_SELECT) != 0;
    // page switch and quit use SELECT, so every other button stays free for testing
    if (sel && (down & SCE_CTRL_RIGHT)) { page = (page + 1) % kPages; gSeen = 0; gHint = 3.f; gExRun = false; gExHold = 0.f; }
    else if (sel && (down & SCE_CTRL_LEFT)) { page = (page + kPages - 1) % kPages; gSeen = 0; gHint = 3.f; gExRun = false; gExHold = 0.f; }
    if (sel && (pad.buttons & SCE_CTRL_START)) { quitHold += dt_; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    const bool nav = sel && (down & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT));
    gSeen |= pad.buttons;
    if (!sel && !nav) {
      if (page == kButtons) {
        if (down & SCE_CTRL_TRIANGLE) { gRestL.start(); gRestR.start(); }
        gRestL.feed(pad.lx, pad.ly, dt_); gRestR.feed(pad.rx, pad.ry, dt_);
      } else if (page == kColours) {
        gHint = std::max(0.f, gHint - dt_);
        if (down & SCE_CTRL_CROSS) { gColour = (gColour + 1) % kColourN; gHint = 2.f; }
        if (down & SCE_CTRL_CIRCLE) { gColour = (gColour + kColourN - 1) % kColourN; gHint = 2.f; }
      } else if (page == kPixelFinder) {
        const int step = (pad.buttons & SCE_CTRL_RTRIGGER) ? 10 : 1; int dx = 0, dy = 0;
        dx = (down & SCE_CTRL_LEFT) ? -step : ((down & SCE_CTRL_RIGHT) ? step : 0);
        dy = (down & SCE_CTRL_UP) ? -step : ((down & SCE_CTRL_DOWN) ? step : 0);
        if (dx || dy) dt::moveCursor(gCx, gCy, dx, dy);
        if (down & SCE_CTRL_LTRIGGER) gBg = (gBg + 1) % 5;
        if (down & SCE_CTRL_CROSS) { gNote = dt::addMark(gMarks, 'D', gCx, gCy) ? "" : "list full or off screen"; if (gNote.empty()) saveMarks(); }
        if (down & SCE_CTRL_SQUARE) { gNote = dt::addMark(gMarks, 'B', gCx, gCy) ? "" : "list full or off screen"; if (gNote.empty()) saveMarks(); }
        if (down & SCE_CTRL_TRIANGLE) { const int n = dt::removeNear(gMarks, gCx, gCy, 6); if (n) { saveMarks(); } else gNote = "nothing to remove here"; }
      } else if (page == kExercise) {
        if (!gExRun) { if (pad.buttons & SCE_CTRL_CROSS) { gExHold += dt_; if (gExHold >= 2.f) { gExRun = true; gExT = 0.f; } } else gExHold = 0.f; }
        else { gExT += dt_; if ((down & SCE_CTRL_CIRCLE) || gExT >= kExMax) { gExRun = false; gExHold = 0.f; } }
      }
    }
    vita2d_start_drawing(); vita2d_clear_screen();
    switch (page) {
      case kButtons: drawButtons(pad); break; case kTouch: drawTouch(); break; case kMotion: drawMotion(); break;
      case kColours: drawColours(); break; case kPixelFinder: drawFinder(); break; default: drawExercise(); break;
    }
    const bool full = (page == kColours && gHint <= 0.f) || page == kPixelFinder || (page == kExercise && gExRun);
    if (!full) { char b[128]; snprintf(b, sizeof b, "Page %d of %d: %s    hold SELECT + left/right to change page, SELECT + START 1 s to quit", page + 1, int(kPages), kPageNames[page]); text(16, 534, pal::dim, 0.65f, b); }
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  sceMotionStopSampling(); vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
