#ifndef _FUNCTION_H
#define _FUNCTION_H

#include "system.h"	 


#define TS   0.0001f //ADC 采样频率 10kHz  0.0001

typedef struct
{
	float x, y;
	float a1, a2;
	float b0, b2;
	float qb0, qb1, qb2;
	float ui0, ui1, ui2;
	float ua0, ua1, ua2;
	float ub0, ub1, ub2;
} SOGI_TypeDef;

typedef struct   //单相锁相环控制结构体
{
	float pll_wt;
	float Q_out;
	float D_out;
	float pll_pi_out;
}SOGI_pll_lock_struct;

typedef struct
{
	float ua0;
	float ub0;
	float ABC_Valpha,ABC_Vbeta;
}SOGI_ABC_lock_struct; //三相锁相环结构体

extern SOGI_TypeDef SOGI_U; 
extern SOGI_TypeDef SOGI_I; //交流电流的二阶广义积分器结构体变量
extern float theat_u;
extern float theat_i;
extern float alefa;
extern float beta2;
extern float d;
extern float q;
void SOGI_transfrom(SOGI_TypeDef *Pamer, float in);
void SOGI_Parameter_Init(SOGI_TypeDef *Pamer, float k, float Ts1, float w);
void SOGI_pll_lock_init(void);
void SOGI_pll_lock_U_init(void);
void SOGI_pll_lock_I_init(void);
void SOGI_pll_lock_u(SOGI_pll_lock_struct *__pll_lock,arm_pid_instance_f32 *__pll_pi,SOGI_TypeDef *SOGI);
void SOGI_pll_lock_i(SOGI_pll_lock_struct *__pll_lock,arm_pid_instance_f32 *__pll_pi,SOGI_TypeDef *SOGI);
//////////////////////////////////////
//三相锁相
extern SOGI_ABC_lock_struct SOGI_U_abc;//交流电压的三相锁相环结构体变量
extern SOGI_TypeDef SOGI_alpha;
extern SOGI_TypeDef SOGI_beta;


extern float abc_Valpha,abc_Vbeta;
extern float a_theat;
extern float a_d,a_q;


void Clarke_TransfABC(SOGI_ABC_lock_struct *Pamer);
void SOGI_pll_lock_ABC(SOGI_pll_lock_struct *__pll_lock,arm_pid_instance_f32 *__pll_pi,SOGI_ABC_lock_struct *SOGI);
void SOGI_transfrom_alpha(SOGI_TypeDef *Pamer, float in);
void SOGI_transfrom_beta(SOGI_TypeDef *Pamer, float in);
void SOGI_pll_init_ABC(void);

#endif

