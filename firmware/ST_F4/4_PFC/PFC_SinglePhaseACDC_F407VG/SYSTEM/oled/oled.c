#include "oled.h"
#include "stdlib.h"
#include "oledfont.h"  	 
#include "delay.h"




u8 OLED_GRAM[128][8];
u16 OLED_count=0;

/* 0.96-inch SH1106, 128x64, software I2C on PB6/PB7. */
static void OLED_I2C_Delay(void)
{
    /* About 200 kHz at 168 MHz; SH1106 supports standard/fast I2C. */
    delay_us(2);
}

static void OLED_I2C_Start(void)
{
    OLED_SDIN_Set();
    OLED_SCLK_Set();
    OLED_I2C_Delay();
    OLED_SDIN_Clr();
    OLED_I2C_Delay();
    OLED_SCLK_Clr();
}

static void OLED_I2C_Stop(void)
{
    OLED_SDIN_Clr();
    OLED_SCLK_Set();
    OLED_I2C_Delay();
    OLED_SDIN_Set();
    OLED_I2C_Delay();
}

static void OLED_I2C_BusRecovery(void)
{
    u8 pulse;

    OLED_SDIN_Set();
    for (pulse = 0U; pulse < 9U; ++pulse)
    {
        OLED_SCLK_Clr();
        OLED_I2C_Delay();
        OLED_SCLK_Set();
        OLED_I2C_Delay();
    }
    OLED_I2C_Stop();
}
static void OLED_I2C_WriteByte(u8 data)
{
    u8 bit;
    for (bit = 0; bit < 8; bit++)
    {
        OLED_SCLK_Clr();
        if ((data & 0x80U) != 0U)
        {
            OLED_SDIN_Set();
        }
        else
        {
            OLED_SDIN_Clr();
        }
        OLED_I2C_Delay();
        OLED_SCLK_Set();
        OLED_I2C_Delay();
        data <<= 1;
    }

    /* Release SDA and generate the ninth clock for the slave ACK. */
    OLED_SCLK_Clr();
    OLED_SDIN_Set();
    OLED_I2C_Delay();
    OLED_SCLK_Set();
    OLED_I2C_Delay();
    OLED_SCLK_Clr();
}

static void OLED_I2C_Begin(u8 control)
{
    OLED_I2C_Start();
    OLED_I2C_WriteByte(OLED_I2C_ADDR);
    OLED_I2C_WriteByte(control);
}

void OLED_Refresh_Gram(void)
{
    u8 page;
    u8 column;

    for (page = 0; page < 8; page++)
    {
        OLED_WR_Byte((u8)(0xB0U + page), OLED_CMD);
        OLED_WR_Byte(0x02U, OLED_CMD);
        OLED_WR_Byte(0x10U, OLED_CMD);

        OLED_I2C_Begin(0x40U);
        for (column = 0; column < 128; column++)
        {
            OLED_I2C_WriteByte(OLED_GRAM[column][page]);
        }
        OLED_I2C_Stop();
    }
}

void OLED_WR_Byte(u8 dat, u8 cmd)
{
    OLED_I2C_Begin((cmd == OLED_DATA) ? 0x40U : 0x00U);
    OLED_I2C_WriteByte(dat);
    OLED_I2C_Stop();
}//**********************************************//
void OLED_Display_On(void)
{
	OLED_WR_Byte(0XAF,OLED_CMD);  //SH1106 DISPLAY ON
}


void OLED_Display_Off(void)
{
	OLED_WR_Byte(0XAE,OLED_CMD);  //SH1106 DISPLAY OFF
}	


void OLED_Clear(void)  
{  
	u8 i,n;  
	for(i=0;i<8;i++)for(n=0;n<128;n++)OLED_GRAM[n][i]=0X00;  
	OLED_Refresh_Gram();//更新显示
}


