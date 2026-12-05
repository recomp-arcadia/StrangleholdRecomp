// Clean-Room cross-platform virtual memory reservation & commit primitives.
//
// Note: ReXGlue SDK v0.12.0 already handles the Xbox 360 4 GiB guest virtual
// memory reservation via `mmap(MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE)`
// on Linux and `VirtualAlloc` on Windows. This header provides the Clean-Room
// host abstraction with identical address-space semantics.
#pragma once

#include <cstddef>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace stranglehold::platform {

/** Reserves `size` bytes of virtual address space with no backing pages. */
inline void* ReserveVirtualMemory(void* preferred_base, std::size_t size) noexcept {
  if (size == 0) {
    return nullptr;
  }
#ifdef _WIN32
  return VirtualAlloc(preferred_base, size, MEM_RESERVE, PAGE_NOACCESS);
#else
  void* ptr = mmap(preferred_base, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
                   -1, 0);
  if (ptr == MAP_FAILED) {
    return nullptr;
  }
  return ptr;
#endif
}

/** Commits / enables access on a previously reserved virtual memory range. */
inline bool CommitVirtualMemory(void* addr, std::size_t size, bool executable = false) noexcept {
  if (addr == nullptr || size == 0) {
    return false;
  }
#ifdef _WIN32
  const DWORD prot = executable ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE;
  return VirtualAlloc(addr, size, MEM_COMMIT, prot) != nullptr;
#else
  const int prot = PROT_READ | PROT_WRITE | (executable ? PROT_EXEC : 0);
  return mprotect(addr, size, prot) == 0;
#endif
}

/** Releases a virtual memory reservation created by ReserveVirtualMemory. */
inline void ReleaseVirtualMemory(void* base, std::size_t size) noexcept {
  if (base == nullptr) {
    return;
  }
#ifdef _WIN32
  (void)size;
  VirtualFree(base, 0, MEM_RELEASE);
#else
  munmap(base, size);
#endif
}

}  // namespace stranglehold::platform
