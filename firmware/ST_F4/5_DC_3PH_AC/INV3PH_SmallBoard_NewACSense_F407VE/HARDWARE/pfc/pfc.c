#include "pfc.h"
#include "math.h"
#include "arm_math.h"

//PR（k=4.5 kr=40 || k=3 kr=50 || k=20 kr=100）
#define	A0	4.524992210302244//3.031240262877806f//20.062480525755610f		
#define A1	-8.996640716543235//-5.997760477695490f//-39.985069851303265f
#define A2	4.472758490770554//2.967260204504060f//19.92752259012390f
#define B1	1.999253492565163//1.999253492565163f//1.99925349256163f
#define B2	-0.999500155793955//-0.999500155793955f//-0.999500155793955f

//#define	A0	1.012496105151122f		
//#define A1	-1.999253492565164f
//#define A2	0.987004050642833f
//#define B1	1.999253492565163f
//#define B2	-0.999500155793955f
//陷波器
#define npf_A0	0.999875046450246f
#define npf_A1	-1.998763499216829f
#define npf_A2	0.999875046450247f
#define npf_B1	1.998763499216828f
#define npf_B2	-0.999750092900493f
 


float pf[101] = {1.04719755, 1.03561154, 1.02394538, 1.01219576, 1.00035922, 0.98843209, 0.97641052, 0.96429047,
								0.95206763, 0.93973748, 0.92729521, 0.91473574, 0.90205362, 0.88924312, 0.87629806, 0.86321189,
								0.84997757, 0.83658754, 0.82303369, 0.80930727, 0.79539883, 0.78129812, 0.76699401, 0.75247438,
								0.73772597, 0.72273425, 0.70748321, 0.69195518, 0.67613051, 0.65998733, 0.64350111, 0.62664421,
								0.60938531, 0.59168864, 0.57351310, 0.55481103, 0.53552665, 0.51559401, 0.49493413, 0.47345116,
								0.45102681, 0.42751226, 0.40271584, 0.37638348, 0.34816602, 0.31756043, 0.28379411, 0.24556552,
								0.20033484, 0.14153947, 0, -0.14153947, -0.20033484, -0.24556552, -0.28379411, -0.31756043, 0.34816602,
								-0.37638348, -0.402715841, -0.42751226, -0.45102681, -0.47345116, -0.49493413, -0.51559401, -0.53552665,
								-0.55481103, -0.57351310, -0.59168864, -0.60938531, -0.62664421, -0.64350111, -0.65998733, -0.67613051,
								-0.69195518, -0.70748321, -0.72273425, -0.73772597, -0.75247438, -0.76699401, -0.78129812, -0.79539883,
							  -0.80930727, -0.82303369, -0.83658754, -0.84997757, -0.86321189, -0.87629806, -0.88924312, -0.90205362,
								-0.91473574, -0.92729521, -0.93973748, -0.95206763, -0.96429047, -0.97641052, -0.98843209, -1.00035922,
								-1.01219576, -1.02394538, -1.03561154, -1.04719755};
float wd_limit(float wd)
{
	if(wd >=115*pi)	wd = 115*pi;
	if(wd<=85*pi)	wd = 85*pi;
	return wd;
}

void pfc_init(pfc_typedef *pfc, float t)
{
	pfc->vac0 = 0.0;
	pfc->vac1 = 0.0;
	pfc->vac2 = 0.0;
	pfc->k = 1.0;
	pfc->alhfa = 0.0;
	pfc->alhfa0 = 0.0;
	pfc->alhfa1 = 0.0;
	pfc->alhfa2 = 0.0;
	pfc->beta = 0.0;
	pfc->beta0 = 0.0;
	pfc->beta1 = 0.0;
	pfc->beta2 = 0.0;
	pfc->w0 = pi*100.0f;
	pfc->t = t;
	pfc->ud = 0.0;
	pfc->uq = 0.0;
	pfc->theta = 0.0;
	pfc->wd = 100.0f*pi;
	
	pfc->vdc = 0.0;
	pfc->il = 0.0;
	pfc->iref = 0.0;
	pfc->pf = 100;
	pfc->u_err0 = 0.0;
	pfc->u_err1 = 0.0;
	pfc->uo0 = 0.0;
	pfc->uo1 = 0.0;
	pfc->vm = 0.0;
}


