#include "adc_convert.h"
#include "adc_calib.h"

extern volatile uint16_t adc_value[];

typedef struct {
    float raw;
    float voltage;
} VdcCalibrationPoint;

/*
 * Local regressions around each 5 V setpoint reduce ADC noise in the knot
 * positions.  Keep the table strictly increasing in both columns.
 */
static const VdcCalibrationPoint s_vdc_calibration[] = {
    {  30.6794f,  0.0f},
    { 221.4657f,  5.0f},
    { 415.4933f, 10.0f},
    { 608.4887f, 15.0f},
    { 804.9212f, 20.0f},
    {1001.6861f, 25.0f},
    {1196.2898f, 30.0f},
    {1395.7915f, 35.0f},
    {1587.2858f, 40.0f},
    {1780.9139f, 45.0f},
    {1966.8096f, 50.0f},
    {2148.8501f, 55.0f},
    {2316.0529f, 60.0f},
    {2498.4000f, 65.1363585f},
    {2638.6333f, 70.0623836f},
    {2760.9333f, 75.0233663f},
    {2873.6333f, 80.0390532f},
};

#define VDC_CALIBRATION_POINT_COUNT \
    ((uint32_t)(sizeof(s_vdc_calibration) / sizeof(s_vdc_calibration[0])))

static float adc_raw_to_phy(uint16_t raw, float offset, float gain, uint8_t dma_idx)
{
    float vin = (float)raw * 3.3f / 4095.0f;
    return (vin - offset - AdcCalib_GetBiasVin(dma_idx)) * gain;
}

float read_adc_pfc_iac(void)
{
    return adc_raw_to_phy(adc_value[ADC_PFC_IAC_DMA_IDX],
                          ADC_PFC_IAC_OFFSET_V, ADC_PFC_IAC_GAIN, ADC_PFC_IAC_DMA_IDX);
}

float read_adc_pfc_vac(void)
{
    return adc_raw_to_phy(adc_value[ADC_PFC_VAC_DMA_IDX],
                          ADC_PFC_VAC_OFFSET_V, ADC_PFC_VAC_GAIN, ADC_PFC_VAC_DMA_IDX);
}

float read_adc_pfc_vdc(void)
{
    float raw = (float)adc_value[ADC_PFC_VDC_DMA_IDX];
    uint32_t upper = 1U;
    float raw0;
    float raw1;
    float voltage0;
    float voltage1;
    float value;

    while ((upper < (VDC_CALIBRATION_POINT_COUNT - 1U)) &&
           (raw > s_vdc_calibration[upper].raw)) {
        upper++;
    }

    raw0 = s_vdc_calibration[upper - 1U].raw;
    raw1 = s_vdc_calibration[upper].raw;
    voltage0 = s_vdc_calibration[upper - 1U].voltage;
    voltage1 = s_vdc_calibration[upper].voltage;
    value = voltage0 + (raw - raw0) * (voltage1 - voltage0) / (raw1 - raw0);

    return (value > 0.0f) ? value : 0.0f;
}

float read_adc_pfc_idc(void)
{
    return adc_raw_to_phy(adc_value[ADC_PFC_IDC_DMA_IDX],
                          ADC_PFC_IDC_OFFSET_V, ADC_PFC_IDC_GAIN,
                          ADC_PFC_IDC_DMA_IDX);
}
