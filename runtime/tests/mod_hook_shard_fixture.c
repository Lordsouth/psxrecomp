/* A rebuilt shard as compile_overlays.py builds one: the dispatch preamble, then a function listed in
 * [recompiler] mod_function_replace_funcs and mod_function_exit_funcs, which the emitter opens with
 * psx_mod_function_replace and ends with psx_mod_function_exit at its own `jr $ra`. Built as a shared library by
 * runtime/CMakeLists.txt with a shard's defines, so it links exactly as a shard does: every runtime symbol it calls
 * comes from the preamble's forwarders. test_mod_runtime.cpp loads it. */
#include "cpu_state.h"
#include "overlay_dispatch_preamble.c.inc"

/* as emit_runtime_externs declares them */
extern int  psx_mod_function_replace(CPUState* cpu, uint32_t address);
extern void psx_mod_function_exit(CPUState* cpu, uint32_t address);

PSX_OVERLAY_EXPORT void func_80010000(CPUState* cpu) {
    if (psx_mod_function_replace(cpu, 0x80010000u)) return;  /* trusted opt-in native function replacement */
    cpu->gpr[2] = 1u;
    psx_mod_function_exit(cpu, 0x80010000u);  /* trusted opt-in game-mod exit hook */
}
