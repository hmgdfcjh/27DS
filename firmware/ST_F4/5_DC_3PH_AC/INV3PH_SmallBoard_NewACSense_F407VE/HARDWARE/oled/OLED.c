#include "sys.h"                  // Device header
#include "OLED_Font.h"
#include "delay.h"
#include "OLED.h"
/*寮曡剼閰嶇疆*/
#define OLED_W_SCL(x)		GPIO_WriteBit(GPIOB, GPIO_Pin_3, (BitAction)(x))
#define OLED_W_SDA(x)		GPIO_WriteBit(GPIOB, GPIO_Pin_5, (BitAction)(x))
#define OLED_R_SDA()		GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_5)
#define OLED_I2C_ADDRESS	0x78U

void OLED_I2C_Stop(void);

/* Initialize the software I2C pins used by the OLED. */
void OLED_I2C_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;
	uint8_t i;

    RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);

	/* Set the output latch high before enabling open-drain output. */
	GPIO_SetBits(GPIOB, GPIO_Pin_3 | GPIO_Pin_5);
	 	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_OUT;
	GPIO_InitStructure.GPIO_OType = GPIO_OType_OD;
	GPIO_InitStructure.GPIO_PuPd  = GPIO_PuPd_UP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_5;
	 	GPIO_Init(GPIOB, &GPIO_InitStructure);

	OLED_W_SCL(1);
	OLED_W_SDA(1);
	delay_us(10);

	/* Recover an interrupted I2C transaction before sending init commands. */
	for (i = 0U; i < 9U; i++)
	{
		OLED_W_SCL(0);
		delay_us(5);
		OLED_W_SCL(1);
		delay_us(5);
	}
	OLED_I2C_Stop();
}

/**
  * @brief  I2C寮€濮?
  * @param  鏃?
  * @retval 鏃?
  */
void OLED_I2C_Start(void)
{
	OLED_W_SDA(1);
	OLED_W_SCL(1);
	delay_us(1);
	OLED_W_SDA(0);
	OLED_W_SCL(0);
	delay_us(1);
}

/**
  * @brief  I2C鍋滄
  * @param  鏃?
  * @retval 鏃?
  */
void OLED_I2C_Stop(void)
{
	OLED_W_SDA(0);
	delay_us(1);

	OLED_W_SCL(1);
	delay_us(1);
	OLED_W_SDA(1);
	delay_us(1);
}

/**
  * @brief  I2C鍙戦€佷竴涓瓧鑺?
  * @param  Byte 瑕佸彂閫佺殑涓€涓瓧鑺?
  * @retval 鏃?
  */
uint8_t OLED_I2C_SendByte(uint8_t Byte)
{
	uint8_t i;
	uint8_t ack;
	for (i = 0; i < 8; i++)
	{
		OLED_W_SDA(Byte & (0x80 >> i));
		delay_us(1);

		OLED_W_SCL(1);
		delay_us(1);
		OLED_W_SCL(0);
		delay_us(1);
	}
	/* Release SDA so the OLED can drive the ACK bit low. */
	OLED_W_SDA(1);
	delay_us(1);
	OLED_W_SCL(1);
	delay_us(2);
	ack = (OLED_R_SDA() == Bit_RESET) ? 1U : 0U;
	OLED_W_SCL(0);
	delay_us(1);
	return ack;
}

uint8_t OLED_CheckConnection(void)
{
	uint8_t acknowledged;
	OLED_I2C_Start();
	acknowledged = OLED_I2C_SendByte(OLED_I2C_ADDRESS);
	OLED_I2C_Stop();
	return acknowledged;
}

/**
  * @brief  OLED鍐欏懡浠?
  * @param  Command 瑕佸啓鍏ョ殑鍛戒护
  * @retval 鏃?
  */
