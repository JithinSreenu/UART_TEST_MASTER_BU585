#include "main.h"
#include "stm32u5xx_it.h"

extern TIM_HandleTypeDef  htim6;
extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart3;
extern DMA_HandleTypeDef  hdma_usart1_tx;
extern DMA_HandleTypeDef  hdma_usart1_rx;
extern DMA_HandleTypeDef  hdma_usart3_tx;
extern DMA_HandleTypeDef  hdma_usart3_rx;

extern void U1_ISR_PushByte(uint8_t b);
extern void U3_ISR_PushByte(uint8_t b);
extern volatile uint32_t g_u1_err;
extern volatile uint32_t g_u3_err;

void NMI_Handler(void)        { while (1) {} }
void HardFault_Handler(void)  { while (1) {} }
void MemManage_Handler(void)  { while (1) {} }
void BusFault_Handler(void)   { while (1) {} }
void UsageFault_Handler(void) { while (1) {} }
void DebugMon_Handler(void)   {}

void TIM6_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim6);
}

void GPDMA1_Channel0_IRQHandler(void)
{
  if (hdma_usart1_tx.Instance != NULL) HAL_DMA_IRQHandler(&hdma_usart1_tx);
}

void GPDMA1_Channel1_IRQHandler(void)
{
  if (hdma_usart1_rx.Instance != NULL) HAL_DMA_IRQHandler(&hdma_usart1_rx);
}

void GPDMA1_Channel2_IRQHandler(void)
{
  if (hdma_usart3_tx.Instance != NULL) HAL_DMA_IRQHandler(&hdma_usart3_tx);
}

void GPDMA1_Channel3_IRQHandler(void)
{
  if (hdma_usart3_rx.Instance != NULL) HAL_DMA_IRQHandler(&hdma_usart3_rx);
}

#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
static void uart_rx_isr(UART_HandleTypeDef *huart,
                        void (*push_fn)(uint8_t),
                        volatile uint32_t *err_cnt)
{
  uint32_t isr = huart->Instance->ISR;

  if (isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE))
  {
    __HAL_UART_CLEAR_FLAG(huart, UART_CLEAR_OREF | UART_CLEAR_FEF | UART_CLEAR_NEF | UART_CLEAR_PEF);
    if (err_cnt) (*err_cnt)++;
  }

  while (huart->Instance->ISR & USART_ISR_RXNE_RXFNE)
  {
    uint8_t b = (uint8_t)(huart->Instance->RDR & 0xFFU);
    push_fn(b);
  }
}
#endif

void USART1_IRQHandler(void)
{
#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
  uart_rx_isr(&huart1, U1_ISR_PushByte, &g_u1_err);
#else
  HAL_UART_IRQHandler(&huart1);
#endif
}

void USART3_IRQHandler(void)
{
#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
  uart_rx_isr(&huart3, U3_ISR_PushByte, &g_u3_err);
#else
  HAL_UART_IRQHandler(&huart3);
#endif
}
