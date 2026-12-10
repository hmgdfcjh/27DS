#include "function.h"
//#include "core.h"
/*单相*/
SOGI_TypeDef SOGI_U; //交流电压的二阶广义积分器结构体变量
SOGI_TypeDef SOGI_I; //交流电流的二阶广义积分器结构体变量
float alefa;
float beta2;
////////////////////////////////

/*三相*/
SOGI_ABC_lock_struct SOGI_U_abc;//交流电压的三相锁相环结构体变量
SOGI_TypeDef SOGI_alpha;
SOGI_TypeDef SOGI_beta;



//单相SOGI变换
void SOGI_transfrom(SOGI_TypeDef *Pamer, float in)
{
	Pamer->ui0 = in;
	Pamer->ua0 = Pamer->b0*(Pamer->ui0-Pamer->ui2) + Pamer->a1*Pamer->ua1 + Pamer->a2*Pamer->ua2;
	Pamer->ua2 = Pamer->ua1;
	Pamer->ua1 = Pamer->ua0;//alpha
	alefa = Pamer->ua0;

	Pamer->ub0 = Pamer->qb0*Pamer->ui0 + Pamer->qb1*Pamer->ui1 + Pamer->qb2*Pamer->ui2 + Pamer->a1*Pamer->ub1 + Pamer->a2*Pamer->ub2;
	Pamer->ub2 = Pamer->ub1;
	Pamer->ub1 = Pamer->ub0;//beta
	beta2 = Pamer->ub0;
	Pamer->ui2 = Pamer->ui1;
	Pamer->ui1 = Pamer->ui0;/*alpha = Pamer->ua0;	beta = Pamer->ub0;*/
}
//电压SOGI初始化
void SOGI_Parameter_Init(SOGI_TypeDef *Pamer, float k, float Ts1, float w)
{
	Pamer->x = 2*k*w*Ts1;
	Pamer->y = w*w*Ts1*Ts1;
	Pamer->b0 = Pamer->x/(Pamer->x+Pamer->y+4);
	Pamer->b2 = -Pamer->b0;
	Pamer->a1 = (8-2*Pamer->y)/(Pamer->x+Pamer->y+4);
	Pamer->a2 = (Pamer->x-Pamer->y-4)/(Pamer->x+Pamer->y+4);
	Pamer->qb0 = k*Pamer->y/(Pamer->x+Pamer->y+4);
	Pamer->qb1 = 2*Pamer->qb0;
	Pamer->qb2 = Pamer->qb0;
}


/////////////////////////锁相环函数/////////////////////////////////////////////////
SOGI_pll_lock_struct SOGI_pll_lock_U; //单相电压锁相环结构体变量
arm_pid_instance_f32 U_pll_lock_pi; //单相电压锁相环pi控制变量
////////////////////////////////////////////////////////////////////////////////////
void SOGI_pll_lock_U_init(void)
{
	//锁相环初始化函数
	U_pll_lock_pi.Kp = 100;
	U_pll_lock_pi.Ki = 1;
	U_pll_lock_pi.Kd = 0;  					//离网控制的pi参数初始化
	arm_pid_init_f32(&U_pll_lock_pi, 1);    // 参数1表示需要重置内部状态
	
	SOGI_pll_lock_U.D_out = 0;
	SOGI_pll_lock_U.pll_pi_out = 0;
	SOGI_pll_lock_U.pll_wt=0;
	SOGI_pll_lock_U.Q_out = 0;
	
}
/////////////////////////锁相环函数/////////////////////////////////////////////////
SOGI_pll_lock_struct SOGI_pll_lock_I; //单相电压锁相环结构体变量
arm_pid_instance_f32 I_pll_lock_pi; //单相电压锁相环pi控制变量
////////////////////////////////////////////////////////////////////////////////////
void SOGI_pll_lock_I_init(void)
{
	//锁相环初始化函数
	I_pll_lock_pi.Kp = 100;
	I_pll_lock_pi.Ki = 1;
	I_pll_lock_pi.Kd = 0;  					//离网控制的pi参数初始化
	arm_pid_init_f32(&I_pll_lock_pi, 1);    // 参数1表示需要重置内部状态
	
	SOGI_pll_lock_I.D_out = 0;
	SOGI_pll_lock_I.pll_pi_out = 0;
	SOGI_pll_lock_I.pll_wt=0;
	SOGI_pll_lock_I.Q_out = 0;
	
}