void OLED_WriteCommand(uint8_t Command)
{
	OLED_I2C_Start();
	OLED_I2C_SendByte(OLED_I2C_ADDRESS);		//浠庢満鍦板潃
	OLED_I2C_SendByte(0x00);		//鍐欏懡浠?
	OLED_I2C_SendByte(Command); 
	OLED_I2C_Stop();
}

/**
  * @brief  OLED鍐欐暟鎹?
  * @param  Data 瑕佸啓鍏ョ殑鏁版嵁
  * @retval 鏃?
  */
void OLED_WriteData(uint8_t Data)
{
	OLED_I2C_Start();
	OLED_I2C_SendByte(OLED_I2C_ADDRESS);		//浠庢満鍦板潃
	OLED_I2C_SendByte(0x40);		//鍐欐暟鎹?
	OLED_I2C_SendByte(Data);
	OLED_I2C_Stop();
}

/**
  * @brief  OLED璁剧疆鍏夋爣浣嶇疆
  * @param  Y 浠ュ乏涓婅涓哄師鐐癸紝鍚戜笅鏂瑰悜鐨勫潗鏍囷紝鑼冨洿锛?~7
  * @param  X 浠ュ乏涓婅涓哄師鐐癸紝鍚戝彸鏂瑰悜鐨勫潗鏍囷紝鑼冨洿锛?~127
  * @retval 鏃?
  */
void OLED_SetCursor(uint8_t Y, uint8_t X)
{
	OLED_WriteCommand(0xB0 | Y);					//璁剧疆Y浣嶇疆
	OLED_WriteCommand(0x10 | ((X & 0xF0) >> 4));	//璁剧疆X浣嶇疆楂?浣?
	OLED_WriteCommand(0x00 | (X & 0x0F));			//璁剧疆X浣嶇疆浣?浣?
}

/**
  * @brief  OLED娓呭睆
  * @param  鏃?
  * @retval 鏃?
  */
void OLED_Clear(void)
{  
	uint8_t i, j;
	for (j = 0; j < 8; j++)
	{
		OLED_SetCursor(j, 0);

		for(i = 0; i < 128; i++)
		{
			OLED_WriteData(0x00);
		}
	}
}

/**
  * @brief  OLED鏄剧ず涓€涓瓧绗?
  * @param  Line 琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 鍒椾綅缃紝鑼冨洿锛?~16
  * @param  Char 瑕佹樉绀虹殑涓€涓瓧绗︼紝鑼冨洿锛欰SCII鍙瀛楃
  * @retval 鏃?
  */
void OLED_ShowChar(uint8_t Column, uint8_t Line, char Char)
{      	
	uint8_t i;
	OLED_SetCursor((Line ) * 2, (Column ) * 8);		//璁剧疆鍏夋爣浣嶇疆鍦ㄤ笂鍗婇儴鍒?
	for (i = 0; i < 8; i++)
	{
		OLED_WriteData(OLED_F8x16[Char - ' '][i]);			//鏄剧ず涓婂崐閮ㄥ垎鍐呭
	}
	OLED_SetCursor((Line ) * 2 + 1, (Column ) * 8);	//璁剧疆鍏夋爣浣嶇疆鍦ㄤ笅鍗婇儴鍒?
	for (i = 0; i < 8; i++)
	{
		OLED_WriteData(OLED_F8x16[Char - ' '][i + 8]);		//鏄剧ず涓嬪崐閮ㄥ垎鍐呭
	}
}

/**
  * @brief  OLED鏄剧ず瀛楃涓?
  * @param  Line 璧峰琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 璧峰鍒椾綅缃紝鑼冨洿锛?~16
  * @param  String 瑕佹樉绀虹殑瀛楃涓诧紝鑼冨洿锛欰SCII鍙瀛楃
  * @retval 鏃?
  */
void OLED_ShowString(uint8_t Column, uint8_t Line, char *String)
{
	uint8_t i;
	for (i = 0; String[i] != '\0'; i++)
	{
		OLED_ShowChar(Column + i, Line, String[i]);
	}
}

