#ifndef __INVETER_H
#define __INVETER_H

#include "sys.h"



//定义pfc双闭环的实际值输入参数结构体
typedef struct
{
	//
	float ea_ref;
	float ec_ref;
	float pr_a;
	float pr_a1;
	float pr_a2;
	float pr_c;
	float pr_c1;
	float pr_c2;
	float ua_err;
	float ua_err1;
	float ua_err2;
	float uc_err;
	float uc_err1;
	float uc_err2;
	//
	float eab;
	float ebc;
	float ea;
	float ec;
	float ia;
	float ib;
	float ic;
	//
	float vref;
	float vm_a;
	float vm_b;
	float vm_c;
	float svm_a;
	float svm_b;
	float svm_c;
	
}inveter_typedef;


void invt_init(inveter_typedef *invt);
void invt_loop(inveter_typedef *invt);


#endif
