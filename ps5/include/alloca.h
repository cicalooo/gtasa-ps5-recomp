/* GTA San Andreas (Xbox recomp) for the PlayStation 5; Adapted from griches/PS5_Burnout3 (MIT) - <alloca.h>, which a FreeBSD has in <stdlib.h>.
 * SPDX-License-Identifier: MIT */
#pragma once
#include <stdlib.h>
#ifndef alloca
#define alloca(size) __builtin_alloca(size)
#endif
