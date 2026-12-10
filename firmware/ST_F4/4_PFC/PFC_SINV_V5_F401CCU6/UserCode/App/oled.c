/****************************************************************************************
  * @file    oled.c
  * @author  赛博电子
  * @version V1.0.0
  * @date    01-July-2025
  * @淘宝店铺链接：https://shop430258420.taobao.com
  * @LegalDeclaration ：本文档内容难免存在Bug，仅限于交流学习，禁止用于任何的商业用途
  * @Copyright   著作权归淘宝店铺 “赛博电子” 所有
*****************************************************************************************/

#include "main.h"
#include "oled.h"
#include "font.h"


void OledWrByte(unsigned dat, unsigned cmd)
{
    if(cmd) {
        WriteIicData(dat);
    } else {
        WriteIicCommand(dat);
    }
}

void WriteIicCommand(unsigned IIC_Command)
{
    IicStart();
    WriteIicByte(0x78);
    IicWaitAck();    
    WriteIicByte(0x00);
    IicWaitAck();    
    WriteIicByte(IIC_Command); 
    IicWaitAck();    
    IicStop();
}

void WriteIicData(unsigned IIC_Data)
{
    IicStart();
    WriteIicByte(0x78);
    IicWaitAck();    
    WriteIicByte(0x40);
    IicWaitAck();    
    WriteIicByte(IIC_Data);
    IicWaitAck();    
    IicStop();
}

void IicStart(void)
{
    OLED_SCLK_Set;
    OLED_SDIN_Set;
    OLED_SDIN_Clr;
    OLED_SCLK_Clr;
}

void WriteIicByte(unsigned char IIC_Byte)
{
    unsigned char i;
    unsigned char m, da;
    da = IIC_Byte;
    OLED_SCLK_Clr;
    for(i = 0; i < 8; i++) {
        m = da;
        m = m & 0x80;
        if(m == 0x80) {
            OLED_SDIN_Set;
        } else {
            OLED_SDIN_Clr;
        } 
        da = da << 1;
        OLED_SCLK_Set;
        OLED_SCLK_Clr;
    }
}

void IicWaitAck(void)
{
    OLED_SCLK_Set ;
    OLED_SCLK_Clr;
}

void IicStop(void)
{
    OLED_SCLK_Set ;
    OLED_SDIN_Clr;
    OLED_SDIN_Set;
}

void OledClear(void)  
{  
    uint8_t i, n;            
    for(i = 0; i < 8; i++) {  
        OledWrByte(0xb0 + i, OLED_CMD);
        OledWrByte(0x00, OLED_CMD);
        OledWrByte(0x10, OLED_CMD);
        for(n = 0; n < 128; n++) {
            OledWrByte(0, OLED_DATA); 
        }
    }
}

void OledShowNum(uint8_t x, uint8_t y, uint32_t num, uint8_t len, uint8_t size2)
{             
    uint8_t t, temp;
    uint8_t enshow = 0;                           
    for(t = 0; t < len; t++) {
        temp = (num / OledPow(10, (len - t - 1))) % 10;
        if((enshow == 0) && (t < (len-1))) {
            if(temp == 0) {
                OledShowChar((x + (size2 / 2) * t), y, ' ', size2);
                continue;
            }else {
                enshow = 1; 
            }
        }
        OledShowChar((x + (size2 / 2) * t), y, temp + '0', size2); 
    }
}

void OledShowString(uint8_t x, uint8_t y, uint8_t * chr, uint8_t Char_Size)
{
    unsigned j = 0;
    while (chr[j] != '\0') {
        OledShowChar(x, y, chr[j], Char_Size);
        x += 8;
        if(x > 120) {
            x = 0;
            y += 2;
        }
        j++;
    }
}

void OledShowChar(uint8_t x, uint8_t y, uint8_t chr, uint8_t Char_Size)
{          
    unsigned c = 0, i = 0;    
    c = chr - ' ';           
    if(x > (Max_Column - 1)) {
        x = 0;
        y = y + 2;
    }
    if(Char_Size == 16) {
        OledSetPos(x, y);    
        for(i = 0; i < 8; i++) {
            OledWrByte(F8X16[c * 16 + i], OLED_DATA);
        }
        OledSetPos(x, y + 1);
        for(i = 0; i < 8; i++) {
            OledWrByte(F8X16[c * 16 + i + 8], OLED_DATA);
        }
    } else {
        OledSetPos(x, y);
        for(i = 0; i < 6; i++) {
        OledWrByte(F6x8[c][i], OLED_DATA);
        }
    }
}

void OledSetPos(unsigned x, unsigned y) 
{   
    OledWrByte(0xb0 + y, OLED_CMD);
    OledWrByte(((x & 0xf0) >> 4) | 0x10, OLED_CMD);
    OledWrByte((x & 0x0f), OLED_CMD); 
}   

uint32_t OledPow(uint8_t m, uint8_t n)
{
    uint32_t result = 1;     
    while(n--) {
        result *= m;
    }
    return result;
}

void OledOn(void)
{
    uint8_t i, n;            
    for(i = 0; i < 8; i++) {
        OledWrByte(0xb0 + i, OLED_CMD);
        OledWrByte(0x00, OLED_CMD);
        OledWrByte(0x10, OLED_CMD);
        for(n = 0; n < 128; n++) {
            OledWrByte(1, OLED_DATA);
        }
    }
}

void OledDisplayOn(void)
{
    OledWrByte(0X8D, OLED_CMD);
    OledWrByte(0X14, OLED_CMD);
    OledWrByte(0XAF, OLED_CMD);
}
 
void OledDisplayOff(void)
{
    OledWrByte(0X8D, OLED_CMD);
    OledWrByte(0X10, OLED_CMD);
    OledWrByte(0XAE, OLED_CMD);
}

void OledInit(void)
{
    OledWrByte(0xAE, OLED_CMD);  
    OledWrByte(0x00, OLED_CMD);  
    OledWrByte(0x10, OLED_CMD);  
    OledWrByte(0x40, OLED_CMD);  
    OledWrByte(0xB0, OLED_CMD);  
    OledWrByte(0x81, OLED_CMD);  
    OledWrByte(0xFF, OLED_CMD);  
    OledWrByte(0xA1, OLED_CMD);  
    OledWrByte(0xA6, OLED_CMD);  
    OledWrByte(0xA8, OLED_CMD);  
    OledWrByte(0x3F, OLED_CMD);  
    OledWrByte(0xC8, OLED_CMD);  
    OledWrByte(0xD3, OLED_CMD);  
    OledWrByte(0x00, OLED_CMD);
    OledWrByte(0xD5, OLED_CMD);  
    OledWrByte(0x80, OLED_CMD);
    OledWrByte(0xD8, OLED_CMD);  
    OledWrByte(0x05, OLED_CMD);
    OledWrByte(0xD9, OLED_CMD);  
    OledWrByte(0xF1, OLED_CMD);
    OledWrByte(0xDA, OLED_CMD);  
    OledWrByte(0x12, OLED_CMD);
    OledWrByte(0xDB, OLED_CMD);  
    OledWrByte(0x30, OLED_CMD);
    OledWrByte(0x8D, OLED_CMD);  
    OledWrByte(0x14, OLED_CMD);
    OledWrByte(0xAF, OLED_CMD);  

    OledClear();
}  
