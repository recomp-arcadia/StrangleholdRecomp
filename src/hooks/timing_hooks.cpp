// Clean-Room UE3 timing / framerate hooks for StrangleholdRecomp.
//
// Hooked guest function:
//   - sub_82893978 : UE3 appSleep(double Seconds) -> Sleep((u32)(Seconds * 1000.0))
//
// Reason & address:
//   - FEngineLoop::Tick (sub_823F78F8) queries GEngine->GetMaxTickRate() at 0x823F7E24
//     (returning 30.0f on Xbox 360), computes WaitTime = (1.0 / 30.0) - DeltaTime,
//     and sleeps via sub_82893978 with return address LR = 0x823F7E90.
//   - When 60 FPS or Unlimited (Experimental) mode is enabled in the F2 overlay,
//     we clamp that specific sleep call to 0.0s so UE3 advances past 30 FPS
//     (paced by ReXGlue's 60 FPS frame_limit + VSync in 60 FPS mode, or uncapped
//     in Unlimited mode), while leaving all other appSleep() callers untouched.

#include "hooks/timing_hooks.h"

#include <atomic>

#include <rex/ppc/hook.h>

#include "generated/default/stranglehold_funcs.h"

namespace stranglehold::hooks {

namespace {

std::atomic<bool> g_unlock_60fps{false};

constexpr rex::u32 kEngineLoopTickSleepReturnAddr = 0x823F7E90u;

}  // namespace

void SetUnlock60Fps(bool enabled) noexcept {
  g_unlock_60fps.store(enabled, std::memory_order_relaxed);
}

bool IsUnlock60FpsEnabled() noexcept {
  return g_unlock_60fps.load(std::memory_order_relaxed);
}

}  // namespace stranglehold::hooks

REX_DETOUR(sub_82893978, void, (PPCContext& ctx, double seconds)) {
  if (static_cast<rex::u32>(ctx.lr) == stranglehold::hooks::kEngineLoopTickSleepReturnAddr &&
      stranglehold::hooks::IsUnlock60FpsEnabled()) {
    original(ctx, 0.0);
    return;
  }
  original(ctx, seconds);
}
