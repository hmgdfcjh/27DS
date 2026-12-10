#ifndef __USART_H
#define __USART_H
#include "stdio.h"	
#include "stm32f4xx_conf.h"
#include "sys.h" 
#define USART12_LENGTH  		10 	//接收有效字节数
#define USART_REC_LEN  			20 	//定义最大接收字节数 200
#define EN_USART2_RX 			1   //使能（1）/禁止（0）串口1接收
extern u16 Send_Byte[8];
extern u16 USART_RX_BUF[USART_REC_LEN]; //接收缓冲,最大USART_REC_LEN个字节.末字节为换行符 
extern u16 USART_RX_STA;         		//接收状态标记
extern u16 RX_Byte[8];
//如果想串口中断接收，请不要注释以下宏定义
void uart_init(u32 bound);
void uart4_init(u32 bound);
void uart1_init(u32 bound);

void usart4_send(u8 data);
void usart2_send(u16 data);
void usartx_send_byte(u16 *data,u8 count);
int USART2_IRQHandler(void);
#endif


