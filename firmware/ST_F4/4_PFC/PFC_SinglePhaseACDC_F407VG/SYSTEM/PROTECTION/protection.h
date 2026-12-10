#ifndef __PROTECTION_H
#define __PROTECTION_H

#include <stdint.h>

#define PROTECTION_FAULT_HARDWARE        0x01U  /* reserved, PD2 is now relay output */
#define PROTECTION_FAULT_OVERVOLTAGE     0x02U
#define PROTECTION_FAULT_ADC_SATURATION  0x04U
#define PROTECTION_FAULT_FEEDBACK_LOSS   0x08U
#define PROTECTION_FAULT_STARTUP_TIMEOUT 0x10U  /* 3s voltage not reached */

/* PD2 now drives a relay instead of the hardware protect input.
   1 = relay closes on low level (active-low relay module).
   0 = relay closes on high level (active-high relay module). */
#define RELAY_PD2_ACTIVE_LOW            0U

/* START button state machine */
#define PROTECTION_STATE_IDLE            0U   /* PWM off, relay open */
#define PROTECTION_STATE_PWM_RUN         1U   /* PWM running, relay open */
#define PROTECTION_STATE_RELAY_ON        2U   /* PWM running, relay closed */

void Protection_Init(void);
void Protection_FastMonitor(void);
void Protection_Process(void);
void Protection_Trip(uint8_t fault);
void Protection_ForceStop(void);
uint8_t Protection_StartOutput(void);
uint8_t Protection_CanStart(void);
uint8_t Protection_Clear(void);
uint8_t Protection_GetFault(void);
const char *Protection_FaultText(uint8_t fault);
void Protection_SetSoftwareEnabled(uint8_t enabled);
uint8_t Protection_SoftwareEnabled(void);
uint8_t Protection_RelayEnabled(void);
uint8_t Protection_StartState(void);
void Protection_RelayOn(void);
void Protection_RelayOff(void);

#endif
