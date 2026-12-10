#ifndef __PFC_H
#define __PFC_H

#include "sys.h"
#include "sine.h"


#define	 U_ref			60.0f				//定义整流器输出电压目标值
#define	 k_alhfa1		1.984170596900411f
#define	 k_alhfa2		-0.984415399236746f
#define	 ka_vac0		0.007792300381627f
#define	 ka_vac1		0.0f
#define	 ka_vac2		-0.007792300381627f

#define	 k_beta1		1.984170596900411f
#define	 k_beta2		-0.984415399236746f
#define	 kb_vac0		0.00006120058408371387f
#define	 kb_vac1		0.0001224011681674278f
#define	 kb_vac2		0.00006120058408371387f



//定义pfc双闭环的实际值输入参数结构体
typedef struct
{
	//
	float k;
	float vac;
	float vac0;
	float vac1;
	float vac2;
	float alhfa;
	double alhfa0;
	float alhfa1;
	float alhfa2;
	float beta;
	double beta0;
	float beta1;
	float beta2;
	float w0;
	float t;
	float ud;
	float uq;
	float theta;
	float wd;
	//
	float vdc;
	float il;
	float iref;
	float i_err0;
	float i_err1;
	float i_err2;
	float io0;
	float io1;
	float io2;
	uint32_t pf;			
	float u_err0;
	float u_err1;
	double uo0;
	float uo1;
	float vm;
	//陷波器
	float npf_in0;
	float npf_in1;
	float npf_in2;
	float npf_out0;
	float npf_out1;
	float npf_out2;
}pfc_typedef;

void pfc_init(pfc_typedef *pfc, float t);
void sogi_pll(pfc_typedef *pfc);
void pfc_loop(pfc_typedef *pfc);


#endif