//画点 
//x:0~127
//y:0~63
//t:1 填充 0,清空				   
void OLED_DrawPoint(u8 x,u8 y,u8 t)
{
	u8 pos,bx,temp=0;
	if(x>127||y>63)return;//超出范围了.
	pos=7-y/8;
	bx=y%8;
	temp=1<<(7-bx);
	if(t)OLED_GRAM[x][pos]|=temp;
	else OLED_GRAM[x][pos]&=~temp;	    
}


//画线//
void OLED_DrawLine(u8 x1,u8 y1,u8 x2,u8 y2,u8 mode)
{
	u16 t; 
	int xerr=0,yerr=0,delta_x,delta_y,distance;
	int incx,incy,uRow,uCol;
	delta_x=x2-x1; //计算坐标增量 
	delta_y=y2-y1;
	uRow=x1;//画线起点坐标
	uCol=y1;
	if(delta_x>0)incx=1; //设置单步方向 
	else if (delta_x==0)incx=0;//垂直线 
	else {incx=-1;delta_x=-delta_x;}
	if(delta_y>0)incy=1;
	else if (delta_y==0)incy=0;//水平线 
	else {incy=-1;delta_y=-delta_x;}
	if(delta_x>delta_y)distance=delta_x; //选取基本增量坐标轴 
	else distance=delta_y;
	for(t=0;t<distance+1;t++)
	{
		OLED_DrawPoint(uRow,uCol,mode);//画点
		xerr+=delta_x;
		yerr+=delta_y;
		if(xerr>distance)
		{
			xerr-=distance;
			uRow+=incx;
		}
		if(yerr>distance)
		{
			yerr-=distance;
			uCol+=incy;
		}
	}
}
//x,y:圆心坐标
//r:圆的半径
void OLED_DrawCircle(u8 x,u8 y,u8 r)
{
	int a, b,num;
    a = 0;
    b = r;
    while(2 * b * b >= r * r)      
    {
        OLED_DrawPoint(x + a, y - b,1);
        OLED_DrawPoint(x - a, y - b,1);
        OLED_DrawPoint(x - a, y + b,1);
        OLED_DrawPoint(x + a, y + b,1);
 
        OLED_DrawPoint(x + b, y + a,1);
        OLED_DrawPoint(x + b, y - a,1);
        OLED_DrawPoint(x - b, y - a,1);
        OLED_DrawPoint(x - b, y + a,1);
        
        a++;
        num = (a * a + b * b) - r*r;//计算画的点离圆心的距离
        if(num > 0)
        {
            b--;
            a--;
        }
    }
}

////在指定位置显示一个字符,包括部分字符
////x:0~127
////y:0~63
////mode:0,反白显示;1,正常显示				 
////size:选择字体 16/12 
//void OLED_ShowChar(u8 x,u8 y,u8 chr,u8 size,u8 mode)
//{      			    
//	u8 temp,t,t1;
//	u8 y0=y;
//	chr=chr-' ';//得到偏移后的值				   
//    for(t=0;t<size;t++)
//    {   
//		if(size==12)temp=oled_asc2_1206[chr][t];  //调用1206字体
//			
//		else temp=oled_asc2_1608[chr][t];		 //调用1608字体 	                          
//        for(t1=0;t1<8;t1++)
//		{
//			if(temp&0x80)OLED_DrawPoint(x,y,mode);
//			else OLED_DrawPoint(x,y,!mode);
//			temp<<=1;
//			y++;
//			if((y-y0)==size)
//			{
//				y=y0;
//				x++;
//				break;
//			}
//		}  	 
//    }          
//}
//m^n函数
u32 oled_pow(u8 m,u8 n)
{
	u32 result=1;	 
	while(n--)result*=m;    
	return result;
}				  
//显示2个数字
//x,y :起点坐标	 
//len :数字的位数
//size:字体大小
//mode:模式	0,填充模式;1,叠加模式
//num:数值(0~4294967295);	 		  
void OLED_ShowNumber(u8 x,u8 y,u32 num,u8 len,u8 size)
{         	
	u8 t,temp;
	u8 enshow=0;						   
	for(t=0;t<len;t++)
	{
		temp=(num/oled_pow(10,len-t-1))%10;
		if(enshow==0&&t<(len-1))
		{
			if(temp==0)
			{
				OLED_ShowChar(x+(size/2)*t,y,' ',size,1);
				continue;
			}else enshow=1; 
		 	 
		}
	 	OLED_ShowChar(x+(size/2)*t,y,temp+'0',size,1); 
	}
} 

