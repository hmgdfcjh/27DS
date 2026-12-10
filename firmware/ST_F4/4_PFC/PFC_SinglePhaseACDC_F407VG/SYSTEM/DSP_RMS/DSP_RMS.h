#ifndef __DSP_RMS_H
#define __DSP_RMS_H	 
#include "system.h"

#define CNT 150

extern float V_RMS_BUFFER[CNT];
extern u16 RMS_BUFFER_CNT;
extern u8 V_RMS_BUFFER_flag;
extern u8 SOGI_flag; //À¯œ‡±Í÷æ


float Flow_RMS(void);

#endif
