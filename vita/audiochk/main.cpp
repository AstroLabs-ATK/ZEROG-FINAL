// ZERO-G AUDIO: test tones for the headphone output, and a listener for the microphone or headset input that reports level, clipping, noise floor,
// pitch and possible mains hum. The Vita has no line input: the input page hears whatever the built-in mic or a headset mic hears.
//
// Honest limits: nothing here has been run on a Vita until you say so. The microphone permission may need the app to run in unsafe mode (it does). The input
// numbers are dBFS of the raw mic signal; the mic gain is not known, so they are not calibrated sound levels. The tones are generated in code at 48 kHz.
// Output level is limited to -6 dBFS and starts at -24 dBFS. TURN THE HEADPHONE VOLUME DOWN before the first tone anyway.
//
// Controls: L / R change page. Output page: up/down choose a tone, left/right level in 3 dB steps, Cross play or stop. Input page: Cross start or stop
// listening, Triangle restart the measurements. Hold Select and Start for 1 s to quit.
#include <psp2/audioin.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include <vita2d.h>
#include "zerog/analyzer.h"
#include "zerog/fastscroll.h"
#include "zerog/inputinsight.h"
#include "zerog/palette.h"
#include "zerog/tonegen.h"

namespace pal = zerog::pal;

static vita2d_pgf* gFont = nullptr;
static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
static void text(float x, float y, uint32_t c, float s, const char* t) { vita2d_pgf_draw_text(gFont, x, y, c, s, t); }

// ---- output thread -------------------------------------------------------------------------------------------------------------------
static zerog::tone::Gen gGen;
static volatile int gOutRun = 0, gOutErr = 0; static SceUID gOutThread = -1;
static int outThread(SceSize, void*) {
  const int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) { gOutErr = port; gOutRun = 0; return 0; }
  int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
  static int16_t buf[256 * 2];
  while (gOutRun) { gGen.fill(buf, 256); sceAudioOutOutput(port, buf); }
  gGen.setMode(zerog::tone::kOff); for (int i = 0; i < 8; ++i) { gGen.fill(buf, 256); sceAudioOutOutput(port, buf); }   // let the fade finish
  sceAudioOutReleasePort(port); return 0;
}
static void outStart() { if (gOutRun) return; gOutErr = 0; gOutRun = 1; gOutThread = sceKernelCreateThread("zg_audio_out", outThread, 0x10000100, 0x10000, 0, 0, NULL); if (gOutThread >= 0) sceKernelStartThread(gOutThread, 0, NULL); else { gOutRun = 0; gOutErr = gOutThread; } }
static void outStop() { if (!gOutRun && gOutThread < 0) return; gOutRun = 0; if (gOutThread >= 0) { sceKernelWaitThreadEnd(gOutThread, NULL, NULL); sceKernelDeleteThread(gOutThread); gOutThread = -1; } }

// ---- input thread --------------------------------------------------------------------------------------------------------------------
static zerog::insight::Meter gMeter; static zerog::analyze::Analyzer gAna;
static zerog::insight::Stats gStats; static zerog::analyze::Readout gRead;   // copies for the screen; a torn read only shows a number that is a frame old
static volatile int gInRun = 0, gInErr = 0, gInReset = 0; static SceUID gInThread = -1;
static int inThread(SceSize, void*) {
  const int port = sceAudioInOpenPort(SCE_AUDIO_IN_PORT_TYPE_RAW, 768, 48000, SCE_AUDIO_IN_PARAM_FORMAT_S16_MONO);
  if (port < 0) { gInErr = port; gInRun = 0; return 0; }
  gMeter.init(48000.f); gAna.init(48000.f);
  static int16_t buf[768]; static float st[768 * 2];
  while (gInRun) {
    if (gInReset) { gMeter.reset(); gInReset = 0; }
    const int r = sceAudioInInput(port, buf); if (r < 0) { gInErr = r; break; }
    gMeter.feed(buf, 768);
    for (int i = 0; i < 768; ++i) { st[2 * i] = st[2 * i + 1] = float(buf[i]) / 32768.f; }
    gAna.push(st, 768); gAna.update(768.f / 48000.f);
    gStats = gMeter.stats(); gRead = gAna.read();
  }
  sceAudioInReleasePort(port); gInRun = 0; return 0;
}
static void inStart() { if (gInRun) return; gInErr = 0; gInRun = 1; gInThread = sceKernelCreateThread("zg_audio_in", inThread, 0x10000100, 0x10000, 0, 0, NULL); if (gInThread >= 0) sceKernelStartThread(gInThread, 0, NULL); else { gInRun = 0; gInErr = gInThread; } }
static void inStop() { gInRun = 0; if (gInThread >= 0) { sceKernelWaitThreadEnd(gInThread, NULL, NULL); sceKernelDeleteThread(gInThread); gInThread = -1; } }

