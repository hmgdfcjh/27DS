/****************************************************************************************
  * @file    adc.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "adc.h"
#include "tim.h"


uint16_t g_adcResult[9] = {0};

// ADC初始化函数
void AdcInit(void)
{
    ADC_InitTypeDef ADC_InitStructure;                           // ADC采样初始化结构体
    ADC_CommonInitTypeDef ADC_CommonInitStructure;               // ADC模式初始化结构体
    DMA_InitTypeDef DMA_InitStructure;                           // DMA初始化结构体
    
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC, ENABLE);          // 使能ADC1时钟
    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA2 , ENABLE);        // 使能DMA2时钟

    ADC_DeInit();
    ADC_StructInit(&ADC_InitStructure);                          // 初始化ADC配置结构体

    ADC_CommonInitStructure.ADC_Mode = ADC_Mode_Independent;                    // ADC1独立模式，即不会ADC1采样同时也触发ADC2采样                                                  
    ADC_CommonInitStructure.ADC_DMAAccessMode = ADC_DMAAccessMode_Disabled;     // 因为采用12bit的AD转换，选用DMA模式1
    ADC_CommonInitStructure.ADC_Prescaler = ADC_Prescaler_Div2;                 // ADC1采用DMA的循环模式 
    ADC_CommonInitStructure.ADC_TwoSamplingDelay = 0;                           // 采样间隔无相位差
    ADC_CommonInit(&ADC_CommonInitStructure);

    ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;                           // 采用触发模式，即触发事件后进行一轮ADC通道的采样
    ADC_InitStructure.ADC_Resolution = ADC_Resolution_12b;                        // ADC1精度为12位
    ADC_InitStructure.ADC_ExternalTrigConv = ADC_ExternalTrigConv_T3_TRGO;        // ADC1外部触发源对应TIM3的TRGO事件
    ADC_InitStructure.ADC_ExternalTrigConvEdge = ADC_ExternalTrigConvEdge_Rising; // ADC1外部触发启动转换：上升沿触发
    ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;                        // 采集的数据右对齐
    ADC_InitStructure.ADC_ScanConvMode = ENABLE;                                  // 使能扫描模式
    ADC_InitStructure.ADC_NbrOfConversion = 9;                                    // 扫描采样通道数量9个
    ADC_Init(ADC1, &ADC_InitStructure);
    
    ADC_RegularChannelConfig(ADC1, ADC_Channel_0, 1,ADC_SampleTime_15Cycles ); //开启通道7，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_1, 2,ADC_SampleTime_15Cycles ); //开启通道8，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_2, 3,ADC_SampleTime_15Cycles ); //开启通道9，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_3, 4,ADC_SampleTime_15Cycles ); //开启通道7，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_4, 5,ADC_SampleTime_15Cycles ); //开启通道8，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_5, 6,ADC_SampleTime_15Cycles ); //开启通道9，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_6, 7,ADC_SampleTime_15Cycles ); //开启通道7，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_7, 8,ADC_SampleTime_15Cycles ); //开启通道8，7.5周期的电压保持时间
    ADC_RegularChannelConfig(ADC1, ADC_Channel_8, 9,ADC_SampleTime_15Cycles ); //开启通道8，7.5周期的电压保持时间

    ADC_Cmd(ADC1, ENABLE);                                                      // 使能ADC1
    ADC_DMACmd(ADC1, ENABLE);                                                   // 使能ADC1的DMA功能
    ADC_DMARequestAfterLastTransferCmd(ADC1, ENABLE); 

    DMA_DeInit(DMA2_Stream4);                                                   // 复位DMA1_CH1

    DMA_InitStructure.DMA_Channel = DMA_Channel_0;                              // 使用通道0
    DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t) &(ADC1->DR);          // DMA外设地址连接到AD1的数据寄存器
    DMA_InitStructure.DMA_Memory0BaseAddr = (uint32_t) g_adcResult;             // DMA内存地址连接到数组g_adcResult的地址
    DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralToMemory;                     // 从外设读数据
    DMA_InitStructure.DMA_BufferSize = 9;                                       // DMA通道数为9
    DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;            // 不使能外设地址递增
    DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable;                     // 使能内存地址递增
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord; // 一次读取16bit
    DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;         // 一次存储16bit
    DMA_InitStructure.DMA_Mode = DMA_Mode_Circular;                             // DMA为循环模式
    DMA_InitStructure.DMA_Priority = DMA_Priority_VeryHigh;                     // 优先级设定为高
    DMA_Init(DMA2_Stream4, &DMA_InitStructure);
    DMA_Cmd(DMA2_Stream4, ENABLE);                                              // 使能DMA 

    DMA_ITConfig(DMA2_Stream4, DMA_IT_TC, ENABLE);                              // DMA2_CH0传输结束中断
}
