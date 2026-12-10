#ifndef __INV_H__
#define __INV_H__

#include "stm32f4xx.h"


// 控制周期
#define CONTROL_PEROID      (0.00008f)
// 直流输入额定值
#define VDC_RATED           (30.0f)

// PI控制器参数结构体
typedef struct {
    float kp;            // kp
    float ki;            // ki
    float error;         // 误差值
    float preError;      // 上一拍误差值
    float output;        // PI输出值
    float preOutput;     // PI上一拍输出值
} PIControllerDef;

// Inv3p环路计算参数结构体
typedef struct {
    float vacRef;
    float vacReal;
    float frequency;              // AC输出电压的频率
    float theta;                  // AC输出电压的相位

    PIControllerDef acVoltLoop;   // AC电压环PI控制器

    float thirdHarmonicInject;    // 三次谐波注入的占空比
    float dutyCycleA;             // A相占空比
    float dutyCycleB;             // B相占空比
    float dutyCycleC;             // C相占空比
    uint32_t compareCntA;         // A相占空比折算后的HRTIMER比较值
    uint32_t compareCntB;         // B相占空比折算后的HRTIMER比较值
    uint32_t compareCntC;         // C相占空比折算后的HRTIMER比较值

    uint16_t inv3pFaultFlag;      // 电源错误标志位
    uint16_t inv3pStatusFlag;     // 电源状态标志位
} Inv3pLoopConfig;


extern Inv3pLoopConfig g_inv3pLoop;

void Inv3pPwmOn(void);
void Inv3pPwmOff(void);
void Inv3pLoopClear(void);
void Inv3pLoopParamInit(void);
void PIController(PIControllerDef *controllerOfPI, float outputMax, float outputMin);
void Inv3pLoopControl(void);
void Inv3pThetaGenreation(void);
void OutputOfInv3pPwm(void);

#endif