// ---- drawing -------------------------------------------------------------------------------------------------------------------------
static void bar(float x, float y, float w, float h, float frac, uint32_t col) { vita2d_draw_rectangle(x, y, w, h, pal::recess); vita2d_draw_rectangle(x, y, w * std::max(0.f, std::min(1.f, frac)), h, col); }
static float dbFrac(float db) { return (db + 60.f) / 60.f; }

static void drawOutput(int sel, bool playing) {
  text(40, 70, pal::rubellite, 1.2f, "Output check");
  text(40, 104, pal::citrine, 0.75f, "Turn the headphone volume down before the first tone. Start quiet, raise slowly.");
  for (int i = 1; i < zerog::tone::kModes; ++i) {
    const float y = 140.f + (i - 1) * 36.f; if (i == sel) vita2d_draw_rectangle(36, y - 24, 700, 32, pal::panel);
    const bool on = playing && gGen.mode() == i; text(50, y, on ? pal::emerald : (i == sel ? pal::text : pal::dim), 0.9f, zerog::tone::modeName(i)); if (on) text(680, y, pal::emerald, 0.8f, "PLAYING");
  }
  char b[96]; snprintf(b, sizeof b, "Level %.0f dBFS   (left/right 3 dB steps, never above %.0f)", gGen.db(), zerog::tone::kMaxDb); text(40, 420, pal::text, 0.85f, b);
  bar(40, 434, 500, 14, dbFrac(gGen.db()), pal::rubellite);
  if (gOutErr) { snprintf(b, sizeof b, "Could not open the audio output: error 0x%08X", (unsigned)gOutErr); text(40, 478, pal::ruby, 0.8f, b); }
  else if (playing && gGen.mode() == zerog::tone::kSweep) { snprintf(b, sizeof b, "Sweep at %.0f Hz", gGen.sweepHz()); text(40, 478, pal::dim, 0.8f, b); }
  else text(40, 478, pal::dim, 0.7f, "Left only / right only: check each side. Polarity pair: in phase sounds centred, out of phase sounds diffuse.");
}

