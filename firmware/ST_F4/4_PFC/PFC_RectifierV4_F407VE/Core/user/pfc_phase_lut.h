#ifndef __PFC_PHASE_LUT_H__
#define __PFC_PHASE_LUT_H__

#include <stdint.h>

/*
 * Grid-synchronised sine reference.
 *
 * PA4 voltage is used only for positive-going zero-cross timing and frequency
 * tracking.  The returned waveform comes from a Q15 sine lookup table, so
 * voltage amplitude distortion is not copied into the current reference.
 */
void PfcPhase_Reset(void);
float PfcPhase_Update(float vac_v, float vac_rms_v);
uint8_t PfcPhase_IsLocked(void);
float PfcPhase_GetFrequencyHz(void);

#endif /* __PFC_PHASE_LUT_H__ */
