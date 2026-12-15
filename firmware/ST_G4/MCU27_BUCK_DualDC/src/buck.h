#ifndef BUCK_H
#define BUCK_H

#include <stdbool.h>
#include <stdint.h>

#define BUCK_SAMPLE_HZ          10000UL
#define BUCK_DUTY_MIN_PERMILLE  50U     /* 5.0%  */
#define BUCK_DUTY_MAX_PERMILLE  800U    /* 80.0% */
#define BUCK_VTARGET_MIN_DV     50U     /* 5.0 V */
#define BUCK_VTARGET_MAX_DV     450U    /* 45.0 V */
#define BUCK_VIN_MIN_V          5.0f
#define BUCK_VIN_MAX_V          63.0f
#define BUCK_VOUT_MAX_V         48.0f
#define BUCK_FRAME_TAG          "BUCKCL5"

/* Current channels are not wired on ADC4/ADC8 (2-channel voltage-only bench). */
#define BUCK_HAS_CURRENT_SENSE  0

#define FAULT_ADC               (1U << 0)
#define FAULT_VIN               (1U << 1)
#define FAULT_VOUT              (1U << 2)
#define FAULT_IOUT              (1U << 3)
#define FAULT_LINK              (1U << 4)
#define FAULT_SERIAL            (1U << 5)
#define FAULT_HEADROOM          (1U << 6)
#define FAULT_TRACKING          (1U << 7)
#define FAULT_IOUT_PEAK         (1U << 8)
#define FAULT_DUTY_LIMIT        (1U << 9)

typedef struct {
    bool     running;
    bool     closed_loop;
    bool     local_control;
    uint16_t target_permille;
    uint16_t applied_permille;
    uint16_t faults;
    uint16_t target_decivolts;
    uint16_t reference_mv;
} BuckStatus;

void Buck_init(void);
void Buck_tick(bool valid, uint16_t vin_code, uint16_t vout_code);
void Buck_setWindowReady(bool complete);

/* Must be called with interrupts masked (irq_disable/irq_enable). */
void Buck_command(char command, uint16_t request);
bool Buck_startLocal(bool closed_loop, uint16_t request);
bool Buck_updateLocal(uint16_t request);
void Buck_stop(void);
void Buck_resetFaults(void);
void Buck_serialError(void);

BuckStatus Buck_status(void);
const char *Buck_faultShortName(uint16_t faults);

#endif /* BUCK_H */
