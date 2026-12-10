#ifndef __RELAY_H
#define __RELAY_H

#include <stdint.h>

#define RELAY_CH_COUNT  4U

/* Relay channel mapping (PC0 ~ PC3):
   CH1 -> PC0  (AC input 1)
   CH2 -> PC1  (AC input 2)
   CH3 -> PC2  (AC input 3)
   CH4 -> PC3  (AC input 4)
*/

/* 1 = relay closes on high level (active-high relay module)
   0 = relay closes on low  level (active-low relay module) */
#define RELAY_PC_ACTIVE_HIGH   1U

void Relay_Init(void);
void Relay_On(uint8_t ch);          /* ch: 1 ~ 4 */
void Relay_Off(uint8_t ch);         /* ch: 1 ~ 4 */
void Relay_AllOn(void);
void Relay_AllOff(void);
void Relay_AC1_On(void);
void Relay_AC1_Off(void);
void Relay_AC2_On(void);
void Relay_AC2_Off(void);
uint8_t Relay_GetState(uint8_t ch); /* ch: 1 ~ 4, return 1=on 0=off */

#endif
