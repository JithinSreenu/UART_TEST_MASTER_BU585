#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32u5xx_hal.h"

/* ========================================================================== */
/* SELECT TEST ENGINE (0, 1, or 2) AND REBUILD:                               */
/*   0 = ENGINE_BAREMETAL_IT     : Simple RXNE interrupt + blocking TX        */
/*   1 = ENGINE_BAREMETAL_GPDMA  : GPDMA1 Ch0..Ch3 Idle-Line RX + TX DMA      */
/*   2 = ENGINE_FREERTOS_GPDMA   : FreeRTOS CMSIS-RTOS v2 + GPDMA1 Idle-DMA   */
/* ========================================================================== */
#define ENGINE_BAREMETAL_IT      0
#define ENGINE_BAREMETAL_GPDMA   1
#define ENGINE_FREERTOS_GPDMA    2

#ifndef UART_TEST_ENGINE
#define UART_TEST_ENGINE         ENGINE_FREERTOS_GPDMA
#endif

/* B-U585I-IOT02A onboard active-LOW LEDs */
#define LED_RED_Pin              GPIO_PIN_6
#define LED_RED_GPIO_Port        GPIOH
#define LED_GREEN_Pin            GPIO_PIN_7
#define LED_GREEN_GPIO_Port      GPIOH

void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
