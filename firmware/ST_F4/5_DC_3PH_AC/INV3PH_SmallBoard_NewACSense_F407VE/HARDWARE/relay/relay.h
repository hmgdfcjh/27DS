#ifndef __RELAY_H
#define __RELAY_H

#include "sys.h"

/* PD15 drives an active-high relay input. */
void Relay_Init(void);
void Relay_Set(u8 connected);
u8 Relay_Get(void);

#endif