/**
  * @brief  OLED娆℃柟鍑芥暟
  * @retval 杩斿洖鍊肩瓑浜嶺鐨刌娆℃柟
  */
uint32_t OLED_Pow(uint32_t X, uint32_t Y)
{
	uint32_t Result = 1;
	while (Y--)
	{
		Result *= X;
	}
	return Result;
}

/**
  * @brief  OLED鏄剧ず鏁板瓧锛堝崄杩涘埗锛屾鏁帮級
  * @param  Line 璧峰琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 璧峰鍒椾綅缃紝鑼冨洿锛?~16
  * @param  Number 瑕佹樉绀虹殑鏁板瓧锛岃寖鍥达細0~4294967295
  * @param  Length 瑕佹樉绀烘暟瀛楃殑闀垮害锛岃寖鍥达細1~10
  * @retval 鏃?
  */
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Column + i, Line, Number / OLED_Pow(10, Length - i - 1) % 10 + '0');
	}
}

/**
  * @brief  OLED鏄剧ず鏁板瓧锛堝崄杩涘埗锛屽甫绗﹀彿鏁帮級
  * @param  Line 璧峰琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 璧峰鍒椾綅缃紝鑼冨洿锛?~16
  * @param  Number 瑕佹樉绀虹殑鏁板瓧锛岃寖鍥达細-2147483648~2147483647
  * @param  Length 瑕佹樉绀烘暟瀛楃殑闀垮害锛岃寖鍥达細1~10
  * @retval 鏃?
  */
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length)
{
	uint8_t i;
	uint32_t Number1;
	if (Number >= 0)
	{
		OLED_ShowChar(Line, Column, '+');
		Number1 = Number;
	}
	else
	{
		OLED_ShowChar(Line, Column, '-');
		Number1 = -Number;
	}
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i + 1, Number1 / OLED_Pow(10, Length - i - 1) % 10 + '0');
	}
}

/**
  * @brief  OLED鏄剧ず鏁板瓧锛堝崄鍏繘鍒讹紝姝ｆ暟锛?
  * @param  Line 璧峰琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 璧峰鍒椾綅缃紝鑼冨洿锛?~16
  * @param  Number 瑕佹樉绀虹殑鏁板瓧锛岃寖鍥达細0~0xFFFFFFFF
  * @param  Length 瑕佹樉绀烘暟瀛楃殑闀垮害锛岃寖鍥达細1~8
  * @retval 鏃?
  */
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i, SingleNumber;
	for (i = 0; i < Length; i++)							
	{
		SingleNumber = Number / OLED_Pow(16, Length - i - 1) % 16;
		if (SingleNumber < 10)
		{
			OLED_ShowChar(Line, Column + i, SingleNumber + '0');
		}
		else
		{
			OLED_ShowChar(Line, Column + i, SingleNumber - 10 + 'A');
		}
	}
}

/**
  * @brief  OLED鏄剧ず娴偣鏁板瓧
  * @param  Line 璧峰琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 璧峰鍒椾綅缃紝鑼冨洿锛?~16
  * @param  Number 瑕佹樉绀虹殑鏁板瓧
  * @param  digit 瑕佹樉绀虹殑灏忔暟浣嶆暟锛岃寖鍥达細1~4
  * @retval 鏃?
  */
void OLED_Float(uint8_t Line, uint8_t Column, double Number, uint8_t digit)
{
	unsigned char   Count=1;
	int   		 	Num_int=0,j=1;
	double 			decimal=0;
	unsigned int 	Num_decimal=0;
	char 		    n[15]={0};
	if(Number < 0)
	{
		Num_int=(int)(-Number);
		decimal=-Number-Num_int;
	}
	else 
	{
		Num_int=(int)(Number);
		decimal=Number-Num_int;
	}

    while(Num_int/10/j!=0)
    {
       j=j*10;Count++;
    }

	Num_decimal=(int)(decimal*10000);

   n[0]=(Num_int/10000)%10;
   n[1]=(Num_int/1000)%10;
   n[2]=(Num_int/100)%10;
   n[3]=(Num_int/10)%10;
   n[4]=(Num_int/1)%10;
//   n[5]='.';
   n[6]=(Num_decimal/1000)%10;
   n[7]=(Num_decimal/100)%10;
   n[8]=(Num_decimal/10)%10;
   n[9]=Num_decimal%10;
//   n[6+digit]='\0';

	for(j=0;j<10;j++) n[j]=n[j]+16+32;

   if(Number<0)
   {
      Count++;
      n[5-Count]='-';
   }
	n[5]='.';
    n[6+digit]='\0';

	OLED_ShowString(Line,Column,&n[5-Count]);

}



