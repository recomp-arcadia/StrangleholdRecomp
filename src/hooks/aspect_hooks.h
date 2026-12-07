// Clean-Room UE3 Hor+ aspect ratio / projection hooks for StrangleholdRecomp.
#pragma once

namespace stranglehold::hooks {

/** Sets the target display aspect ratio (e.g. 16/9, 16/10, 21/9). Values <= 0 reset to 16:9. */
void SetTargetAspectRatio(float aspect) noexcept;

/** Returns the active target aspect ratio. */
float GetTargetAspectRatio() noexcept;

/** Returns the Hor+ horizontal FOV scale relative to 16:9 (target_aspect / (16/9)). */
float GetHorPlusAspectScale() noexcept;

}  // namespace stranglehold::hooks
