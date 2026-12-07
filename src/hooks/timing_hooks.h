// Clean-Room UE3 timing / framerate hooks for StrangleholdRecomp.
#pragma once

namespace stranglehold::hooks {

/**
 * Enables or disables bypassing UE3's 30-FPS frame-rate limiter sleep
 * in FEngineLoop::Tick (sub_823F78F8, call site LR = 0x823F7E90).
 * Used by both 60 FPS and Unlimited (Experimental) modes.
 */
void SetUnlock60Fps(bool enabled) noexcept;
bool IsUnlock60FpsEnabled() noexcept;

}  // namespace stranglehold::hooks
