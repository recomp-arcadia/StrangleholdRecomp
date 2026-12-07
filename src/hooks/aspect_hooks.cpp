// Clean-Room UE3 Hor+ aspect ratio / projection hooks for StrangleholdRecomp.
//
// Hooked guest functions:
//   - sub_82712F28 : UE3 FPerspectiveMatrix constructor
//       FMatrix* FPerspectiveMatrix(FMatrix* Out, float HalfFOV, float Width, float Height, float MinZ)
//   - sub_82B18D78 : UE3 FCanvas::FCanvas(FRenderTarget* RenderTarget, FHitProxyConsumer* HitProxy)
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
//   - FCanvas::FCanvas (sub_82B18D78) initializes TransformStack[0] for 2D HUD rendering.
//     When the presenter is in wide Hor+ mode, scaling M[0][0] (+0) and M[3][0] (+48) by
//     1/scale undoes the horizontal stretch so 2D HUD symbols stay 1:1 undistorted and centered.
//   - Stranglehold pre-opens upcoming cutscene Bink files via BinkOpen in the background during
//     gameplay, so we track actual video playback via BinkDoFrame (sub_8327AEA0) with a
//     framerate-independent steady_clock hold (350 ms). While a video is decoding or a 2D-only
//     menu/loading screen is shown, the presenter locks to 16:9; during 3D gameplay it uses
//     the configured wide aspect ratio.

#include "hooks/aspect_hooks.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <rex/logging/log_category.h>
#include <rex/memory/mapped_ptr.h>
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
std::atomic<bool> g_presenter_wide{false};

rex::i64 NowMs() noexcept {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

rex::u32 LoadBE32(const rex::u8* ptr) noexcept {
  rex::u32 raw = 0;
  std::memcpy(&raw, ptr, sizeof(raw));
  return std::byteswap(raw);
}

float LoadBEFloat(const rex::u8* ptr) noexcept {
  return std::bit_cast<float>(LoadBE32(ptr));
}

void StoreBEFloat(rex::u8* ptr, float value) noexcept {
  const rex::u32 be = std::byteswap(std::bit_cast<rex::u32>(value));
  std::memcpy(ptr, &be, sizeof(be));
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
    g_presenter_wide.store(applied_wide, std::memory_order_relaxed);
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

bool IsPresenterInWideMode() noexcept {
  return g_presenter_wide.load(std::memory_order_relaxed);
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

REX_DETOUR(sub_82B18D78, rex::u32,
           (rex::memory::MappedPtr<rex::u8> canvas, rex::u32 render_target, rex::u32 hit_proxy)) {
  const rex::u32 ret = original(canvas, render_target, hit_proxy);
  if (canvas && stranglehold::hooks::IsPresenterInWideMode()) {
    const float scale = stranglehold::hooks::GetHorPlusAspectScale();
    if (scale > 0.1f && std::fabs(scale - 1.0f) > 1e-4f) {
      const rex::u32 stack_data_ptr = stranglehold::hooks::LoadBE32(canvas.GetHostPtr() + 12);
      if (stack_data_ptr != 0) {
        rex::u8* const guest_base = canvas.GetHostPtr() - canvas.GetGuestAddress();
        rex::u8* const mat = guest_base + stack_data_ptr;
        const float m00 = stranglehold::hooks::LoadBEFloat(mat + 0);
        const float m11 = stranglehold::hooks::LoadBEFloat(mat + 20);
        const float m30 = stranglehold::hooks::LoadBEFloat(mat + 48);
        if (m00 > 1e-6f && m11 < -1e-6f) {
          const float canvas_aspect = std::fabs(m11 / m00);
          if (canvas_aspect > 1.70f && canvas_aspect < 1.85f) {
            stranglehold::hooks::StoreBEFloat(mat + 0, m00 / scale);
            stranglehold::hooks::StoreBEFloat(mat + 48, m30 / scale);
          }
        }
      }
    }
  }
  return ret;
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
