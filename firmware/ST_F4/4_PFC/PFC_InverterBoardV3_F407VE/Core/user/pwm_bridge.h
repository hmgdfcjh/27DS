#ifndef __PWM_BRIDGE_H__
#define __PWM_BRIDGE_H__

#include "tim.h"

/* PFC B-bridge: TIM8 bipolar PWM on CH1/CH2 and complementary outputs. */

#define PWM_AMP                 2100U   /* ARR/2, Control Amp */

/* ---- TIM8: 单相 PFC (Control BEnablePWM / BPWMA/B) ---- */
#define PFC_PWM_ENABLE() \
    do { \
        TIM8->CCER |= (TIM_CCER_CC1E | TIM_CCER_CC1NE | TIM_CCER_CC2E | TIM_CCER_CC2NE); \
        __HAL_TIM_MOE_ENABLE(&htim8); \
    } while (0)

#define PFC_PWM_DISABLE() \
    do { \
        TIM8->CCER &= (uint16_t)~(TIM_CCER_CC1E | TIM_CCER_CC1NE | \
                                  TIM_CCER_CC2E | TIM_CCER_CC2NE); \
        __HAL_TIM_MOE_DISABLE_UNCONDITIONALLY(&htim8); \
    } while (0)

#define PFC_PWMA(Duty)          (TIM8->CCR1 = (Duty))
#define PFC_PWMB(Duty)          (TIM8->CCR2 = (Duty))

#endif /* __PWM_BRIDGE_H__ */
