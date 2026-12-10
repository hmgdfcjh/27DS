#ifndef __CALCULATE_H
#define __CALCULATE_H	

#include "sys.h" 
#include "pid.h"
#include "pfc.h"

extern pid_typedef 	pfc_loop;	


void pid_change(pid_typedef *pid, uint16_t x);
void pfc_change(pfc_typedef *pfc);


#endif
