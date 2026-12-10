#ifndef __GATE_DRIVER_H
#define __GATE_DRIVER_H

#include "sys.h"

/*
 * All UCC21520 DIS pins are tied together and connected to PC5.
 * UCC21520 DIS is active high:
 *   PC5 = 1: all gate-driver outputs disabled
 *   PC5 = 0: gate-driver outputs enabled
 */
void GateDriver_Init(void);
void GateDriver_SetDisabled(u8 disabled);
u8 GateDriver_IsDisabled(void);

#endif