////显示字符串
////x,y:起点坐标  
////*p:字符串起始地址
////用16字体
//void OLED_ShowString(u8 x,u8 y,const u8 *p)
//{
//#define MAX_CHAR_POSX 122
//#define MAX_CHAR_POSY 58          
//    while(*p!='\0')
//    {       
//        if(x>MAX_CHAR_POSX){x=0;y+=16;}
//        if(y>MAX_CHAR_POSY){y=x=0;OLED_Clear();}
//        OLED_ShowChar(x,y,*p,12,1);	 
//        x+=8;
//        p++;
//    }  
//}	   


//在指定位置显示一个字符,包括部分字符
//x:0~127
//y:0~63
//size1:选择字体 6x8/6x12/8x16/12x24
//mode:0,反色显示;1,正常显示
void OLED_ShowChar(u8 x,u8 y,u8 chr,u8 size1,u8 mode)
{
	u8 i,m,temp,size2,chr1;
	u8 x0=x,y0=y;
	if(size1==8)size2=6;
	else size2=(size1/8+((size1%8)?1:0))*(size1/2);  //得到字体一个字符对应点阵集所占的字节数
	chr1=chr-' ';  //计算偏移后的值
	for(i=0;i<size2;i++)
	{
		if(size1==8)
			  {temp=asc2_0806[chr1][i];} //调用0806字体
		else if(size1==12)
        {temp=asc2_1206[chr1][i];} //调用1206字体
		else if(size1==16)
        {temp=asc2_1608[chr1][i];} //调用1608字体
		else if(size1==24)
        {temp=asc2_2412[chr1][i];} //调用2412字体
		else return;
		for(m=0;m<8;m++)
		{
			if(temp&0x01)OLED_DrawPoint(x,y,mode);
			else OLED_DrawPoint(x,y,!mode);
			temp>>=1;
			y++;
		}
		x++;
		if((size1!=8)&&((x-x0)==size1/2))
		{x=x0;y0=y0+8;}
		y=y0;
  }
}


//显示字符串
//x,y:起点坐标  
//size1:字体大小 
//*chr:字符串起始地址 
//mode:0,反色显示;1,正常显示
void OLED_ShowString(u8 x,u8 y,u8 *chr,u8 size1,u8 mode)
{
	while((*chr>=' ')&&(*chr<='~'))//判断是不是非法字符!
	{
		OLED_ShowChar(x,y,*chr,size1,mode);
		if(size1==8)x+=6;
		else x+=size1/2;
		chr++;
  }
}

//显示数字
//x,y :起点坐标
//num :要显示的数字
//len :数字的位数
//size:字体大小
//mode:0,反色显示;1,正常显示
void OLED_ShowNum(u8 x,u8 y,u32 num,u8 len,u8 size1,u8 mode)
{
	u8 t,temp,m=0;
	if(size1==8)m=2;
	for(t=0;t<len;t++)
	{
		temp=(num/oled_pow(10,len-t-1))%10;
			if(temp==0)
			{
				OLED_ShowChar(x+(size1/2+m)*t,y,'0',size1,mode);
      }
			else 
			{
			  OLED_ShowChar(x+(size1/2+m)*t,y,temp+'0',size1,mode);
			}
  }
}


