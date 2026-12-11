#ifndef BUCK_H
#define BUCK_H

#include <stdbool.h>
#include <stdint.h>

#define BUCK_SAMPLE_HZ 10000UL
#define BUCK_DUTY_MIN_PERMILLE 50U

#if defined(BUCK_60V_BENCH)
#define BUCK_DUTY_MAX_PERMILLE 550U
#define BUCK_FRAME_TAG "BUCKHV1"
#else
#define BUCK_DUTY_MAX_PERMILLE 800U
#define BUCK_FRAME_TAG "BUCKDC1"
#endif

typedef struct
{
    bool running;
    uint16_t target_permille;
    uint16_t applied_permille;
    uint16_t faults;
} BuckStatus;

void Buck_init(void);
void Buck_tick(bool valid, uint16_t vin_code, uint16_t vout_code, uint16_t iout_code);
void Buck_setWindowReady(bool complete);

/* Foreground callers mask the sample interrupt while changing/reading state. */
void Buck_command(char command, uint16_t duty);
void Buck_serialError(void);
BuckStatus Buck_status(void);

#endif /* BUCK_H */
