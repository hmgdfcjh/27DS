#include "pid.h"
#include "main.h"

/************************************************/
/*         max:控制量能够取的最大值             */
/*         min:控制量能够取的最小值             */
/************************************************/
static PID_Struct pid;

float PID_X(float now,float target,float kp,float add_limit,float out_limit)//add_limit是单次增加最大值 如100即为单次转换输出不能超过+-100
{
	//out_limit 是总输出限位 如100 即总输出不能超出+-100的范围 防止长时间低于或高于 对于突变反应不及时
	static float OUT=1000;//设定调制系数
	pid.reaval=now;//当前值
	pid.Ek=target-pid.reaval;//当前误差，指定值减去当前值
	pid.Pout=kp*(pid.Ek-pid.Ek_1); //P公式
	pid.Iout=pid.Kp_I*pid.Ek*pid.T/pid.Ti;//I公式
	pid.Dout=pid.Kp_D*pid.Td*(pid.Ek-pid.Ek_1-pid.Ek_1+pid.Ek_2)/pid.T;//D公式
	pid.OUT_Single=pid.Pout+pid.Iout+pid.Dout;
	
	if(pid.OUT_Single>add_limit)pid.OUT_Single=add_limit;//限位
	else if(pid.OUT_Single<-add_limit)pid.OUT_Single=-add_limit;
	OUT+=pid.OUT_Single;
	
	if(OUT>out_limit)OUT=out_limit;//输出限位，限位的范围是300-sum_limit(自行设定)
	else if(OUT<100)OUT=100;
	pid.Ek_2=pid.Ek_1;//将上次误差赋值给上上次误差
	pid.Ek_1=pid.Ek;//将当前误差赋值给上次误差
	return OUT;
}
void init_PID()
{
	pid.Kp_P=0.10f;
	pid.Kp_I=4;
	pid.Kp_D=0;
	pid.target=1580;
	pid.T=1;
	pid.Td=2;
	pid.Ti=100;
	pid.reaval=1000;
	pid.Ek_2=0;
	pid.Ek_1=0;
	pid.Ek=0;
}


