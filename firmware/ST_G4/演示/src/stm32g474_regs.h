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

/* USART3 */
typedef struct {
    __IO uint32_t CR1;      /* 0x00 */
    __IO uint32_t CR2;      /* 0x04 */
    __IO uint32_t CR3;      /* 0x08 */
    __IO uint32_t BRR;      /* 0x0C */
    __IO uint32_t GTPR;     /* 0x10 */
    __IO uint32_t RTOR;     /* 0x14 */
    __IO uint32_t RQR;      /* 0x18 */
    __IO uint32_t ISR;      /* 0x1C */
    __IO uint32_t ICR;      /* 0x20 */
    __IO uint32_t RDR;      /* 0x24 */
    __IO uint32_t TDR;      /* 0x28 */
    __IO uint32_t PRESC;    /* 0x2C */
} USART_TypeDef;

#define USART3              ((USART_TypeDef *)0x40004800UL)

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

/* ADC (verified verbatim against ST stm32g474xx.h) */
typedef struct {
    __IO uint32_t ISR;          /* 0x00 */
    __IO uint32_t IER;          /* 0x04 */
    __IO uint32_t CR;           /* 0x08 */
    __IO uint32_t CFGR;         /* 0x0C */
    __IO uint32_t CFGR2;        /* 0x10 */
    __IO uint32_t SMPR1;        /* 0x14 */
    __IO uint32_t SMPR2;        /* 0x18 */
    uint32_t      RESERVED1;    /* 0x1C */
    __IO uint32_t TR1;          /* 0x20 */
    __IO uint32_t TR2;          /* 0x24 */
    __IO uint32_t TR3;          /* 0x28 */
    uint32_t      RESERVED2;    /* 0x2C */
    __IO uint32_t SQR1;         /* 0x30 */
    __IO uint32_t SQR2;         /* 0x34 */
    __IO uint32_t SQR3;         /* 0x38 */
    __IO uint32_t SQR4;         /* 0x3C */
    __IO uint32_t DR;           /* 0x40 */
    uint32_t      RESERVED3[2]; /* 0x44..0x48 */
    __IO uint32_t JSQR;         /* 0x4C */
    uint32_t      RESERVED5[4]; /* 0x50..0x5C */
    __IO uint32_t OFR1;         /* 0x60 */
    __IO uint32_t OFR2;         /* 0x64 */
    __IO uint32_t OFR3;         /* 0x68 */
    __IO uint32_t OFR4;         /* 0x6C */
    uint32_t      RESERVED6[4]; /* 0x70..0x7C */
    __IO uint32_t JDR1;         /* 0x80 */
    __IO uint32_t JDR2;         /* 0x84 */
    __IO uint32_t JDR3;         /* 0x88 */
    __IO uint32_t JDR4;         /* 0x8C */
    uint32_t      RESERVED7[4]; /* 0x90..0x9C */
    __IO uint32_t AWD2CR;       /* 0xA0 */
    __IO uint32_t AWD3CR;       /* 0xA4 */
    uint32_t      RESERVED8[2]; /* 0xA8..0xAC */
    __IO uint32_t DIFSEL;       /* 0xB0 */
    __IO uint32_t CALFACT;      /* 0xB4 */
    uint32_t      RESERVED10[2];/* 0xB8..0xBC */
    __IO uint32_t GCOMP;        /* 0xC0 */
} ADC_TypeDef;

typedef struct {
    __IO uint32_t CSR;          /* 0x00 */
    uint32_t      RESERVED;     /* 0x04 */
    __IO uint32_t CCR;          /* 0x08 */
    __IO uint32_t CDR;          /* 0x0C */
} ADC_Common_TypeDef;

#define ADC1                ((ADC_TypeDef *)0x50000000UL)
#define ADC12_COMMON        ((ADC_Common_TypeDef *)0x50000300UL)
#define ADC4                ((ADC_TypeDef *)0x50000500UL)
#define ADC345_COMMON       ((ADC_Common_TypeDef *)0x50000700UL)

/* HRTIM1 (verified verbatim against ST stm32g474xx.h) */
typedef struct {
    __IO uint32_t MCR;          /* 0x00 */
    __IO uint32_t MISR;         /* 0x04 */
    __IO uint32_t MICR;         /* 0x08 */
    __IO uint32_t MDIER;        /* 0x0C */
    __IO uint32_t MCNTR;        /* 0x10 */
    __IO uint32_t MPER;         /* 0x14 */
    __IO uint32_t MREP;         /* 0x18 */
    __IO uint32_t MCMP1R;       /* 0x1C */
    uint32_t      RESERVED0;    /* 0x20 */
    __IO uint32_t MCMP2R;       /* 0x24 */
    __IO uint32_t MCMP3R;       /* 0x28 */
    __IO uint32_t MCMP4R;       /* 0x2C */
    uint32_t      RESERVED1[20];/* 0x30..0x7C */
} HRTIM_Master_TypeDef;