//*双线性变换SOGI
void sogi_pll(pfc_typedef *pfc)
{
	//生成正交波形
	pfc->alhfa0 = k_alhfa1*pfc->alhfa1 + k_alhfa2*pfc->alhfa2 + ka_vac0*pfc->vac0 + ka_vac1*pfc->vac1 + ka_vac2*pfc->vac2;
	pfc->beta0 = k_beta1*pfc->beta1 + k_beta2*pfc->beta2 + kb_vac0*pfc->vac0 + kb_vac1*pfc->vac1 + kb_vac2*pfc->vac2;
	pfc->alhfa2 = pfc->alhfa1;
	pfc->alhfa1 = pfc->alhfa0;
	pfc->beta2 = pfc->beta1;
	pfc->beta1 = pfc->beta0;
	pfc->vac2 = pfc->vac1;
	pfc->vac1 = pfc->vac0;
	//dq轴锁相
	pfc->uq = arm_cos_f32(pfc->theta)*pfc->beta0 - arm_sin_f32(pfc->theta)*pfc->alhfa0;
	pfc->wd = pfc->wd - (0 - pfc->uq)*10.0f;
  pfc->wd = wd_limit(pfc->wd);
	pfc->theta += pfc->wd*pfc->t;	//积分得到d轴旋转角度
	if(pfc->theta >= 2*pi) pfc->theta -= 2*pi;
}


//*
//void sogi_pll(pfc_typedef *pfc)
//{
//	//生成正交波形
//	float x;
//	x = (pfc->vac - pfc->alhfa) * pfc->k;
//	pfc->alhfa = pfc->alhfa + (x-pfc->beta) * pfc->w0 * pfc->t;
//	pfc->beta = pfc->beta + pfc->alhfa * pfc->w0 * pfc->t;
//	
//	//dq轴锁相
//	pfc->uq = arm_cos_f32(pfc->theta)*pfc->beta - arm_sin_f32(pfc->theta)*pfc->alhfa;
//	pfc->wd = pfc->wd - (0 - pfc->uq)*10.0f;
//  pfc->wd = wd_limit(pfc->wd);
//	pfc->theta += pfc->wd*pfc->t;	//积分得到d轴旋转角度
//	if(pfc->theta >= 2*pi) pfc->theta -= 2*pi;
//}


//*PI控制器
//void pfc_loop(pfc_typedef *pfc)
//{
//	//
//	static float theta,u_errsum;  		//加上偏移后的角度
//	theta = pfc->theta + pf[pfc->pf - 50];
//	//
//	pfc->u_err0 = U_ref - pfc->vdc;
//	pfc->uo0 = pfc->uo1 + pfc->u_err0*0.01761f - pfc->u_err1* 0.01759f;		//0.499875   0.500125   0.01761   0.01759
//	if(pfc->uo0 >= 7.0f)	pfc->uo0 = 7.0f;
//	pfc->uo1 = pfc->uo0;
//	pfc->u_err1 = pfc->u_err0;
//	pfc->iref = pfc->uo0*arm_cos_f32(theta);
//	//
//	pfc->vm = (pfc->vac - (pfc->iref - pfc->il)*5.0f)*0.0167f;
//	if(pfc->vm >= 0.92f)	pfc->vm = 0.92f;
//	if(pfc->vm <= -0.92f)	pfc->vm = -0.92f;
//}



//*pr控制器		/** 电压环kp=1|ki=10		A0=1.000250000000000		A1=-0.999750000000000	
void pfc_loop(pfc_typedef *pfc)
{
	//
	static float theta;  		//加上偏移后的角度
	theta = pfc->theta + pf[pfc->pf - 50];
	
	//陷波器
	pfc->npf_in0 = pfc->vdc;
	pfc->npf_out0 = npf_A0*pfc->npf_in0 + npf_A1*pfc->npf_in1 + npf_A2*pfc->npf_in2 + npf_B1*pfc->npf_out1 + npf_B2*pfc->npf_out2;
	pfc->npf_out2 = pfc->npf_out1;
	pfc->npf_out1 = pfc->npf_out0;
	pfc->npf_in2 = pfc->npf_in1;
	pfc->npf_in1 = pfc->npf_in0;
	
	//电压环
	pfc->u_err0 = U_ref - pfc->npf_out0;	
	pfc->uo0 = pfc->uo1 + 0.01761f*pfc->u_err0 - 0.01759f*pfc->u_err1;
//	if(pfc->uo0 >= 8.0f)	pfc->uo0 = 8.0f;
	pfc->uo1 = pfc->uo0;
	pfc->u_err1 = pfc->u_err0;
	pfc->iref = pfc->uo0*arm_cos_f32(theta);
	
	//电流环
	pfc->i_err0 = pfc->iref - pfc->il;
	pfc->io0 = B1*pfc->io1 + B2*pfc->io2 + A0*pfc->i_err0 + A1*pfc->i_err1 + A2*pfc->i_err2;
	pfc->vm = (pfc->alhfa - pfc->io0)*0.0167f;
	pfc->io2 = pfc->io1;
	pfc->io1 = pfc->io0;
	pfc->i_err2 = pfc->i_err1;
	pfc->i_err1 = pfc->i_err0;
	if(pfc->vm >= 0.92f)	pfc->vm = 0.92f;
	if(pfc->vm <= -0.92f)	pfc->vm = -0.92f;
}

