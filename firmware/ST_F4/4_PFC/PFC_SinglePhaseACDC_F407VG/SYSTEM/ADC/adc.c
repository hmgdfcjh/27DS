#include "system.h" 
#include "adc.h"

uint16_t ADCValue[ADC_NUM];

//��ͨ�� ����ADCģʽ 

static void ADC_DMA_Config(void)
{
	DMA_InitTypeDef DMA_InitStructure;
	NVIC_InitTypeDef NVIC_InitStructure;
	
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_DMA2,ENABLE);
	
		/* ����DMA */
	DMA_InitStructure.DMA_BufferSize = ADC_NUM;//һ���Դ���4������
	DMA_InitStructure.DMA_Channel = DMA_Channel_0;//ADC1 DMAͨ��
	DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralToMemory;//DMA���˷������赽�洢��
	
	DMA_InitStructure.DMA_Memory0BaseAddr = (uint32_t)(uint16_t *)ADCValue;//�洢����ַ
	DMA_InitStructure.DMA_MemoryBurst = DMA_MemoryBurst_Single;//�洢��ͻ��ģʽѡ�񣺵���ģʽ
	DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;//�洢�����ݿ��ȣ�����16λ
	DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable ;//ʹ�ܴ洢����ַ�Զ���������
	DMA_InitStructure.DMA_Mode = DMA_Mode_Circular;//DMA ����ģʽѡ��ѭ��ģʽ
	DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->DR;//�����ַ
	DMA_InitStructure.DMA_PeripheralBurst = DMA_PeripheralBurst_Single;//����ͻ��ģʽѡ�񣺵���ģʽ
	DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;//�������ݿ��ȣ�����16λ
	DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;//��ֹ�����ַ�Զ���������
	DMA_InitStructure.DMA_Priority = DMA_Priority_High;//�������������������ȼ����߼�
	/* FIFO����������� */
	DMA_InitStructure.DMA_FIFOMode = DMA_FIFOMode_Disable;
	DMA_InitStructure.DMA_FIFOThreshold = DMA_FIFOThreshold_HalfFull;
	
	DMA_Init( DMA2_Stream0, &DMA_InitStructure);
    //����DMA�ж�
	NVIC_InitStructure.NVIC_IRQChannel=DMA2_Stream0_IRQn;                   				//ѡ��TIM3�Ķ�ʱ���ж�
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority=0;      			//��ռ���ȼ�Ϊ3
	NVIC_InitStructure.NVIC_IRQChannelSubPriority=2;							//�����ȼ�Ϊ2
	NVIC_InitStructure.NVIC_IRQChannelCmd=ENABLE;					
	NVIC_Init(&NVIC_InitStructure);
	
	//����DMA�ж�
	DMA_ClearITPendingBit(DMA2_Stream0, DMA_IT_TC); //����жϱ�־   
	DMA_ITConfig(DMA2_Stream0, DMA_IT_TC, ENABLE); //��������ж�                                        
    DMA_Cmd(DMA2_Stream0, ENABLE); //ʹ��DMA
	
}	


void ADC_Config(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;
    ADC_InitTypeDef ADC_InitStructure;
	ADC_CommonInitTypeDef ADC_CommonInitStructure;

	
	/* ����ʱ�� */
	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA,ENABLE);
	RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
	
	/* GPIO������� */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN ;//GPIO ���� AD ת�����ܱ�������Ϊģ������ģʽ
	GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_NOPULL ;//������  ������
	GPIO_InitStructure.GPIO_Speed = GPIO_High_Speed ;//����
	
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2| GPIO_Pin_3;
	GPIO_Init (GPIOA,&GPIO_InitStructure);
	
	
	
	ADC_InitStructure.ADC_ContinuousConvMode = ENABLE;//ADC ����ת��ģʽѡ��
	ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;//������ݶ��뷽ʽ
	//ADC �ⲿ����ѡ��(��ʵ���������������������)
