#ifndef __PFC_PLL_H__
#define __PFC_PLL_H__

#include <stdint.h>

/*
 * SOGI-PLL (Second-Order Generalized Integrator Phase-Locked Loop)
 * Replaces pfc_phase_lut.c zero-crossing tracker.
 *
 * API is drop-in compatible with pfc_phase_lut.h so control_pfc.c only
 * needs to swap the header and function names.
 */

void   PfcPll_Reset(void);
float  PfcPll_Update(float vac_v, float vac_rms_v);
uint8_t PfcPll_IsLocked(void);
float  PfcPll_GetFrequencyHz(void);
float  PfcPll_GetDcBiasV(void);

#endif /* __PFC_PLL_H__ */
