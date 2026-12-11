/* PS2 atmosphere (Phase 4): the switches src/gta_ps2fx.c reads, for the
 * other Phase 4 hooks (src/gta_ps2light.c), and the host-effect request. */
#ifndef GTA_PS2FX_H
#define GTA_PS2FX_H
#include <stdint.h>

int  gta_ps2_lighting(void);    /* PS2 building lighting (SalustLab P4) */
int  gta_ps2_alpha(void);       /* PS2 alpha test on building meshes (P6b) */
void gta_hfx_push(uint32_t op, const uint32_t *a, uint32_t n);

#endif
