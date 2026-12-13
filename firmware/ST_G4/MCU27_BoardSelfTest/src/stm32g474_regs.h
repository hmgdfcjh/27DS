#ifndef STM32G474_REGS_H
#define STM32G474_REGS_H

#include <stdint.h>

#define __IO volatile

/* Core peripherals */
typedef struct {
    __IO uint32_t CTRL;
    __IO uint32_t LOAD;
    __IO uint32_t VAL;
    __IO uint32_t CALIB;
} SysTick_Type;

#define SYSTICK_BASE        0xE000E010UL
#define SysTick             ((SysTick_Type *)SYSTICK_BASE)

#define DBGMCU_IDCODE       (*(__IO uint32_t *)0xE0042000UL)
#define PKG_DATA_REG        (*(__IO uint32_t *)0x1FFF7500UL)
#define UID_BASE_ADDR       0x1FFF7590UL
#define TS_CAL1_ADDR        ((const uint16_t *)0x1FFF75A8UL)
#define VREFINT_CAL_ADDR    ((const uint16_t *)0x1FFF75AAUL)
#define TS_CAL2_ADDR        ((const uint16_t *)0x1FFF75CAUL)
#define FLASH_SIZE_ADDR     ((const uint16_t *)0x1FFF75E0UL)

/* FLASH */
typedef struct {
    __IO uint32_t ACR;
    __IO uint32_t PDKEYR;
    __IO uint32_t KEYR;
    __IO uint32_t OPTKEYR;
    __IO uint32_t SR;
    __IO uint32_t CR;
    __IO uint32_t ECCR;
    __IO uint32_t RESERVED0;
    __IO uint32_t OPTR;
} FLASH_TypeDef;

#define FLASH_BASE          0x40022000UL
#define FLASH               ((FLASH_TypeDef *)FLASH_BASE)

/* PWR */
typedef struct {
    __IO uint32_t CR1;      /* 0x00 */
    __IO uint32_t CR2;      /* 0x04 */
    __IO uint32_t CR3;      /* 0x08 */
    __IO uint32_t CR4;      /* 0x0C */
    __IO uint32_t SR1;      /* 0x10 */
    __IO uint32_t SR2;      /* 0x14 */
    __IO uint32_t SCR;      /* 0x18 */
    __IO uint32_t RESERVED[25];
    __IO uint32_t CR5;      /* 0x80 */
} PWR_TypeDef;

#define PWR_BASE            0x40007000UL
#define PWR                 ((PWR_TypeDef *)PWR_BASE)

/* RCC */
typedef struct {
    __IO uint32_t CR;           /* 0x00 */
    __IO uint32_t ICSCR;        /* 0x04 */
    __IO uint32_t CFGR;         /* 0x08 */
    __IO uint32_t PLLCFGR;      /* 0x0C */
    __IO uint32_t RESERVED0[2]; /* 0x10, 0x14 */
    __IO uint32_t CIER;         /* 0x18 */
    __IO uint32_t CIFR;         /* 0x1C */
    __IO uint32_t CICR;         /* 0x20 */
    __IO uint32_t RESERVED1;    /* 0x24 */
    __IO uint32_t AHB1RSTR;     /* 0x28 */
    __IO uint32_t AHB2RSTR;     /* 0x2C */
    __IO uint32_t AHB3RSTR;     /* 0x30 */
    __IO uint32_t RESERVED2;    /* 0x34 */
    __IO uint32_t APB1RSTR1;    /* 0x38 */
    __IO uint32_t APB1RSTR2;    /* 0x3C */
    __IO uint32_t APB2RSTR;     /* 0x40 */
    __IO uint32_t RESERVED3;    /* 0x44 */
    __IO uint32_t AHB1ENR;      /* 0x48 */
    __IO uint32_t AHB2ENR;      /* 0x4C */
    __IO uint32_t AHB3ENR;      /* 0x50 */
    __IO uint32_t RESERVED4;    /* 0x54 */
    __IO uint32_t APB1ENR1;     /* 0x58 */
    __IO uint32_t APB1ENR2;     /* 0x5C */
    __IO uint32_t APB2ENR;      /* 0x60 */
    __IO uint32_t RESERVED5[9]; /* 0x64..0x84 */
    __IO uint32_t CCIPR;        /* 0x88 */
    __IO uint32_t RESERVED6;    /* 0x8C */
    __IO uint32_t BDCR;         /* 0x90 */
    __IO uint32_t CSR;          /* 0x94 */
} RCC_TypeDef;

#define RCC_BASE            0x40021000UL
#define RCC                 ((RCC_TypeDef *)RCC_BASE)

/* VREFBUF */
typedef struct {
    __IO uint32_t CSR;
    __IO uint32_t CCR;
} VREFBUF_TypeDef;

#define VREFBUF_BASE        0x40010030UL
#define VREFBUF             ((VREFBUF_TypeDef *)VREFBUF_BASE)

/* GPIO */
typedef struct {
    __IO uint32_t MODER;
    __IO uint32_t OTYPER;
    __IO uint32_t OSPEEDR;
    __IO uint32_t PUPDR;
    __IO uint32_t IDR;
    __IO uint32_t ODR;
    __IO uint32_t BSRR;
    __IO uint32_t LCKR;
    __IO uint32_t AFR[2];
    __IO uint32_t BRR;
} GPIO_TypeDef;

