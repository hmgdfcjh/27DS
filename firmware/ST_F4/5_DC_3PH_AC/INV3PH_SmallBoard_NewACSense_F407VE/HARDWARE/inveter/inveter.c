#include "inveter.h"

//// p=1   r=50
//#define A0	1.031240262877806f
//#define A1	-1.999253492565163f
//#define A2	0.968259892916150f
//#define B1	1.999253492565163f
//#define B2	-0.999500155793955f

//*  p=0.4  r=50
//#define A0	0.418744157726683f
//#define A1	-0.799701397026065f
//#define A2	0.381055904590899f
//#define B1	1.999253492565163f
//#define B2	-0.999500155793955f

//*p=0.2  r=30
#define A0	0.218744157726683f
#define A1	-0.399850698513033f
#define A2	0.181155873432108f
#define B1	1.999253492565163f
#define B2	-0.999500155793955f
void invt_init(inveter_typedef *invt)
{
	invt->vref = 26.1f;
	invt->ea_ref = 0;
	invt->ec_ref = 0;
	invt->pr_a = 0;
	invt->pr_a1 = 0;
	invt->pr_a2 = 0;
	invt->pr_c = 0;
	invt->pr_c1 = 0;
	invt->pr_c2 = 0;
	invt->ua_err = 0;
	invt->ua_err1 = 0;
	invt->ua_err2 = 0;
	invt->uc_err = 0;
	invt->uc_err1 = 0;
	invt->uc_err2 = 0;
	invt->ea = 0;
	invt->ec = 0;
	invt->eab = 0;
	invt->ebc = 0;
	invt->ia = 0;
	invt->ic = 0;
	
}

void invt_loop(inveter_typedef *invt)
{
	static float max, min;
	invt->ua_err = invt->ea_ref - invt->ea;
	invt->uc_err = invt->ec_ref - invt->ec;
	invt->pr_a = A0*invt->ua_err + A1*invt->ua_err1 + A2*invt->ua_err2 + B1*invt->pr_a1 + B2*invt->pr_a2;
	invt->pr_c = A0*invt->uc_err + A1*invt->uc_err1 + A2*invt->uc_err2 + B1*invt->pr_c1 + B2*invt->pr_c2;
	invt->ua_err2 = invt->ua_err1;
	invt->ua_err1 = invt->ua_err;
	invt->pr_a2 = invt->pr_a1;
	invt->pr_a1 = invt->pr_a;
	invt->uc_err2 = invt->uc_err1;
	invt->uc_err1 = invt->uc_err;
	invt->pr_c2 = invt->pr_c1;
	invt->pr_c1 = invt->pr_c;
	//spwm
	invt->vm_a = (invt->pr_a - invt->ia)*0.02f;
	if(invt->vm_a>0.98f)	invt->vm_a = 0.98f;				//使用svpwm调制需要将限幅注释
	if(invt->vm_a<-0.98f)	invt->vm_a = -0.98f;
	invt->vm_c = (invt->pr_c - invt->ic)*0.02f;
	if(invt->vm_c>0.98f)	invt->vm_c = 0.98f;
	if(invt->vm_c<-0.98f)	invt->vm_c = -0.98f;
	invt->vm_b = -invt->vm_a - invt->vm_c;
	//svpwm
//	invt->vm_a = 0.5f + 0.5f*invt->vm_a;
//	invt->vm_b = 0.5f + 0.5f*invt->vm_b;
//	invt->vm_c = 0.5f + 0.5f*invt->vm_c;
//	max = invt->vm_a;
//	min = invt->vm_a;
//	if(invt->vm_b>max)		max=invt->vm_b;
//	if(invt->vm_b<min)		min=invt->vm_b;
//	if(invt->vm_c>max)		max=invt->vm_c;
//	if(invt->vm_c<min)		min=invt->vm_c;
//	invt->svm_a = (1.0f - max - min)*0.5f + invt->vm_a;
//	invt->svm_b = (1.0f - max - min)*0.5f + invt->vm_b;
//	invt->svm_c = (1.0f - max - min)*0.5f + invt->vm_c;
	
}

