// Clean-Room UE3 Hor+ aspect ratio / projection hooks for StrangleholdRecomp.
//
// Hooked guest functions:
//   - sub_82712F28 : UE3 FPerspectiveMatrix constructor
//       FMatrix* FPerspectiveMatrix(FMatrix* Out, float HalfFOV, float Width, float Height, float MinZ)
//   - sub_8327AEA0 : BinkDoFrame(HBINK bink) -> u32
//   - sub_82407140 : D3DDevice::Swap (calls __imp__VdSwap)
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
//   - Stranglehold pre-opens upcoming cutscene Bink files via BinkOpen in the background during
//     gameplay, so we track actual video playback via BinkDoFrame (sub_8327AEA0) with a
//     framerate-independent steady_clock hold (350 ms). While a video is decoding or a 2D-only
//     menu/loading screen is shown, the presenter locks to 16:9; during 3D gameplay it uses
//     the configured wide aspect ratio.

#include "hooks/aspect_hooks.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/settings_registry.h>

#include "generated/default/stranglehold_funcs.h"

namespace stranglehold::hooks {

namespace {

constexpr float kBaseAspect16x9 = 16.0f / 9.0f;
constexpr rex::u32 kCalcSceneViewProjRet1 = 0x82AA0880u;
constexpr rex::u32 kCalcSceneViewProjRet2 = 0x82AA0990u;
constexpr rex::i64 kBinkHoldMs = 350;
constexpr rex::i64 kSceneHoldMs = 250;

std::atomic<float> g_target_aspect{kBaseAspect16x9};
std::atomic<rex::i64> g_last_3d_scene_ms{0};
std::atomic<rex::i64> g_last_bink_frame_ms{0};

rex::i64 NowMs() noexcept {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

struct PresentationState {
  std::mutex mtx;
  bool enable_wide = false;
  bool auto_fill = false;
  char present_aspect[16] = "16:9";
  rex::u64 config_gen = 0;

  bool applied_valid = false;
  bool applied_wide = false;
  rex::u64 applied_gen = 0;
};

PresentationState g_pres;

void UpdatePresenterOnSwap() noexcept {
  const rex::i64 now = NowMs();
  const rex::i64 last_3d = g_last_3d_scene_ms.load(std::memory_order_relaxed);
  const rex::i64 last_bink = g_last_bink_frame_ms.load(std::memory_order_relaxed);
  const bool bink_active = (last_bink > 0) && ((now - last_bink) < kBinkHoldMs);
  const bool scene_active = (last_3d > 0) && ((now - last_3d) < kSceneHoldMs);

  bool do_apply = false;
  bool applied_wide = false;
  const char* letterbox = "true";
  const char* aspect = "16:9";
  char aspect_buf[16] = "16:9";

  {
    std::lock_guard<std::mutex> lock(g_pres.mtx);
    const bool want_wide = g_pres.enable_wide && scene_active && !bink_active;
    if (!g_pres.applied_valid || want_wide != g_pres.applied_wide ||
        g_pres.config_gen != g_pres.applied_gen) {
      g_pres.applied_valid = true;
      g_pres.applied_wide = want_wide;
      g_pres.applied_gen = g_pres.config_gen;
      do_apply = true;
      applied_wide = want_wide;
      if (want_wide) {
        letterbox = g_pres.auto_fill ? "false" : "true";
        if (g_pres.auto_fill) {
          aspect_buf[0] = '\0';
        } else {
          std::snprintf(aspect_buf, sizeof(aspect_buf), "%s", g_pres.present_aspect);
        }
        aspect = aspect_buf;
      }
    }
  }

  if (do_apply) {
    (void)REX_SETTINGS().SetText("gpu.xenos.present_letterbox", letterbox);
    (void)REX_SETTINGS().SetText("gpu.xenos.present_aspect", aspect);
    REXCPU_INFO("Presenter mode -> {} (letterbox={}, aspect='{}', scene={}, bink={})",
                applied_wide ? "Wide Hor+" : "16:9 Original", letterbox, aspect, scene_active,
                bink_active);
  }
}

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

void SetPresentationConfig(bool enable_wide, bool auto_fill, const char* present_aspect) noexcept {
  {
    std::lock_guard<std::mutex> lock(g_pres.mtx);
    g_pres.enable_wide = enable_wide;
    g_pres.auto_fill = auto_fill;
    if (present_aspect != nullptr && present_aspect[0] != '\0') {
      std::snprintf(g_pres.present_aspect, sizeof(g_pres.present_aspect), "%s", present_aspect);
    } else {
      g_pres.present_aspect[0] = '\0';
    }
    ++g_pres.config_gen;
  }
  UpdatePresenterOnSwap();
}

}  // namespace stranglehold::hooks

REX_DETOUR(sub_82712F28, rex::u32,
           (PPCContext& ctx, rex::u32 out_matrix, float half_fov, float width, float height,
            float min_z)) {
  const rex::u32 lr = static_cast<rex::u32>(ctx.lr);
  if (lr == stranglehold::hooks::kCalcSceneViewProjRet1 ||
      lr == stranglehold::hooks::kCalcSceneViewProjRet2) {
    stranglehold::hooks::g_last_3d_scene_ms.store(stranglehold::hooks::NowMs(),
                                                  std::memory_order_relaxed);
    const float scale = stranglehold::hooks::GetHorPlusAspectScale();
    if (scale > 0.1f && std::fabs(scale - 1.0f) > 1e-4f && half_fov > 1e-4f && half_fov < 1.56f) {
      const float new_half_fov = std::atan(std::tan(half_fov) * scale);
      const float new_width = width * scale;
      return original(ctx, out_matrix, new_half_fov, new_width, height, min_z);
    }
  }
  return original(ctx, out_matrix, half_fov, width, height, min_z);
}

REX_DETOUR(sub_8327AEA0, rex::u32, (rex::u32 bink_handle)) {
  if (bink_handle != 0) {
    stranglehold::hooks::g_last_bink_frame_ms.store(stranglehold::hooks::NowMs(),
                                                    std::memory_order_relaxed);
    stranglehold::hooks::UpdatePresenterOnSwap();
  }
  return original(bink_handle);
}

REX_DETOUR(sub_82407140, void, (rex::u32 device, rex::u32 front_buffer, rex::u32 swap_params)) {
  stranglehold::hooks::UpdatePresenterOnSwap();
  original(device, front_buffer, swap_params);
}
