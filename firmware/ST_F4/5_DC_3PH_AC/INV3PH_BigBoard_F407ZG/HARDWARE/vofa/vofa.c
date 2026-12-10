#include "sys.h"
#include "usart.h"
#include "vofa.h"


//vofa官方协定的尾针数据
uint8_t tail[4] = {0x00, 0x00, 0x80, 0x7f};


//定义联合体
union vo
{
	float 	 data_f;
	uint32_t data_d;
}vofa;


/**
  * 浮点型数据转整型 
  *   vofa_f:  需要转换的浮点型数据
  * Arrtbyte:  存储浮点型数据的8位整型数组
  *       >>:  移位算法 
  */
void Float_to_byte(float vofa_f, uint8_t *Arrybyte)
{
	vofa.data_f = vofa_f;
	Arrybyte[0] = vofa.data_d;
	Arrybyte[1] = vofa.data_d >> 8;
	Arrybyte[2] = vofa.data_d >> 16;
	Arrybyte[3] = vofa.data_d >> 24;
}

														
/**
  * 串口给vofa发送浮点型数据，只有一条数据曲线
  * Arrybyte:  待传送的数组
  *        i:  32位float型转换为8位整型，需大小为4的数组
  */
void send_to_vofa1(uint8_t *Arrybyte)
{
	uint8_t i;
	for(i=0; i<4; i++)
	{
		USART_SendData(USART1, Arrybyte[i]);
		while(USART_GetFlagStatus(USART1,USART_FLAG_TC)!=SET);//等待发送结束
	}
	for(i=0; i<4; i++)
	{
		USART_SendData(USART1, tail[i]);
		while(USART_GetFlagStatus(USART1,USART_FLAG_TC)!=SET);//等待发送结束
	}
}


/**
  * 串口给vofa发送多组浮点型数据，每组为一条曲线
  *   &vofa_f:  需要传送的数组
  * &Arrybyte:  与Float_to_byte函数中的一个作用
  *    length:  vofa_f数组长度，对应理解为曲线个数
  *	     补充:	也可以将vofa_f替换为二维数组另写一个函数，可以方便自己来做选择
  */
void send_to_vofa2(float *vofa_f, uint8_t *Arrybyte,uint8_t length)
{
	uint8_t i,j;
	for(j=0; j<length; j++)
	{
		Float_to_byte(vofa_f[j],Arrybyte);
		for(i=0; i<4; i++)
		{
			USART_SendData(USART1, Arrybyte[i]);
			while(USART_GetFlagStatus(USART1,USART_FLAG_TC)!=SET);//等待发送结束
		}
	}
	for(i=0; i<4; i++)
	{
		USART_SendData(USART1, tail[i]);
		while(USART_GetFlagStatus(USART1,USART_FLAG_TC)!=SET);//等待发送结束
	}
}
