// ZERO-G HUD: a user plugin that draws FPS, CPU load and battery temperature over the game's frame.
// Hooks _sceDisplaySetFrameBuf (SceDisplay, library 0x5ED8F994, function 0xF51523CB). Drawing happens in the game's own process,
// into the buffer being presented, so no kernel code is involved. Only ABGR8888 frames are touched.
// Honest limits: no GPU reading is shown (there is no GPU-usage counter for user code and the GPU clock stays fixed); the
// temperature is the battery's sensor, not the SoC's. Settings come from ux0:data/zerog_hud/config.bin if the game's process may read it, else defaults.
#include <psp2/display.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <taihen.h>
#define ZG_PLUGIN_HEAP_BYTES (4 * 1024)
#include "../common/plugin_rt.h"
#include "zerog/hud.h"

using namespace zerog::hud;

template <class R, class... A>
static R taiNext(tai_hook_ref_t ref, A... a) {   // TAI_CONTINUE does not compile in C++ (see zgfx_audio.cpp)
  struct _tai_hook_user *cur = (struct _tai_hook_user *)ref, *next = (struct _tai_hook_user *)cur->next;
  using F = R (*)(A...);
  return next ? ((F)next->func)(a...) : ((F)cur->old)(a...);
}

static constexpr uint32_t NID_LIB = 0x5ED8F994, NID_SETFB = 0xF51523CB;
static tai_hook_ref_t r_setfb;
static SceUID h_setfb = -1;
static Config g_cfg;
static FpsMeter g_fps;
static CpuMeter g_cpu;
static Readout g_read;
static uint64_t g_lastSlow = 0, g_lastCfg = 0, g_comboHeld = 0;
static bool g_comboLatched = false;

static void loadConfig() {
  Config c;
  SceUID f = sceIoOpen("ux0:data/zerog_hud/config.bin", SCE_O_RDONLY, 0);
  if (f >= 0) { Config t; if (sceIoRead(f, &t, sizeof t) == (int)sizeof t) c = t; sceIoClose(f); }
  sanitize(c);
  c.enabled = g_cfg.enabled;   // the on/off state belongs to the hotkey, not the file, once running
  g_cfg = c;
}

static void slowPoll(uint64_t now) {
  SceKernelSystemInfo si; si.size = sizeof si;
  if (sceKernelGetSystemInfo(&si) == 0) {
    uint64_t idle[4]; for (int i = 0; i < 4; ++i) idle[i] = (uint64_t)si.cpuInfo[i].idleClock;
    g_cpu.sample(now, idle, si.activeCpuMask);
    g_read.cpuAvg = g_cpu.average(); g_read.cpuBusiest = g_cpu.busiest();
  }
  g_read.armMHz = scePowerGetArmClockFrequency();
  const int t = scePowerGetBatteryTemp();
  g_read.tempC = (t > 0 && t < 20000) ? t / 100.0f : -100.f;   // the SDK reports hundredths of a degree
}

static int hk_setfb(const SceDisplayFrameBuf *fb, int sync, const void *opt) {
  const uint64_t now = sceKernelGetProcessTimeWide();
  g_fps.frame(now);
  if (now - g_lastSlow > 500000) { g_lastSlow = now; slowPoll(now); }
  if (now - g_lastCfg > 10000000) { g_lastCfg = now; loadConfig(); }
  // Hotkey: hold L + R + SELECT for one second to show or hide the HUD.
  SceCtrlData pad; if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
    const unsigned want = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_SELECT;
    if ((pad.buttons & want) == want) { if (!g_comboHeld) g_comboHeld = now; if (!g_comboLatched && now - g_comboHeld > 1000000) { g_cfg.enabled ^= 1; g_comboLatched = true; } }
    else { g_comboHeld = 0; g_comboLatched = false; }
  }
  if (fb && fb->base && fb->size >= sizeof(SceDisplayFrameBuf) && fb->pixelformat == SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 &&
      fb->width >= 64 && fb->height >= 64 && fb->pitch >= fb->width && g_cfg.enabled) {
    g_read.fps = g_fps.fps(now);
    Surface s{(uint32_t *)fb->base, (int)fb->width, (int)fb->height, (int)fb->pitch};
    draw(s, g_cfg, g_read);
  }
  return taiNext<int, const SceDisplayFrameBuf *, int, const void *>(r_setfb, fb, sync, opt);
}

extern "C" int module_start(SceSize, const void *) {
  g_cfg = Config(); g_fps = FpsMeter(); g_cpu = CpuMeter(); g_read = Readout();   // static constructors do not run in this plugin: set the state explicitly
  sanitize(g_cfg);
  loadConfig();
  h_setfb = taiHookFunctionExport(&r_setfb, "SceDisplay", NID_LIB, NID_SETFB, (const void *)hk_setfb);
  return SCE_KERNEL_START_SUCCESS;
}
extern "C" int module_stop(SceSize, const void *) {
  if (h_setfb >= 0) taiHookRelease(h_setfb, r_setfb);
  return SCE_KERNEL_STOP_SUCCESS;
}
