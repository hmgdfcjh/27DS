#ifndef __SYSTEM_H	
#define __SYSTEM_H	

#define group_length  400

#define TIM1_ARR 8400
#define TIM1_ARR_MAX 8300
#define TIM1_ARR_MIN 100

#include "sys.h" 
#include "stm32f4xx.h"
#include <math.h>
//#include "stmflash.h"
#include "usart.h"
#include "delay.h"
#include "LED.h"
#include "KEY.h"
#include "SPWM.h" 
#include "timer.h"
#include "oled.h"
#include "show.h"
#include "adc.h"
#include "PID.h"
#include "pr.h"
#include "getsin.h"
#include "DSP_RMS.h"
#include "arm_math.h"
#include "arm_const_structs.h"
#include "function.h"
#include "protection.h"
#include "relay.h"

extern int  T_SinTable[500];
extern int  PWM_Index[3];  //SPWM�������
extern uint16_t  Current; 
extern int  Voltage;
extern int _voltage; //�ݴ�ֵ
extern uint16_t  Para;  //��ֵϵ��
extern uint16_t  VolTemp; //Ĭ�����ֵ 
extern uint16_t PlvTemp;   //Ĭ��ֵ
extern uint16_t   _voltemp; //�ݴ�ֵ
extern uint16_t  _plvtemp; //�ݴ�ֵ
extern uint16_t TimeCount;  //���ڼ�ʱ
extern uint16_t TimeCount1;  //������ʾ��ʱ
extern uint16_t TimeCount2;  //���ڸ���Ƶ�ʺͷ�ֵ 
extern uint8_t  ShortFlag; //������־  1����
extern uint8_t zf; //��������л���ʶ
extern uint8_t Value; //���Ҳ���ֵ
extern uint8_t Freq;// Ƶ�� Ĭ��50hz 
extern u16 RX_value;

extern float a1,a2;
extern float A_RMS;
extern u8 start_fi;

void getSinPlv(uint16_t plv);
void getSinTab(u16 point,u16 maxnum);

void system_init(void);


#endif