/**
  * @brief  OLED鏄剧ず鏁板瓧锛堜簩杩涘埗锛屾鏁帮級
  * @param  Line 璧峰琛屼綅缃紝鑼冨洿锛?~4
  * @param  Column 璧峰鍒椾綅缃紝鑼冨洿锛?~16
  * @param  Number 瑕佹樉绀虹殑鏁板瓧锛岃寖鍥达細0~1111 1111 1111 1111
  * @param  Length 瑕佹樉绀烘暟瀛楃殑闀垮害锛岃寖鍥达細1~16
  * @retval 鏃?
  */
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i, Number / OLED_Pow(2, Length - i - 1) % 2 + '0');
	}
}

/**
  * @brief  OLED鍒濆鍖?
  * @param  鏃?
  * @retval 鏃?
  */
void OLED_Init(void)
{
//	uint32_t i, j;
	
	delay_ms(1000);
	
	OLED_I2C_Init();			//绔彛鍒濆鍖?
	
	OLED_WriteCommand(0xAE);	//鍏抽棴鏄剧ず
	
	OLED_WriteCommand(0xD5);	//璁剧疆鏄剧ず鏃堕挓鍒嗛姣?鎸崱鍣ㄩ鐜?
	OLED_WriteCommand(0x80);
	
	OLED_WriteCommand(0xA8);	//璁剧疆澶氳矾澶嶇敤鐜?
	OLED_WriteCommand(0x3F);
	
	OLED_WriteCommand(0xD3);	//璁剧疆鏄剧ず鍋忕Щ
	OLED_WriteCommand(0x00);
	
	OLED_WriteCommand(0x40);	//璁剧疆鏄剧ず寮€濮嬭
	
	OLED_WriteCommand(0xA1);	//璁剧疆宸﹀彸鏂瑰悜锛?xA1姝ｅ父 0xA0宸﹀彸鍙嶇疆
	
	OLED_WriteCommand(0xC8);	//璁剧疆涓婁笅鏂瑰悜锛?xC8姝ｅ父 0xC0涓婁笅鍙嶇疆

	OLED_WriteCommand(0xDA);	//璁剧疆COM寮曡剼纭欢閰嶇疆
	OLED_WriteCommand(0x12);
	
	OLED_WriteCommand(0x81);	//璁剧疆瀵规瘮搴︽帶鍒?
	OLED_WriteCommand(0xCF);

	OLED_WriteCommand(0xD9);	//璁剧疆棰勫厖鐢靛懆鏈?
	OLED_WriteCommand(0xF1);

	OLED_WriteCommand(0xDB);	//璁剧疆VCOMH鍙栨秷閫夋嫨绾у埆
	OLED_WriteCommand(0x30);

	OLED_WriteCommand(0xA4);	//璁剧疆鏁翠釜鏄剧ず鎵撳紑/鍏抽棴

	OLED_WriteCommand(0xA6);	//璁剧疆姝ｅ父/鍊掕浆鏄剧ず

	OLED_WriteCommand(0x8D);	//璁剧疆鍏呯數娉?
	OLED_WriteCommand(0x14);

	OLED_WriteCommand(0xAF);	//寮€鍚樉绀?
		
	OLED_Clear();				//OLED娓呭睆
}
