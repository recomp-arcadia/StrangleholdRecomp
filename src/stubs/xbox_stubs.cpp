// Clean-Room Xbox 360 Kernel / XAM / XAPI logging stubs for StrangleholdRecomp.
//
// Baseline link audit (ReXGlue SDK v0.12.0):
//   - All 240/240 __imp__* function imports (161 xboxkrnl incl. 10 vars, 89 xam)
//     referenced by default.xex are already provided by ReXGlue v0.12.0.
//   - 0 unresolved external symbols at link time.
//
// Add targeted runtime stub overrides here during boot bring-up using:
//   STRANGLEHOLD_STUB_RETURN(__imp__SomeApi, 0);
//   STRANGLEHOLD_STUB_VOID(__imp__SomeVoidApi);

#include "stubs/stub_log.h"

#include "generated/default/stranglehold_funcs.h"

namespace stranglehold::stubs {

void RegisterStubModuleAnchor() noexcept {}

}  // namespace stranglehold::stubs