typedef struct {
    __IO uint32_t TIMxCR;       /* 0x00 */
    __IO uint32_t TIMxISR;      /* 0x04 */
    __IO uint32_t TIMxICR;      /* 0x08 */
    __IO uint32_t TIMxDIER;     /* 0x0C */
    __IO uint32_t CNTxR;        /* 0x10 */
    __IO uint32_t PERxR;        /* 0x14 */
    __IO uint32_t REPxR;        /* 0x18 */
    __IO uint32_t CMP1xR;       /* 0x1C */
    __IO uint32_t CMP1CxR;      /* 0x20 */
    __IO uint32_t CMP2xR;       /* 0x24 */
    __IO uint32_t CMP3xR;       /* 0x28 */
    __IO uint32_t CMP4xR;       /* 0x2C */
    __IO uint32_t CPT1xR;       /* 0x30 */
    __IO uint32_t CPT2xR;       /* 0x34 */
    __IO uint32_t DTxR;         /* 0x38 */
    __IO uint32_t SETx1R;       /* 0x3C */
    __IO uint32_t RSTx1R;       /* 0x40 */
    __IO uint32_t SETx2R;       /* 0x44 */
    __IO uint32_t RSTx2R;       /* 0x48 */
    __IO uint32_t EEFxR1;       /* 0x4C */
    __IO uint32_t EEFxR2;       /* 0x50 */
    __IO uint32_t RSTxR;        /* 0x54 */
    __IO uint32_t CHPxR;        /* 0x58 */
    __IO uint32_t CPT1xCR;      /* 0x5C */
    __IO uint32_t CPT2xCR;      /* 0x60 */
    __IO uint32_t OUTxR;        /* 0x64 */
    __IO uint32_t FLTxR;        /* 0x68 */
    __IO uint32_t TIMxCR2;      /* 0x6C */
    __IO uint32_t EEFxR3;       /* 0x70 */
} HRTIM_Timerx_TypeDef;

typedef struct {
    __IO uint32_t CR1;          /* 0x00 */
    __IO uint32_t CR2;          /* 0x04 */
    __IO uint32_t ISR;          /* 0x08 */
    __IO uint32_t ICR;          /* 0x0C */
    __IO uint32_t IER;          /* 0x10 */
    __IO uint32_t OENR;         /* 0x14 */
    __IO uint32_t ODISR;        /* 0x18 */
    __IO uint32_t ODSR;         /* 0x1C */
    __IO uint32_t BMCR;         /* 0x20 */
    __IO uint32_t BMTRGR;       /* 0x24 */
    __IO uint32_t BMCMPR;       /* 0x28 */
    __IO uint32_t BMPER;        /* 0x2C */
    __IO uint32_t EECR1;        /* 0x30 */
    __IO uint32_t EECR2;        /* 0x34 */
    __IO uint32_t EECR3;        /* 0x38 */
    __IO uint32_t ADC1R;        /* 0x3C */
    __IO uint32_t ADC2R;        /* 0x40 */
    __IO uint32_t ADC3R;        /* 0x44 */
    __IO uint32_t ADC4R;        /* 0x48 */
    __IO uint32_t DLLCR;        /* 0x4C */
} HRTIM_Common_TypeDef;

#define HRTIM1_BASE         0x40016800UL
#define HRTIM1_MASTER       ((HRTIM_Master_TypeDef *)HRTIM1_BASE)
#define HRTIM1_TIMA         ((HRTIM_Timerx_TypeDef *)(HRTIM1_BASE + 0x0080UL))
#define HRTIM1_COMMON       ((HRTIM_Common_TypeDef *)(HRTIM1_BASE + 0x0380UL))

/* TIM4 (Encoder) */
typedef struct {
    __IO uint32_t CR1;          /* 0x00 */
    __IO uint32_t CR2;          /* 0x04 */
    __IO uint32_t SMCR;         /* 0x08 */
    __IO uint32_t DIER;         /* 0x0C */
    __IO uint32_t SR;           /* 0x10 */
    __IO uint32_t EGR;          /* 0x14 */
    __IO uint32_t CCMR1;        /* 0x18 */
    __IO uint32_t CCMR2;        /* 0x1C */
    __IO uint32_t CCER;         /* 0x20 */
    __IO uint32_t CNT;          /* 0x24 */
    __IO uint32_t PSC;          /* 0x28 */
    __IO uint32_t ARR;          /* 0x2C */
} TIM_TypeDef;

#define TIM4                ((TIM_TypeDef *)0x40000800UL)

static inline void irq_disable(void) { __asm__ volatile ("cpsid i" ::: "memory"); }
static inline void irq_enable(void)  { __asm__ volatile ("cpsie i" ::: "memory"); }

#endif /* STM32G474_REGS_H */