//	ADC_InitStructure.ADC_ExternalTrigConv = ADC_ExternalTrigConv_T1_CC1;
	ADC_InitStructure.ADC_ExternalTrigConvEdge = ADC_ExternalTrigConvEdge_None;//��ֹ�ⲿ���ش���
	ADC_InitStructure.ADC_NbrOfConversion = ADC_NUM;//ת��ͨ����Ŀ
	ADC_InitStructure.ADC_Resolution = ADC_Resolution_12b;//ADC �ֱ���ѡ��
	ADC_InitStructure.ADC_ScanConvMode = ENABLE;// ����ɨ��ģʽ����ͨ���ɼ���Ҫ	
		
		
	ADC_Init(ADC1, &ADC_InitStructure);
	
	ADC_CommonInitStructure.ADC_DMAAccessMode = ADC_DMAAccessMode_Disabled;//��ֱֹ�Ӵ洢������ģʽ�����ڶ�� ADC ģʽ��
	ADC_CommonInitStructure.ADC_Mode = ADC_Mode_Independent;// ����ADCģʽ
	ADC_CommonInitStructure.ADC_Prescaler = ADC_Prescaler_Div4;//4��Ƶ  --->21MHz
	ADC_CommonInitStructure.ADC_TwoSamplingDelay = ADC_TwoSamplingDelay_20Cycles;// ����ʱ����	
	
	ADC_CommonInit(&ADC_CommonInitStructure);
	
	ADC_DMA_Config();
	
	//���� ADC ͨ��ת��˳��Ϊ1(��һ��ת��)������ʱ��Ϊ56��ʱ������
	ADC_RegularChannelConfig(ADC1, ADC_Channel_0, 1, ADC_SampleTime_28Cycles);//PA0
	ADC_RegularChannelConfig(ADC1, ADC_Channel_1, 2, ADC_SampleTime_28Cycles);//PA1
	ADC_RegularChannelConfig(ADC1, ADC_Channel_2, 3, ADC_SampleTime_28Cycles);//PA2
	ADC_RegularChannelConfig(ADC1, ADC_Channel_3, 4, ADC_SampleTime_28Cycles);//PA3

	
	ADC_DMARequestAfterLastTransferCmd(ADC1, ENABLE);//ֻҪ��������ת���ͻᷢ��DMA����
	
	ADC_DMACmd(ADC1, ENABLE);//����ֱ�Ӵ洢������ģʽ�����ڵ�һ ADC ģʽ��
	
	ADC_Cmd(ADC1,ENABLE);//ʹ��ADC
	//�ٴ���������ADCת������Ϊ��ADCת��������������һЩ����ʲô�Ŀ���ADCת����������������������
	ADC_SoftwareStartConv(ADC1);//��ʼת������ͨ��
}

float v1,v2,v3,v4;

static float DC_Voltage_From_ADC(uint16_t raw)
{
	float z;
	float voltage;

	z = ((float)raw - DC_VOLTAGE_ADC_CENTER_COUNTS) /
		DC_VOLTAGE_ADC_SCALE_COUNTS;
	voltage = ((((((DC_VOLTAGE_POLY_C6 * z + DC_VOLTAGE_POLY_C5) * z
		+ DC_VOLTAGE_POLY_C4) * z + DC_VOLTAGE_POLY_C3) * z
		+ DC_VOLTAGE_POLY_C2) * z + DC_VOLTAGE_POLY_C1) * z
		+ DC_VOLTAGE_POLY_C0);

	/* The fit is slightly negative around the measured zero point. */
	if (voltage < 0.0f)
	{
		voltage = 0.0f;
	}
	return voltage;
}

void DMA2_Stream0_IRQHandler(void)  
{
    uint16_t r0,r1,r2,r3;
    if(DMA_GetITStatus(DMA2_Stream0, DMA_IT_TCIF0))  //判断DMA传输完成中断  
    {
		DMA_ClearITPendingBit(DMA2_Stream0, DMA_IT_TCIF0);
		/* ADC1 is configured for 12-bit right alignment. */
		r0 = ADC_RAW_12BIT(ADCValue[0]);
		r1 = ADC_RAW_12BIT(ADCValue[1]);
		r2 = ADC_RAW_12BIT(ADCValue[2]);
		r3 = ADC_RAW_12BIT(ADCValue[3]);

		/* PA0: external isolated AC voltage sampling board (AC_U). */
		v1=((float)r0*ADC_REFERENCE_VOLTAGE/(float)ADC_FULL_SCALE_COUNTS
			-AC_VOLTAGE_ZERO_VOLTS)*AC_VOLTAGE_SCALE_V_PER_V;
		v2=((float)r1*ADC_REFERENCE_VOLTAGE/(float)ADC_FULL_SCALE_COUNTS-1.349f)*2.0f/0.196f*0.35f;
		v3=DC_Voltage_From_ADC(r2);
		v4=((float)r3*ADC_REFERENCE_VOLTAGE/(float)ADC_FULL_SCALE_COUNTS-0.628f)*2.0f/1.81f*20.5f;
    }
}





