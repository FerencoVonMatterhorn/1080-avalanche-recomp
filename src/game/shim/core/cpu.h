/* Build GXRuntime's device models against DolRecomp's own CPU runtime.
 * The pinned GXRuntime's CPUState lacks helpers the pinned DolRecomp calls. */
#include "cpu/cpu.h"
#include "game/fast_cpu.h"