//x,y :起点坐标
//num :要显示的小数字
//z_len :整数数字的位数
//f_len :小数数字的位数
//size:字体大小
//mode:0,反色显示;1,正常显示
//z_len为整数显示位数，f_len为小数显示位数，size1为字体大小
void OLED_Showdecimal(u8 x,u8 y,float num,u8 z_len,u8 f_len,u8 size1,u8 mode)
{         	
	u8 t,temp;
	u8 enshow=0;
	int z_temp,f_temp;      
	z_temp=(int)num;
	//整数部分
	for(t=0;t<z_len;t++)
	{
		temp=(z_temp/oled_pow(10,z_len-t-1))%10;
		if(enshow==0 && t<(z_len-1))
		{
			if(temp==0)
			{
				OLED_ShowChar(x+(size1/2)*t,y,' ',size1,mode);
				continue;
			}
			else
			  enshow=1;
		}
		OLED_ShowChar(x+(size1/2)*t,y,temp+'0',size1,mode); 
	}
	//小数点
	OLED_ShowChar(x+(size1/2)*(z_len),y,'.',size1,mode); 
	
	f_temp=(int)((num-z_temp)*(oled_pow(10,f_len)));
  //小数部分
	for(t=0;t<f_len;t++)
	{
		temp=(f_temp/oled_pow(10,f_len-t-1))%10;
		OLED_ShowChar(x+1+(size1/2)*(t+z_len)+5,y,temp+'0',size1,mode); 
	}
}




//显示汉字
//x,y:起点坐标
//num:汉字对应的序号
//mode:0,反色显示;1,正常显示
void OLED_ShowChinese(u8 x,u8 y,u8 num,u8 size1,u8 mode)
{
	u8 m,temp;
	u8 x0=x,y0=y;
	u16 i,size3=(size1/8+((size1%8)?1:0))*size1;  //得到字体一个字符对应点阵集所占的字节数
	for(i=0;i<size3;i++)
	{
		if(size1==16)
				{temp=Hzk1[num][i];}//调用16*16字体
		else if(size1==24)
				{temp=Hzk2[num][i];}//调用24*24字体
		else if(size1==32)       
				{temp=Hzk3[num][i];}//调用32*32字体
		else if(size1==64)
				{temp=Hzk4[num][i];}//调用64*64字体
		else return;
		for(m=0;m<8;m++)
		{
			if(temp&0x01)OLED_DrawPoint(x,y,mode);
			else OLED_DrawPoint(x,y,!mode);
			temp>>=1;
			y++;
		}
		x++;
		if((x-x0)==size1)
		{x=x0;y0=y0+8;}
		y=y0;
	}
}
//num 显示汉字的个数
//space 每一遍显示的间隔
//mode:0,反色显示;1,正常显示
void OLED_ScrollDisplay(u8 num,u8 space,u8 mode)
{
	u8 i,n,t=0,m=0,r;
	while(1)
	{
		if(m==0)
		{
	    OLED_ShowChinese(128,24,t,16,mode); //写入一个汉字保存在OLED_GRAM[][]数组中
			t++;
		}
		if(t==num)
			{
				for(r=0;r<16*space;r++)      //显示间隔
				 {
					for(i=1;i<144;i++)
						{
							for(n=0;n<8;n++)
							{
								OLED_GRAM[i-1][n]=OLED_GRAM[i][n];
							}
						}
           OLED_Refresh_Gram();
				 }
        t=0;
      }
		m++;
		if(m==16){m=0;}
		for(i=1;i<144;i++)   //实现左移
		{
			for(n=0;n<8;n++)
			{
				OLED_GRAM[i-1][n]=OLED_GRAM[i][n];
			}
		}
		OLED_Refresh_Gram();
	}
}
//x,y：起点坐标
//sizex,sizey,图片长宽
//BMP[]：要写入的图片数组
//mode:0,反色显示;1,正常显示
void OLED_ShowPicture(u8 x,u8 y,u8 sizex,u8 sizey,u8 BMP[],u8 mode)
{
	u16 j=0;
	u8 i,n,temp,m;
	u8 x0=x,y0=y;
	sizey=sizey/8+((sizey%8)?1:0);
	for(n=0;n<sizey;n++)
	{
		 for(i=0;i<sizex;i++)
		 {
				temp=BMP[j];
				j++;
				for(m=0;m<8;m++)
				{
					if(temp&0x01)OLED_DrawPoint(x,y,mode);
					else OLED_DrawPoint(x,y,!mode);
					temp>>=1;
					y++;
				}
				x++;
				if((x-x0)==sizex)
				{
					x=x0;
					y0=y0+8;
				}
				y=y0;
     }
	 }
}

