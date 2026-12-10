#ifndef __VOFA_H
#define __VOFA_H

#include "sys.h"


void Float_to_byte(float vofa_f, uint8_t *Arrybyte);
void send_to_vofa1(uint8_t *Arrybyte);
void send_to_vofa2(float *vofa_f, uint8_t *Arrybyte,uint8_t length);

#endif
