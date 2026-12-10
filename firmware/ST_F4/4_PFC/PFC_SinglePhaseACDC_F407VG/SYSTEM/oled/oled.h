#ifndef __OLED_H
#define __OLED_H			  	 
#include "sys.h"

// 0.96-inch SH1106 I2C: PB6=SCL, PB7=SDA, 7-bit address 0x3C.
#define OLED_I2C_ADDR     0x78U
#define OLED_SCLK_Clr()   PBout(6)=0
#define OLED_SCLK_Set()   PBout(6)=1
#define OLED_SDIN_Clr()   PBout(7)=0
#define OLED_SDIN_Set()   PBout(7)=1
#define OLED_CMD  0	//д����
#define OLED_DATA 1	//д����
//OLED�����ú���
void OLED_WR_Byte(u8 dat,u8 cmd);	    
void OLED_Display_On(void);
void OLED_Display_Off(void);
void OLED_Refresh_Gram(void);		   				   		    
void OLED_Init(void);
void OLED_Init_KEY(float OLED1,float OLED2,float OLED3,float OLED4,float OLED5,float OLED6,float OLED7,float OLED8);
void OLED_Clear(void);
void OLED_Clear_Part(void);
void OLED_DrawPoint(u8 x,u8 y,u8 t);
void OLED_DrawLine(u8 x1,u8 y1,u8 x2,u8 y2,u8 mode);
void OLED_DrawCircle(u8 x,u8 y,u8 r);
void OLED_ScrollDisplay(u8 num,u8 space,u8 mode);
//void OLED_ShowChar(u8 x,u8 y,u8 chr,u8 size,u8 mode);
void OLED_ShowChar(u8 x,u8 y,u8 chr,u8 size1,u8 mode);
void OLED_ShowNumber(u8 x,u8 y,u32 num,u8 len,u8 size);
//void OLED_ShowString(u8 x,u8 y,const u8 *p);	 
void OLED_ShowString(u8 x,u8 y,u8 *chr,u8 size1,u8 mode);
void OLED_ShowPicture(u8 x,u8 y,u8 sizex,u8 sizey,u8 BMP[],u8 mode);
void OLED_ShowChinese(u8 x,u8 y,u8 num,u8 size1,u8 mode);
void OLED_Showdecimal(u8 x,u8 y,float num,u8 z_len,u8 f_len,u8 size1,u8 mode);

extern u8 OLED_GRAM[128][8];

#endif  
	 

//#ifndef __OLED_H
//#define __OLED_H
//#include "sys.h"
//#include "delay.h"
///***
// *SPI1Ӳ������SSD1306 OLED 
// *ģ����4��SPI�ӿ� Ƭѡ�Ѿ�Ӳ���õ�
// *D/C���ߴ����������� ���ʹ�����������
// *SDA:�������� SCL:ʱ������
// ****/
//#define  OLED_DC      PDout(11)
//#define  OLED_RST     PDout(13)
//#define  OLED_PORT    GPIOC

//#define  OLED_SCL_PIN					GPIO_Pin_2
//#define	 OLED_SDA_PIN					GPIO_Pin_3 

//#define     XLevelL		    0x00
//#define     XLevelH		    0x10
//#define     XLevel		    ((XLevelH&0x0F)*16+XLevelL)
//#define     Max_Column	    128
//#define     Max_Row		    64
//#define	    Brightness	    0xCF
//#define     X_WIDTH         128
//#define     Y_WIDTH         64
//#define		Page			8

//void OLED_WB(uint8_t data);
///*********************LCDд����************************************/ 
//void OLED_WrDat(uint8_t data);
///*********************LCDд����************************************/
//void OLED_WrCmd(uint8_t cmd);
///*********************�趨����************************************/
//void OLED_Set_Pos(uint8_t x, uint8_t y);
///*********************LCDȫ������************************************/
//void OLED_Fill(unsigned char bmp_dat);
///*********************LCD��λ************************************/
//void OLED_CLS(void);
///*********************LCD��ʼ��************************************/
//void OLED_Init(void);
///*********************��ʱ����***********************/
//void LCD_DLY_ms(unsigned int ms);
///***************������������ʾ6*8һ���׼ASCII�ַ���	��ʾ�����꣨x,y����yΪҳ��Χ0��7****************/
//void LCD_P6x8Str(unsigned char x,unsigned char y,unsigned char ch[]);
///*******************������������ʾ8*16һ���׼ASCII�ַ���	 ��ʾ�����꣨x,y����yΪҳ��Χ0��7****************/
//void LCD_P8x16Str(unsigned char x,unsigned char y,unsigned char ch[]);
///*****************������������ʾ16*16����  ��ʾ�����꣨x,y����yΪҳ��Χ0��7****************************/
//void LCD_P16x16Ch(unsigned char x,unsigned char y,unsigned char N);
///*****************������������ʾ32*32����  ��ʾ�����꣨x,y����yΪҳ��Χ0��7****************************/
//void LCD_P32x32Ch(unsigned char x,unsigned char y,unsigned char N);
//void LCD_P8x16BL(unsigned char x,unsigned char y,int xx);

///***********������������ʾ��ʾBMPͼƬ128��64��ʼ������(x,y),x�ķ�Χ0��127��yΪҳ�ķ�Χ0��7*****************/
//void Draw_BMP(unsigned char x0, unsigned char y0,unsigned char x1,unsigned char y1,unsigned char const BMP[]);
//#endif