static void drawInput() {
  text(40, 70, pal::rubellite, 1.2f, "Input listener");
  const bool run = gInRun != 0; const zerog::insight::Stats s = gStats; const zerog::analyze::Readout rd = gRead; char b[128];
  text(40, 104, run ? pal::emerald : pal::dim, 0.85f, run ? "LISTENING (mic or headset mic)" : "Stopped. Press Cross to start listening.");
  if (gInErr) { snprintf(b, sizeof b, "Input problem: error 0x%08X (mic permission or a busy mic)", (unsigned)gInErr); text(40, 130, pal::ruby, 0.8f, b); }
  if (run) {
    snprintf(b, sizeof b, "Peak %.1f dBFS", s.peakDb); text(40, 150, pal::text, 0.8f, b); bar(40, 158, 280, 12, dbFrac(s.peakDb), s.clips ? pal::ruby : pal::emerald);
    snprintf(b, sizeof b, "RMS %.1f dBFS", s.rmsDb); text(40, 196, pal::text, 0.8f, b); bar(40, 204, 280, 12, dbFrac(s.rmsDb), pal::sapphire);
    const auto ls = zerog::insight::lines(s); float y = 250.f;
    for (size_t i = 0; i < ls.size() && i < 7; ++i) { text(40, y, pal::text, 0.7f, ls[i].c_str()); y += 28.f; }
    // 32-band spectrum on the right
    for (int i = 0; i < zerog::analyze::kBands; ++i) { const float h = 150.f * rd.bands[i]; vita2d_draw_rectangle(400.f + i * 16.f, 340.f - h, 13, std::max(1.f, h), pal::amethyst); }
    text(400, 362, pal::dim, 0.6f, "40 Hz");  text(870, 362, pal::dim, 0.6f, "16 kHz");
  } else {
    text(40, 160, pal::dim, 0.75f, "Try: hold a note near the mic for a pitch reading; stay quiet for a few seconds for the noise floor;");
    text(40, 186, pal::dim, 0.75f, "clap or play loud to see clipping. A 50 or 60 Hz hum points to a charger or cable.");
  }
}

int main(int, char**) {
  vita2d_init(); vita2d_set_clear_color(pal::graphite); gFont = vita2d_load_default_pgf(); sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  gGen.init(48000.f);
  int page = 0, sel = 1; unsigned prev = 0; float quitHold = 0.f; uint64_t last = nowUs(); bool quit = false; zerog::FastScroll scr;
  while (!quit) {
    const uint64_t t = nowUs(); const float dt = std::min(0.1f, float(t - last) / 1e6f); last = t;
    SceCtrlData pad; memset(&pad, 0, sizeof pad); sceCtrlPeekBufferPositive(0, &pad, 1); const unsigned down = pad.buttons & ~prev; prev = pad.buttons;
    if (down & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { page ^= 1; }
    if ((pad.buttons & SCE_CTRL_SELECT) && (pad.buttons & SCE_CTRL_START)) { quitHold += dt; if (quitHold >= 1.f) quit = true; } else quitHold = 0.f;
    if (page == 0) {
      int m = scr.step(pad.buttons & SCE_CTRL_DOWN, pad.buttons & SCE_CTRL_UP, down & SCE_CTRL_DOWN, down & SCE_CTRL_UP, dt);
      sel += m; sel = std::max(1, std::min(zerog::tone::kModes - 1, sel));
      if (down & SCE_CTRL_RIGHT) gGen.setDb(gGen.db() + 3.f);
      if (down & SCE_CTRL_LEFT) gGen.setDb(gGen.db() - 3.f);
      if (down & SCE_CTRL_CROSS) { if (gOutRun && gGen.mode() == sel) { gGen.setMode(zerog::tone::kOff); outStop(); } else { gGen.setMode(sel); outStart(); } }
    } else {
      if (down & SCE_CTRL_CROSS) { if (gInRun) inStop(); else inStart(); }
      if (down & SCE_CTRL_TRIANGLE) gInReset = 1;
    }
    vita2d_start_drawing(); vita2d_clear_screen();
    if (page == 0) drawOutput(sel, gOutRun != 0); else drawInput();
    text(16, 534, pal::dim, 0.65f, page == 0 ? "Page 1 of 2: Output   L/R page   up/down tone   left/right level   Cross play/stop   Select+Start 1 s quit"
                                              : "Page 2 of 2: Input   L/R page   Cross start/stop   Triangle restart   Select+Start 1 s quit");
    if (quitHold > 0.f) vita2d_draw_rectangle(0, 538, 960.f * quitHold, 6, pal::rubellite);
    vita2d_end_drawing(); vita2d_swap_buffers();
  }
  gGen.setMode(zerog::tone::kOff); outStop(); inStop();
  vita2d_free_pgf(gFont); vita2d_fini(); sceKernelExitProcess(0); return 0;
}
