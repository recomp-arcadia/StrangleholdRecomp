// Clean-Room UE3 Hor+ aspect ratio / projection hooks for StrangleholdRecomp.
//
// Hooked guest function:
//   - sub_82712F28 : UE3 FPerspectiveMatrix constructor
//       FMatrix* FPerspectiveMatrix(FMatrix* Out, float HalfFOV, float Width, float Height, float MinZ)
//
// Reason & addresses:
//   - ULocalPlayer::CalcSceneView (sub_82AA0408) builds the player camera projection matrix via
//     sub_82712F28 at LR = 0x82AA0880 and LR = 0x82AA0990.
//   - To achieve true Hor+ expansion without vertical FOV distortion, we scale both tan(HalfFOV)
//     and Width by (TargetAspect / (16/9)):
//       new_half_fov = atan(tan(half_fov) * scale)
//       new_width    = width * scale
//     so M[0][0] = 1 / tan(new_half_fov) = M00_16x9 / scale while
//     M[1][1] = (new_width / height) / tan(new_half_fov) = (width / height) / tan(half_fov).
//   - Shadow maps, cubemaps, and non-camera projections are left untouched.

#include "hooks/aspect_hooks.h"

#include <atomic>
#include <cmath>

#include <rex/ppc/hook.h>

#include "generated/default/stranglehold_funcs.h"

namespace stranglehold::hooks {

namespace {

constexpr float kBaseAspect16x9 = 16.0f / 9.0f;
constexpr rex::u32 kCalcSceneViewProjRet1 = 0x82AA0880u;
constexpr rex::u32 kCalcSceneViewProjRet2 = 0x82AA0990u;

std::atomic<float> g_target_aspect{kBaseAspect16x9};

}  // namespace

void SetTargetAspectRatio(float aspect) noexcept {
  g_target_aspect.store(aspect > 0.0f ? aspect : kBaseAspect16x9, std::memory_order_relaxed);
}

float GetTargetAspectRatio() noexcept {
  return g_target_aspect.load(std::memory_order_relaxed);
}

float GetHorPlusAspectScale() noexcept {
  return GetTargetAspectRatio() / kBaseAspect16x9;
}

}  // namespace stranglehold::hooks

REX_DETOUR(sub_82712F28, rex::u32,
           (PPCContext& ctx, rex::u32 out_matrix, float half_fov, float width, float height,
            float min_z)) {
  const rex::u32 lr = static_cast<rex::u32>(ctx.lr);
  if (lr == stranglehold::hooks::kCalcSceneViewProjRet1 ||
      lr == stranglehold::hooks::kCalcSceneViewProjRet2) {
    const float scale = stranglehold::hooks::GetHorPlusAspectScale();
    if (scale > 0.1f && std::fabs(scale - 1.0f) > 1e-4f && half_fov > 1e-4f && half_fov < 1.56f) {
      const float new_half_fov = std::atan(std::tan(half_fov) * scale);
      const float new_width = width * scale;
      return original(ctx, out_matrix, new_half_fov, new_width, height, min_z);
    }
  }
  return original(ctx, out_matrix, half_fov, width, height, min_z);
}