///////////////////////////锁相环函数/////////////////////////////////////////////////
//SOGI_pll_lock_struct SOGI_pll_lock_U; //单相电压锁相环结构体变量
//arm_pid_instance_f32 U_pll_lock_pi; //单相电压锁相环pi控制变量
//////////////////////////////////////////////////////////////////////////////////////
//void SOGI_pll_lock_init(SOGI_pll_lock_struct *SOGI_pll_lock,arm_pid_instance_f32 *pll_lock_pi)
//{
//	//锁相环初始化函数
//	pll_lock_pi.Kp = 100;
//	pll_lock_pi.Ki = 1;
//	pll_lock_pi.Kd = 0;  					//离网控制的pi参数初始化
//	arm_pid_init_f32(&pll_lock_pi, 1);    // 参数1表示需要重置内部状态
//	
//	SOGI_pll_lock.D_out = 0;
//	SOGI_pll_lock.pll_pi_out = 0;
//	SOGI_pll_lock.pll_wt=0;
//	SOGI_pll_lock.Q_out = 0;
//	
//}

float du;
float qu;


void SOGI_pll_lock_u(SOGI_pll_lock_struct *__pll_lock,arm_pid_instance_f32 *__pll_pi,SOGI_TypeDef *SOGI)
{
	//锁相环函数
	float sinTheta,cosTheta;
	cosTheta = arm_cos_f32(__pll_lock->pll_wt);
	sinTheta = arm_sin_f32(__pll_lock->pll_wt);
//	Calculate_Float_Sin_Cos(__pll_lock->pll_wt,&sinTheta, &cosTheta);//生成 当前角速度对应的 sin cos值
	arm_park_f32(SOGI->ua0, SOGI->ub0, &__pll_lock->Q_out, &__pll_lock->D_out, sinTheta, cosTheta);// park变换得到DQ

	__pll_lock->pll_pi_out = arm_pid_f32(__pll_pi,__pll_lock->Q_out); //PI控制DQ

	qu=__pll_lock->Q_out;
	du=__pll_lock->D_out;
	__pll_lock->pll_pi_out = __pll_lock->pll_pi_out + 314.15926f; 
	__pll_lock->pll_wt =__pll_lock->pll_wt + __pll_lock->pll_pi_out*TS;//离散积分角速度得到 旋转的角度
//	theat_u=fmod(__pll_lock->pll_wt,2*PI);
	if(__pll_lock->pll_wt > 6.28318f)
		__pll_lock->pll_wt = __pll_lock->pll_wt - 6.28318f;
	else if(__pll_lock->pll_wt < -6.28318f)//-6.28318f
		__pll_lock->pll_wt = __pll_lock->pll_wt + 6.28318f;	
	
	theat_u=__pll_lock->pll_wt;

}

float di;
float qi;

void SOGI_pll_lock_i(SOGI_pll_lock_struct *__pll_lock,arm_pid_instance_f32 *__pll_pi,SOGI_TypeDef *SOGI)
{
	//锁相环函数
	float sinTheta,cosTheta;
	cosTheta = arm_cos_f32(__pll_lock->pll_wt);
	sinTheta = arm_sin_f32(__pll_lock->pll_wt);
//	Calculate_Float_Sin_Cos(__pll_lock->pll_wt,&sinTheta, &cosTheta);//生成 当前角速度对应的 sin cos值
	arm_park_f32(SOGI->ua0, SOGI->ub0, &__pll_lock->Q_out, &__pll_lock->D_out, sinTheta, cosTheta);// park变换得到DQ

	__pll_lock->pll_pi_out = arm_pid_f32(__pll_pi,__pll_lock->Q_out); //PI控制DQ

	qi=__pll_lock->Q_out;
	di=__pll_lock->D_out;
	__pll_lock->pll_pi_out = __pll_lock->pll_pi_out + 314.15926f; 
	__pll_lock->pll_wt =__pll_lock->pll_wt + __pll_lock->pll_pi_out*TS;//离散积分角速度得到 旋转的角度
//	theat_i=fmod(__pll_lock->pll_wt,2*PI);
	if(__pll_lock->pll_wt > 6.28318f)
		__pll_lock->pll_wt = __pll_lock->pll_wt - 6.28318f;
	else if(__pll_lock->pll_wt < -6.28318f)//-6.28318f
		__pll_lock->pll_wt = __pll_lock->pll_wt + 6.28318f;	
	
	theat_i=__pll_lock->pll_wt;

}


float theat_u=0.0f;
float theat_i=0.0f;
//单相锁相环
void TIM4_IRQHandler(void)
{
	if(TIM_GetITStatus(TIM4,TIM_IT_Update)==SET) //溢出中断且DMA传输完成
	{
		TIM_ClearITPendingBit(TIM4,TIM_IT_Update);  //清除中断标志位
		SOGI_transfrom(&SOGI_U,v1);//二阶广义积分器--得到Vα Vβ
		SOGI_pll_lock_u(&SOGI_pll_lock_U,&U_pll_lock_pi,&SOGI_U);//进行D Q 变换 并锁相得到实际电压电角度
		SOGI_transfrom(&SOGI_I,v2);//二阶广义积分器--得到Vα Vβ
		SOGI_pll_lock_i(&SOGI_pll_lock_I,&I_pll_lock_pi,&SOGI_I);//进行D Q 变换 并锁相得到实际电流电角度
		
	}
}


