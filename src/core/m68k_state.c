/* ThunderMan - Musashi 68000 context for save states.
 *
 * Only the leading part of m68ki_cpu (registers, flags, interrupt and timing
 * state) is saved. The trailing pointers (cycle tables, host callbacks) are
 * addresses in this process and are left as they are when loading. */
#include <stddef.h>
#include <string.h>
#include "m68kcpu.h"

#define TM_M68K_STATE_SIZE offsetof(m68ki_cpu_core, cyc_instruction)

size_t tm_m68k_state_size(void) { return TM_M68K_STATE_SIZE; }
void tm_m68k_state_save(void* dst) { memcpy(dst, &m68ki_cpu, TM_M68K_STATE_SIZE); }
void tm_m68k_state_load(const void* src) { memcpy(&m68ki_cpu, src, TM_M68K_STATE_SIZE); }
