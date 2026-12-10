#ifndef __SERIAL_DEBUG_H
#define __SERIAL_DEBUG_H

#include "sys.h"

#define SERIAL_DEBUG_DEFAULT_FREQ_HZ       50.0f
#define SERIAL_DEBUG_MIN_FREQ_HZ           20.0f
#define SERIAL_DEBUG_MAX_FREQ_HZ          100.0f
#define SERIAL_DEBUG_DEFAULT_LINE_REF_V    32.0f
#define SERIAL_DEBUG_MIN_LINE_REF_V         5.0f
#define SERIAL_DEBUG_MAX_LINE_REF_V        35.0f

/* Read by the 20 kHz control interrupt. A 32-bit float access is atomic on F407. */
extern volatile float serial_output_frequency_hz;
extern volatile float serial_phase_peak_reference_v;

void SerialDebug_Init(void);
void SerialDebug_Process(u8 inverter_running);
void SerialDebug_SampleISR(float uab, float ubc, float ia, float ic);
u8 SerialDebug_TakeRunRequest(u8 *run);
u8 SerialDebug_TakeKeyRequest(u8 *key);

#endif
