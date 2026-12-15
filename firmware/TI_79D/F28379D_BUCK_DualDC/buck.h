#ifndef BUCK_H
#define BUCK_H

#include <stdbool.h>
#include <stdint.h>

#define BUCK_SAMPLE_HZ 10000UL
#define BUCK_DUTY_MIN_PERMILLE 50U

#if defined(BUCK_PWM_ONLY)
#if defined(BUCK_VOLTAGE_LOOP) || defined(BUCK_60V_BENCH)
#error "BUCK_PWM_ONLY must not be combined with a power profile."
#endif
#define BUCK_DUTY_MAX_PERMILLE 800U
#define BUCK_FRAME_TAG "BUCKPWM1"
#elif defined(BUCK_VOLTAGE_LOOP)
#if !defined(BUCK_60V_BENCH)
#error "Select BUCK_60V_BENCH with BUCK_VOLTAGE_LOOP."
#endif
#define BUCK_DUTY_MAX_PERMILLE 800U
#define BUCK_FRAME_TAG "BUCKCL5"
#elif defined(BUCK_60V_BENCH)
#define BUCK_DUTY_MAX_PERMILLE 550U
#define BUCK_FRAME_TAG "BUCKHV1"
#else
#define BUCK_DUTY_MAX_PERMILLE 800U
#define BUCK_FRAME_TAG "BUCKDC1"
#endif

#if defined(BUCK_VOLTAGE_LOOP)
#define BUCK_START_COMMAND 'V'
#define BUCK_UPDATE_COMMAND 'T'
#define BUCK_OPEN_START_COMMAND 'A'
#define BUCK_OPEN_UPDATE_COMMAND 'D'
#define BUCK_REQUEST_MIN 50U   /* 5.0 V in decivolts */
#define BUCK_REQUEST_MAX 450U  /* 45.0 V in decivolts */
#else
#if defined(BUCK_PWM_ONLY)
/* Do not allow a scope command to start a power build, or vice versa. */
#define BUCK_START_COMMAND 'P'
#define BUCK_UPDATE_COMMAND 'U'
#else
#define BUCK_START_COMMAND 'A'
#define BUCK_UPDATE_COMMAND 'D'
#endif
#define BUCK_REQUEST_MIN BUCK_DUTY_MIN_PERMILLE
#define BUCK_REQUEST_MAX BUCK_DUTY_MAX_PERMILLE
#endif

typedef struct
{
    bool running;
    uint16_t target_permille;
    uint16_t applied_permille;
    uint16_t faults;
#if defined(BUCK_VOLTAGE_LOOP)
    bool closed_loop;
    uint16_t target_decivolts;
    uint16_t reference_mv;
#endif
} BuckStatus;

void Buck_init(void);
#if defined(BUCK_PWM_ONLY)
void Buck_tick(void);
#else
void Buck_tick(bool valid, uint16_t vin_code, uint16_t vout_code, uint16_t iout_code);
#endif
void Buck_setWindowReady(bool complete);

/* Foreground callers mask the sample interrupt while changing/reading state. */
void Buck_command(char command, uint16_t request);
void Buck_serialError(void);
BuckStatus Buck_status(void);

#endif /* BUCK_H */
