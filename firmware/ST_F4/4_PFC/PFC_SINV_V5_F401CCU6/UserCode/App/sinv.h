#ifndef __INV_H__
#define __INV_H__


#include "stm32f4xx.h"


// 控制周期
#define CONTROL_PEROID      (0.00008f)
// 直流输入额定值
#define VDC_RATED           (30.0f)
// AC电压的额定频率
#define PLL_FREQ_RATED      (50.0f)
// PLL输出的最大频率偏移
#define PLL_MAX_BIAS_FREQ   (60.0f)
// PLL输出频率嵌位
#define PLL_MAX_FREQ        (105.0f)
#define PLL_MIN_FREQ        (15.0f)

// PI控制器参数结构体
typedef struct {
    float kp;            // kp
    float ki;            // ki
    float error;         // 误差值
    float preError;      // 上一拍误差值
    float output;        // PI输出值
    float preOutput;     // PI上一拍输出值
} PIControllerDef;

// PR控制器参数结构体
typedef struct {
    float kp;        // kp
    float kr;        // kr
    float error;     // 误差值
    float ts;        // 采样周期
    float squareOfw0; // w0的平方
    float delay1;    // 寄存器1
    float delay2;    // 寄存器2
    float krOutput;  // 谐振单元输出
    float output;    // PR输出
} PRControllerDef;

// PR控制器参数结构体
typedef struct {
    float kr;        // kr
    float error;     // 误差值
    float ts;        // 采样周期
    float squreOfw0; // w0的平方
    float delay1;    // 寄存器1
    float delay2;    // 寄存器2
    float krOutput;  // 谐振单元输出
} HarmonryPRControllerDef;

// 单相锁相环鉴相器结构体
typedef struct {
    float paramInput;
    float paramFeedback;
    float paramIntegrate;
    float paramForward;
    float paramOutput;
} SinglePhaseDetectDef;

typedef struct {
    // 单相鉴相器
    SinglePhaseDetectDef phaseDecet;
    // PLL环路计算相关变量
    PIControllerDef pllLoop;      // PLL锁相的PI控制器
    float freq;                   // PLL输出的AC电压频率
    float theta;                  // PLL输出的AC电压相位
    float sinTheta;
    float cosTheta;
} PllLoopConfig;

// Sinv环路计算参数结构体
typedef struct {
    float vdcRef;
    float iacRef;                 // AC总的电流指令
    float frequency;              // AC输出电压的频率
    float dutyCycle;              // A相占空比
    uint32_t compareCnt;          // A相占空比折算后的HRTIMER比较值

    PIControllerDef dcVoltLoop;   // DC电压环PI控制器
    PRControllerDef acCurrLoop;   // AC电流环PR控制器

    HarmonryPRControllerDef acHarm3CurrLoop;
    HarmonryPRControllerDef acHarm5CurrLoop;
    HarmonryPRControllerDef acHarm7CurrLoop;

    uint16_t sinvFaultFlag;       // 电源错误标志位
    uint16_t sinvStatusFlag;      // 电源状态标志位
} SinvLoopConfig;


extern PllLoopConfig g_pllLoop;
extern SinvLoopConfig g_sinvLoop;

void SinvPwmOn(void);
void SinvPwmOff(void);
void PllLoopParamInit(void);
void PllLoopClear(void);
void SinvLoopClear(void);
void SinvLoopParamInit(void);
void PllThetaGenreation(void);
void PhaseDetectCalcu(SinglePhaseDetectDef * phaseDetectParam);
void PRController(PRControllerDef * controllerOfPR);
void HarmonyPRController(HarmonryPRControllerDef * controllerOfPR);
void PIController(PIControllerDef *controllerOfPI, float outputMax, float outputMin);
void PllLoopControl(void);
void SinvVoltLoop(void);
void SinvCurrLoop(void);
void OutputOfSinvPwm(void);

#endif
