#ifndef __SHOW_H
#define	__SHOW_H

#include "stm32f4xx.h"	//芯片寄存器地址配置，如同reg52.h
#include "sys.h"



void show(u8 mode);
void show_sample_10khz(void);
void show_process(void);


#endif