void OLED_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_OUT;
    GPIO_InitStructure.GPIO_OType = GPIO_OType_OD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_PuPd = GPIO_PuPd_UP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    OLED_SCLK_Set();
    OLED_SDIN_Set();
    delay_ms(100);
    OLED_I2C_BusRecovery();

    /* SH1106 128x64, internal DC/DC, I2C address 0x3C. */
    OLED_WR_Byte(0xAE, OLED_CMD);
    OLED_WR_Byte(0xD5, OLED_CMD);
    OLED_WR_Byte(0x80, OLED_CMD);
    OLED_WR_Byte(0xA8, OLED_CMD);
    OLED_WR_Byte(0x3F, OLED_CMD);
    OLED_WR_Byte(0xD3, OLED_CMD);
    OLED_WR_Byte(0x00, OLED_CMD);
    OLED_WR_Byte(0x40, OLED_CMD);
    OLED_WR_Byte(0xAD, OLED_CMD);
    OLED_WR_Byte(0x8B, OLED_CMD);
    OLED_WR_Byte(0xA1, OLED_CMD);
    OLED_WR_Byte(0xC0, OLED_CMD);
    OLED_WR_Byte(0xDA, OLED_CMD);
    OLED_WR_Byte(0x12, OLED_CMD);
    OLED_WR_Byte(0x81, OLED_CMD);
    OLED_WR_Byte(0x80, OLED_CMD);
    OLED_WR_Byte(0xD9, OLED_CMD);
    OLED_WR_Byte(0x1F, OLED_CMD);
    OLED_WR_Byte(0xDB, OLED_CMD);
    OLED_WR_Byte(0x40, OLED_CMD);
    OLED_WR_Byte(0xA4, OLED_CMD);
    OLED_WR_Byte(0xA6, OLED_CMD);

    OLED_Clear();
    OLED_WR_Byte(0xAF, OLED_CMD);
    delay_ms(20);
}
void OLED_Init_KEY(float OLED1,float OLED2,float OLED3,float OLED4,float OLED5,float OLED6,float OLED7,float OLED8)
{ 		
	
		OLED_Showdecimal(12,1,OLED1,2,3,16,1);
		OLED_Showdecimal(12,17,OLED2,2,3,16,1);
		OLED_Showdecimal(12,33,OLED3,2,3,16,1);
		OLED_Showdecimal(12,49,OLED4,2,3,16,1);
		OLED_Showdecimal(76,1,OLED5,2,3,16,1);
		OLED_Showdecimal(76,17,OLED6,2,3,16,1);
		OLED_Showdecimal(76,33,OLED7,2,3,16,1);
		OLED_ShowNumber(92,49,OLED8,1,16);

		OLED_Refresh_Gram();
	

	}

void OLED_Clear_Part(void)
{
	
	u8 i,n;  
	for(i=0;i<8;i++)
	for(n=17;n<64;n++)OLED_GRAM[n][i]=0X00;  
	OLED_Refresh_Gram();//更新显示
	
	for(i=0;i<8;i++)
	for(n=81;n<128;n++)OLED_GRAM[n][i]=0X00;  
	OLED_Refresh_Gram();//更新显示
}  





