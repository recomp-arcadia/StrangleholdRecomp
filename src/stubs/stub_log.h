// Clean-Room logging stub helpers for StrangleholdRecomp.
//
// Provides structured PPC stub macros that log the function name, return
// address (LR), and PPC argument registers (r3..r10) via ReXGlue's logger.

#pragma once

#include <atomic>
#include <cstdint>

#include <rex/logging/log_category.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>

namespace stranglehold::stubs {

inline void LogStubCall(const char* name, std::atomic_flag& seen, const PPCContext& ctx,
                        std::uint64_t ret_value, bool has_return) {
  if (!seen.test_and_set(std::memory_order_relaxed)) {
    if (has_return) {
      REXCPU_WARN(
          "[STUB] {} (lr={:#010x}) r3={:#x} r4={:#x} r5={:#x} r6={:#x} r7={:#x} r8={:#x} "
          "r9={:#x} r10={:#x} -> returning {:#x}",
          name, static_cast<std::uint32_t>(ctx.lr), ctx.r3.u64, ctx.r4.u64, ctx.r5.u64, ctx.r6.u64,
          ctx.r7.u64, ctx.r8.u64, ctx.r9.u64, ctx.r10.u64, ret_value);
    } else {
      REXCPU_WARN(
          "[STUB] {} (lr={:#010x}) r3={:#x} r4={:#x} r5={:#x} r6={:#x} r7={:#x} r8={:#x} "
          "r9={:#x} r10={:#x} -> void",
          name, static_cast<std::uint32_t>(ctx.lr), ctx.r3.u64, ctx.r4.u64, ctx.r5.u64, ctx.r6.u64,
          ctx.r7.u64, ctx.r8.u64, ctx.r9.u64, ctx.r10.u64);
    }
  } else {
    if (has_return) {
      REXCPU_DEV(
          "[STUB] {} (lr={:#010x}) r3={:#x} r4={:#x} r5={:#x} r6={:#x} -> returning {:#x}", name,
          static_cast<std::uint32_t>(ctx.lr), ctx.r3.u64, ctx.r4.u64, ctx.r5.u64, ctx.r6.u64,
          ret_value);
    } else {
      REXCPU_DEV("[STUB] {} (lr={:#010x}) r3={:#x} r4={:#x} r5={:#x} r6={:#x} -> void", name,
                 static_cast<std::uint32_t>(ctx.lr), ctx.r3.u64, ctx.r4.u64, ctx.r5.u64,
                 ctx.r6.u64);
    }
  }
}

}  // namespace stranglehold::stubs

/**
 * Defines a logging stub for a missing/overridden Xbox 360 import or guest
 * function that returns a fixed integer status code in r3.
 */
#define STRANGLEHOLD_STUB_RETURN(symbol, ret_value)                                        \
  REX_HOOK_RAW(symbol) {                                                                   \
    static constinit std::atomic_flag stub_seen_;                                          \
    const auto stub_ret_ = static_cast<std::uint64_t>(ret_value);                          \
    ::stranglehold::stubs::LogStubCall(#symbol, stub_seen_, ctx, stub_ret_, true);         \
    ctx.r3.u64 = stub_ret_;                                                                \
  }

/**
 * Defines a logging stub for a missing/overridden Xbox 360 import or guest
 * function with no return value.
 */
#define STRANGLEHOLD_STUB_VOID(symbol)                                             \
  REX_HOOK_RAW(symbol) {                                                           \
    static constinit std::atomic_flag stub_seen_;                                  \
    ::stranglehold::stubs::LogStubCall(#symbol, stub_seen_, ctx, 0, false);        \
  }
