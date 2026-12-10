#ifndef __VOLTAGE_CONTROL_H
#define __VOLTAGE_CONTROL_H

#include "sys.h"

#define VOLTAGE_TARGET_RMS_V          32.0f
#define VOLTAGE_KP                     0.010f
#define VOLTAGE_KI                     0.003f
#define VOLTAGE_BALANCE_KP             0.001f
#define VOLTAGE_DEADBAND_V              0.02f

#define VOLTAGE_GAIN_MIN                0.95f
#define VOLTAGE_GAIN_MAX                1.05f
#define VOLTAGE_AMPLITUDE_MIN           0.90f
#define VOLTAGE_AMPLITUDE_MAX           1.05f
#define VOLTAGE_MODULATION_LIMIT        0.98f

void VoltageControl_Init(void);
void VoltageControl_SetRunning(u8 running);
void VoltageControl_SampleISR(float uv, float vw);
void VoltageControl_CurrentSampleISR(float ia, float ic);
float VoltageControl_SoftStartStepISR(void);
void VoltageControl_Process(void);
float VoltageControl_ApplyPhase(float modulation, u8 phase);
float VoltageControl_GetReferenceScale(void);
void VoltageControl_SetAmplitudeTest(float scale);
void VoltageControl_SetLoadTestGain(float gain);
void VoltageControl_SetClosedLoop(u8 enabled);
u8 VoltageControl_GetClosedLoop(void);
void VoltageControl_RecordCCR(u16 ccr_u, u16 ccr_v, u16 ccr_w);

float VoltageControl_GetRmsUV(void);
float VoltageControl_GetRmsVW(void);
float VoltageControl_GetRmsUW(void);
float VoltageControl_GetAmplitude(void);
float VoltageControl_GetAmplitudeTest(void);
float VoltageControl_GetLoadTestGain(void);
float VoltageControl_GetGainU(void);
float VoltageControl_GetGainV(void);
float VoltageControl_GetGainW(void);
float VoltageControl_GetLoadFactor(void);
float VoltageControl_GetCurrentRms(void);
float VoltageControl_GetCurrentFeedforward(void);
float VoltageControl_GetPiCompensation(void);
float VoltageControl_GetIntegral(void);
u16 VoltageControl_GetCcrU(void);
u16 VoltageControl_GetCcrV(void);
u16 VoltageControl_GetCcrW(void);

#endif
