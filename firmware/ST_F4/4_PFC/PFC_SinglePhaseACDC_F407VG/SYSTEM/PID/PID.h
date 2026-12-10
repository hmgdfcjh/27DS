#ifndef __PID_H
#define	__PID_H

#include "stm32f4xx.h"	//芯片寄存器地址配置，如同reg52.h
#include "sys.h"



float A_V_PID (double Encoder,double Target);//瞬时值闭环PID
float A_Theat_fi_PID (double Encoder,double Target); //功率因数

float Get_V(void);//获取有效值
float Get_Theat(void);//获取电角度
void getPhase(u16 A,u16 B,u16 C);//微调发波相位

#endif

