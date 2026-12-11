/* XAPI functions replaced by hand (Phase 1.3; [runtime].manual_functions).
 *
 * XGetGameRegion (0x27853A): ExQueryNonVolatileSetting(XC_FACTORY_GAME_REGION = 0x104).
 * xboxrecomp v0.19.0's EEPROM model has no case for 0x104 and answers zeros
 * with success, so the title reads region 0. This USA build's main() returns
 * straight after creating the device unless the region is exactly
 * XC_GAME_REGION_NA (1), and XAPI then boots to the dashboard.
 */
#include <stdint.h>

#define RECOMP_GENERATED_CODE 1
#include "recomp_types.h"     /* eax, esp */

#define XC_GAME_REGION_NA 0x00000001u

/* stdcall, no arguments */
void XAPILIB_XGetGameRegion(void)
{
    eax = XC_GAME_REGION_NA;
    esp += 4;
}
