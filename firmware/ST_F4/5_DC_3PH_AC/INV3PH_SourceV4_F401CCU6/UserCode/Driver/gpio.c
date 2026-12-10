/****************************************************************************************
  * @file    gpio.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "gpio.h"
  

// GPIO初始化函数
void GpioInit(void)
{
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_SYSCFG, ENABLE);
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA | RCC_AHB1Periph_GPIOB | RCC_AHB1Periph_GPIOC, ENABLE);

    // GPIO初始化
    GpioInitConfig(GPIOC, GPIO_Pin_1, GPIO_Mode_IN, GPIO_PuPd_UP);     // ONOFF
    GpioInitConfig(GPIOC, GPIO_Pin_0, GPIO_Mode_IN, GPIO_PuPd_UP);     // CLR
    GpioInitConfig(GPIOB, GPIO_Pin_3, GPIO_Mode_IN, GPIO_PuPd_UP);     // ENC1
    GpioInitConfig(GPIOC, GPIO_Pin_3, GPIO_Mode_IN, GPIO_PuPd_UP);     // ENC2
    GpioInitConfig(GPIOC, GPIO_Pin_2, GPIO_Mode_IN, GPIO_PuPd_UP);     // ENC3
    GpioInitConfig(GPIOC, GPIO_Pin_13, GPIO_Mode_OUT, GPIO_PuPd_DOWN); // LED1
    GpioInitConfig(GPIOC, GPIO_Pin_14, GPIO_Mode_OUT, GPIO_PuPd_DOWN); // LED2
    GpioInitConfig(GPIOC, GPIO_Pin_15, GPIO_Mode_OUT, GPIO_PuPd_DOWN); // LED3
    GpioInitConfig(GPIOA, GPIO_Pin_11, GPIO_Mode_OUT, GPIO_PuPd_UP);   // SCL
    GpioInitConfig(GPIOA, GPIO_Pin_12, GPIO_Mode_OUT, GPIO_PuPd_UP);   // SDA
    GpioInitConfig(GPIOB, GPIO_Pin_12, GPIO_Mode_IN, GPIO_PuPd_UP);    // KEY1
    GpioInitConfig(GPIOC, GPIO_Pin_6, GPIO_Mode_IN, GPIO_PuPd_UP);     // KEY2
    GpioInitConfig(GPIOC, GPIO_Pin_7, GPIO_Mode_IN, GPIO_PuPd_UP);     // KEY3
    GpioInitConfig(GPIOC, GPIO_Pin_8, GPIO_Mode_IN, GPIO_PuPd_UP);     // KEY4
    GpioInitConfig(GPIOA, GPIO_Pin_15, GPIO_Mode_IN, GPIO_PuPd_UP);    // ADDR1
    GpioInitConfig(GPIOC, GPIO_Pin_10, GPIO_Mode_IN, GPIO_PuPd_UP);    // ADDR2
    GpioInitConfig(GPIOC, GPIO_Pin_11, GPIO_Mode_IN, GPIO_PuPd_UP);    // ADDR3
    GpioInitConfig(GPIOC, GPIO_Pin_12, GPIO_Mode_IN, GPIO_PuPd_UP);    // ADDR4
    GpioInitConfig(GPIOB, GPIO_Pin_0, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // VAC3
    GpioInitConfig(GPIOA, GPIO_Pin_7, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // VAC2
    GpioInitConfig(GPIOA, GPIO_Pin_6, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // VAC1
    GpioInitConfig(GPIOA, GPIO_Pin_5, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // IC
    GpioInitConfig(GPIOA, GPIO_Pin_4, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // IB
    GpioInitConfig(GPIOA, GPIO_Pin_3, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // IA
    GpioInitConfig(GPIOA, GPIO_Pin_2, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // VO
    GpioInitConfig(GPIOA, GPIO_Pin_1, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // IO
    GpioInitConfig(GPIOA, GPIO_Pin_0, GPIO_Mode_AN, GPIO_PuPd_NOPULL); // VDC
    GpioInitConfig(GPIOB, GPIO_Pin_6, GPIO_Mode_AF, GPIO_PuPd_UP);     // SCITX
    GpioInitConfig(GPIOB, GPIO_Pin_7, GPIO_Mode_AF, GPIO_PuPd_UP);     // SCIRX
    GpioInitConfig(GPIOB, GPIO_Pin_13, GPIO_Mode_AF, GPIO_PuPd_DOWN);  // PWMCL
    GpioInitConfig(GPIOB, GPIO_Pin_14, GPIO_Mode_AF, GPIO_PuPd_DOWN);  // PWMBL
    GpioInitConfig(GPIOB, GPIO_Pin_15, GPIO_Mode_AF, GPIO_PuPd_DOWN);  // PWMAL
    GpioInitConfig(GPIOA, GPIO_Pin_8, GPIO_Mode_AF, GPIO_PuPd_DOWN);   // PWMCH
    GpioInitConfig(GPIOA, GPIO_Pin_9, GPIO_Mode_AF, GPIO_PuPd_DOWN);   // PWMBH
    GpioInitConfig(GPIOA, GPIO_Pin_10, GPIO_Mode_AF, GPIO_PuPd_DOWN);  // PWMAH
    GpioInitConfig(GPIOB, GPIO_Pin_9, GPIO_Mode_OUT, GPIO_PuPd_DOWN);  // TS1
    GpioInitConfig(GPIOB, GPIO_Pin_5, GPIO_Mode_OUT, GPIO_PuPd_DOWN);  // TS2
    GpioInitConfig(GPIOB, GPIO_Pin_8, GPIO_Mode_OUT, GPIO_PuPd_DOWN);  // TS3
    GpioInitConfig(GPIOB, GPIO_Pin_4, GPIO_Mode_OUT, GPIO_PuPd_DOWN);  // TS4
    // 引脚复用
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource6, GPIO_AF_USART1);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource7, GPIO_AF_USART1);
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource8, GPIO_AF_TIM1);
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource9, GPIO_AF_TIM1);
    GPIO_PinAFConfig(GPIOA, GPIO_PinSource10, GPIO_AF_TIM1);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource13, GPIO_AF_TIM1);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource14, GPIO_AF_TIM1);
    GPIO_PinAFConfig(GPIOB, GPIO_PinSource15, GPIO_AF_TIM1);
}

// GPIO工作模式初始化函数
void GpioInitConfig(GPIO_TypeDef * GPIO_Type, uint32_t GPIO_Pin, GPIOMode_TypeDef GPIO_Mode, GPIOPuPd_TypeDef GPIO_PuPd_Mode)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_Mode;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_100MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode;
    GPIO_InitStructure.GPIO_OType = GPIO_OType_PP;
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin;
    GPIO_Init(GPIO_Type, &GPIO_InitStructure);
}

// GPIO电平翻转函数
void GpioOutputToggle(GPIO_TypeDef * GPIO_Type, uint32_t GPIO_Pin)
{
    if (GPIO_ReadOutputDataBit(GPIO_Type, GPIO_Pin)) {
        GPIO_ResetBits(GPIO_Type, GPIO_Pin);
    } else {
        GPIO_SetBits(GPIO_Type, GPIO_Pin);
    }
}