#define GPIOA               ((GPIO_TypeDef *)0x48000000UL)
#define GPIOB               ((GPIO_TypeDef *)0x48000400UL)
#define GPIOC               ((GPIO_TypeDef *)0x48000800UL)
#define GPIOD               ((GPIO_TypeDef *)0x48000C00UL)
#define GPIOE               ((GPIO_TypeDef *)0x48001000UL)
#define GPIOF               ((GPIO_TypeDef *)0x48001400UL)
#define GPIOG               ((GPIO_TypeDef *)0x48001800UL)

/* LPUART1 */
typedef struct {
    __IO uint32_t CR1;      /* 0x00 */
    __IO uint32_t CR2;      /* 0x04 */
    __IO uint32_t CR3;      /* 0x08 */
    __IO uint32_t BRR;      /* 0x0C */
    __IO uint32_t RESERVED0[2];
    __IO uint32_t RQR;      /* 0x18 */
    __IO uint32_t ISR;      /* 0x1C */
    __IO uint32_t ICR;      /* 0x20 */
    __IO uint32_t RDR;      /* 0x24 */
    __IO uint32_t TDR;      /* 0x28 */
    __IO uint32_t PRESC;    /* 0x2C */
} LPUART_TypeDef;

#define LPUART1             ((LPUART_TypeDef *)0x40008000UL)

/* SPI1 */
typedef struct {
    __IO uint32_t CR1;      /* 0x00 */
    __IO uint32_t CR2;      /* 0x04 */
    __IO uint32_t SR;       /* 0x08 */
    __IO uint32_t DR;       /* 0x0C */
    __IO uint32_t CRCPR;    /* 0x10 */
    __IO uint32_t RXCRCR;   /* 0x14 */
    __IO uint32_t TXCRCR;   /* 0x18 */
} SPI_TypeDef;

#define SPI1_BASE           0x40013000UL
#define SPI1                ((SPI_TypeDef *)SPI1_BASE)
#define SPI1_DR8            (*(__IO uint8_t *)(SPI1_BASE + 0x0CUL))

/* I2C1 */
typedef struct {
    __IO uint32_t CR1;      /* 0x00 */
    __IO uint32_t CR2;      /* 0x04 */
    __IO uint32_t OAR1;     /* 0x08 */
    __IO uint32_t OAR2;     /* 0x0C */
    __IO uint32_t TIMINGR;  /* 0x10 */
    __IO uint32_t TIMEOUTR; /* 0x14 */
    __IO uint32_t ISR;      /* 0x18 */
    __IO uint32_t ICR;      /* 0x1C */
    __IO uint32_t PECR;     /* 0x20 */
    __IO uint32_t RXDR;     /* 0x24 */
    __IO uint32_t TXDR;     /* 0x28 */
} I2C_TypeDef;

#define I2C1                ((I2C_TypeDef *)0x40005400UL)

/* ADC1 & ADC12 Common */
typedef struct {
    __IO uint32_t ISR;      /* 0x00 */
    __IO uint32_t IER;      /* 0x04 */
    __IO uint32_t CR;       /* 0x08 */
    __IO uint32_t CFGR;     /* 0x0C */
    __IO uint32_t CFGR2;    /* 0x10 */
    __IO uint32_t SMPR1;    /* 0x14 */
    __IO uint32_t SMPR2;    /* 0x18 */
    __IO uint32_t RESERVED0;/* 0x1C */
    __IO uint32_t TR1;      /* 0x20 */
    __IO uint32_t TR2;      /* 0x24 */
    __IO uint32_t TR3;      /* 0x28 */
    __IO uint32_t RESERVED1;/* 0x2C */
    __IO uint32_t SQR1;     /* 0x30 */
    __IO uint32_t SQR2;     /* 0x34 */
    __IO uint32_t SQR3;     /* 0x38 */
    __IO uint32_t SQR4;     /* 0x3C */
    __IO uint32_t DR;       /* 0x40 */
} ADC_TypeDef;

typedef struct {
    __IO uint32_t CSR;      /* 0x00 */
    __IO uint32_t RESERVED; /* 0x04 */
    __IO uint32_t CCR;      /* 0x08 */
    __IO uint32_t CDR;      /* 0x0C */
} ADC_Common_TypeDef;

#define ADC1                ((ADC_TypeDef *)0x50000000UL)
#define ADC12_COMMON        ((ADC_Common_TypeDef *)0x50000300UL)

/* TIM4 (Encoder) */
typedef struct {
    __IO uint32_t CR1;      /* 0x00 */
    __IO uint32_t CR2;      /* 0x04 */
    __IO uint32_t SMCR;     /* 0x08 */
    __IO uint32_t DIER;     /* 0x0C */
    __IO uint32_t SR;       /* 0x10 */
    __IO uint32_t EGR;      /* 0x14 */
    __IO uint32_t CCMR1;    /* 0x18 */
    __IO uint32_t CCMR2;    /* 0x1C */
    __IO uint32_t CCER;     /* 0x20 */
    __IO uint32_t CNT;      /* 0x24 */
    __IO uint32_t PSC;      /* 0x28 */
    __IO uint32_t ARR;      /* 0x2C */
} TIM_TypeDef;

#define TIM4                ((TIM_TypeDef *)0x40000800UL)

#endif /* STM32G474_REGS_H */
