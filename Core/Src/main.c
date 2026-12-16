/******************************************************************************
 * @file    main.c
 * @brief   3-Engine UART Link Test — B-U585I-IOT02A MASTER
 *
 *  Selectable in Core/Inc/main.h (UART_TEST_ENGINE):
 *    0 = ENGINE_BAREMETAL_IT    (Simple RXNE ISR + polling TX)
 *    1 = ENGINE_BAREMETAL_GPDMA (GPDMA1 Ch0..3 Idle-Line RX DMA + TX DMA)
 *    2 = ENGINE_FREERTOS_GPDMA  (FreeRTOS CMSIS-RTOS v2 Tasks + GPDMA1)
 *
 *  Hardware Mapping:
 *    PC ST-Link VCP : USART1 PA9 (TX), PA10 (RX) @ 115200 8N1
 *    Slave Link     : USART3 PD8 (TX = CN13 D1) -> DMC TP305 (PG10 RX)
 *                            PD9 (RX = CN13 D0) <- DMC TP304 (PB6  TX)
 ******************************************************************************/
#include "main.h"
#include <stdio.h>
#include <string.h>

#if (UART_TEST_ENGINE == ENGINE_FREERTOS_GPDMA)
#include "cmsis_os2.h"
#endif

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart3;
DMA_HandleTypeDef  hdma_usart1_tx;
DMA_HandleTypeDef  hdma_usart1_rx;
DMA_HandleTypeDef  hdma_usart3_tx;
DMA_HandleTypeDef  hdma_usart3_rx;

#define RX_RING_SIZE 512U
#define DMA_RX_CHUNK 128U

static volatile uint8_t  u1_ring[RX_RING_SIZE];
static volatile uint16_t u1_head = 0U, u1_tail = 0U;

static volatile uint8_t  u3_ring[RX_RING_SIZE];
static volatile uint16_t u3_head = 0U, u3_tail = 0U;

#if (UART_TEST_ENGINE != ENGINE_BAREMETAL_IT)
static uint8_t u1_rx_dma[DMA_RX_CHUNK];
static uint8_t u3_rx_dma[DMA_RX_CHUNK];
static uint8_t u1_tx_dma[256];
static uint8_t u3_tx_dma[256];
static volatile uint8_t g_u1_rearm = 0U;
static volatile uint8_t g_u3_rearm = 0U;
#endif

volatile uint32_t g_u1_err = 0U;
volatile uint32_t g_u3_err = 0U;

static uint32_t g_u3_tx_cnt   = 0U;
static uint32_t g_u3_rx_lines = 0U;

void SystemClock_Config(void);
static void SystemPower_Config(void);
static void MX_GPIO_Init(void);
static void MX_GPDMA1_Init(void);
static void MX_USART1_Init(void);
static void MX_USART3_Init(void);

void U1_ISR_PushByte(uint8_t b)
{
  uint16_t nxt = (uint16_t)((u1_head + 1U) % RX_RING_SIZE);
  if (nxt != u1_tail) { u1_ring[u1_head] = b; u1_head = nxt; }
}

void U3_ISR_PushByte(uint8_t b)
{
  uint16_t nxt = (uint16_t)((u3_head + 1U) % RX_RING_SIZE);
  if (nxt != u3_tail) { u3_ring[u3_head] = b; u3_head = nxt; }
}

static int pop_byte(volatile uint8_t *ring, volatile uint16_t *head, volatile uint16_t *tail, uint8_t *out)
{
  if (*tail == *head) return 0;
  *out = ring[*tail];
  *tail = (uint16_t)((*tail + 1U) % RX_RING_SIZE);
  return 1;
}

static void delay_ms(uint32_t ms)
{
#if (UART_TEST_ENGINE == ENGINE_FREERTOS_GPDMA)
  if (osKernelGetState() == osKernelRunning) { osDelay(ms); return; }
#endif
  HAL_Delay(ms);
}

static void send_pc(const char *s)
{
  uint16_t len = (uint16_t)strlen(s);
  if (len == 0U) return;
#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
  HAL_UART_Transmit(&huart1, (uint8_t *)s, len, 100);
#else
  if (len > sizeof(u1_tx_dma)) len = sizeof(u1_tx_dma);
  uint32_t t0 = HAL_GetTick();
  while (HAL_UART_GetState(&huart1) & HAL_UART_STATE_BUSY_TX)
  {
    if ((HAL_GetTick() - t0) > 25U) return;
  }
  memcpy(u1_tx_dma, s, len);
  (void)HAL_UART_Transmit_DMA(&huart1, u1_tx_dma, len);
#endif
}

static void send_slave(const char *s)
{
  uint16_t len = (uint16_t)strlen(s);
  if (len == 0U) return;
#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
  HAL_UART_Transmit(&huart3, (uint8_t *)s, len, 100);
#else
  if (len > sizeof(u3_tx_dma)) len = sizeof(u3_tx_dma);
  uint32_t t0 = HAL_GetTick();
  while (HAL_UART_GetState(&huart3) & HAL_UART_STATE_BUSY_TX)
  {
    if ((HAL_GetTick() - t0) > 25U) return;
  }
  memcpy(u3_tx_dma, s, len);
  (void)HAL_UART_Transmit_DMA(&huart3, u3_tx_dma, len);
#endif
}

static const char *engine_name(void)
{
#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
  return "0: BAREMETAL_IT (RXNE ISR)";
#elif (UART_TEST_ENGINE == ENGINE_BAREMETAL_GPDMA)
  return "1: BAREMETAL_GPDMA (GPDMA1 Ch0..3 Idle-DMA)";
#else
  return "2: FREERTOS_GPDMA (CMSIS-RTOS v2 + GPDMA1 Idle-DMA)";
#endif
}

static void print_banner(void)
{
  char line[140];
  send_pc("\r\n====================================================\r\n");
  snprintf(line, sizeof(line), " UART TEST MASTER (B-U585I-IOT02A) | Engine %s\r\n", engine_name());
  send_pc(line);
  delay_ms(5);
  send_pc(" PC ST-Link VCP : USART1 (PA9 TX / PA10 RX @ 115200)\r\n");
  delay_ms(5);
  send_pc(" Slave Link     : USART3 PD8(D1 TX)->DMC TP305, PD9(D0 RX)<-DMC TP304\r\n");
  delay_ms(5);
  send_pc(" Type any text + Enter to send to Slave (or STATUS)\r\n");
  delay_ms(5);
  send_pc("====================================================\r\n");
}

static void start_uart_rx(void)
{
#if (UART_TEST_ENGINE == ENGINE_BAREMETAL_IT)
  __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
  __HAL_UART_ENABLE_IT(&huart1, UART_IT_ERR);
  __HAL_UART_ENABLE_IT(&huart3, UART_IT_RXNE);
  __HAL_UART_ENABLE_IT(&huart3, UART_IT_ERR);
#else
  if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, u1_rx_dma, DMA_RX_CHUNK) == HAL_OK)
  {
    if (huart1.hdmarx) __HAL_DMA_DISABLE_IT(huart1.hdmarx, DMA_IT_HT);
  }
  else { g_u1_rearm = 1U; }

  if (HAL_UARTEx_ReceiveToIdle_DMA(&huart3, u3_rx_dma, DMA_RX_CHUNK) == HAL_OK)
  {
    if (huart3.hdmarx) __HAL_DMA_DISABLE_IT(huart3.hdmarx, DMA_IT_HT);
  }
  else { g_u3_rearm = 1U; }
#endif
}

static void service_dma_rearm(void)
{
#if (UART_TEST_ENGINE != ENGINE_BAREMETAL_IT)
  if (g_u1_rearm)
  {
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, u1_rx_dma, DMA_RX_CHUNK) == HAL_OK)
    {
      if (huart1.hdmarx) __HAL_DMA_DISABLE_IT(huart1.hdmarx, DMA_IT_HT);
      g_u1_rearm = 0U;
    }
  }
  if (g_u3_rearm)
  {
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart3, u3_rx_dma, DMA_RX_CHUNK) == HAL_OK)
    {
      if (huart3.hdmarx) __HAL_DMA_DISABLE_IT(huart3.hdmarx, DMA_IT_HT);
      g_u3_rearm = 0U;
    }
  }
#endif
}

static void process_rx_streams(void)
{
  static char u1_line[128];
  static uint16_t u1_len = 0U;
  static char u3_line[128];
  static uint16_t u3_len = 0U;
  char msg[192];
  uint8_t ch;

  service_dma_rearm();

  /* 1. Drain Slave -> Master bytes (USART3 PD9 / D0) */
  while (pop_byte(u3_ring, &u3_head, &u3_tail, &ch))
  {
    if (ch == '\r' || ch == '\n')
    {
      if (u3_len > 0U)
      {
        u3_line[u3_len] = '\0';
        g_u3_rx_lines++;
        HAL_GPIO_TogglePin(LED_RED_GPIO_Port, LED_RED_Pin);
        snprintf(msg, sizeof(msg), "[MASTER RX <- D0/PD9] %s\r\n", u3_line);
        send_pc(msg);
        u3_len = 0U;
      }
    }
    else if (u3_len < (sizeof(u3_line) - 1U))
    {
      u3_line[u3_len++] = (char)ch;
    }
  }

  /* 2. Drain PC ST-Link commands (USART1 PA10) */
  while (pop_byte(u1_ring, &u1_head, &u1_tail, &ch))
  {
    if (ch == '\r' || ch == '\n')
    {
      if (u1_len > 0U)
      {
        u1_line[u1_len] = '\0';
        if (strcmp(u1_line, "STATUS") == 0 || strcmp(u1_line, "status") == 0 || strcmp(u1_line, "?") == 0)
        {
          snprintf(msg, sizeof(msg),
                   "[MASTER STAT] engine=%s | u3Tx=%lu u3RxLines=%lu u3Err=%lu u1Err=%lu\r\n",
                   engine_name(),
                   (unsigned long)g_u3_tx_cnt, (unsigned long)g_u3_rx_lines,
                   (unsigned long)g_u3_err, (unsigned long)g_u1_err);
          send_pc(msg);
        }
        else
        {
          snprintf(msg, sizeof(msg), "%s\r\n", u1_line);
          send_slave(msg);
          g_u3_tx_cnt++;
          snprintf(msg, sizeof(msg), "[PC -> D1/PD8 TX] %s\r\n", u1_line);
          send_pc(msg);
        }
        u1_len = 0U;
      }
    }
    else if (u1_len < (sizeof(u1_line) - 1U))
    {
      u1_line[u1_len++] = (char)ch;
    }
  }
}

static void send_periodic_ping(uint32_t seq)
{
  char msg[192];
  HAL_GPIO_TogglePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin);

  snprintf(msg, sizeof(msg), "PING %lu\r\n", (unsigned long)seq);
  send_slave(msg);
  g_u3_tx_cnt++;

  snprintf(msg, sizeof(msg),
           "[MASTER TX -> D1/PD8] PING %lu | rxLines=%lu u3Err=%lu\r\n",
           (unsigned long)seq, (unsigned long)g_u3_rx_lines, (unsigned long)g_u3_err);
  send_pc(msg);
}

#if (UART_TEST_ENGINE == ENGINE_FREERTOS_GPDMA)
static void RxTask(void *arg)
{
  (void)arg;
  print_banner();
  for (;;)
  {
    process_rx_streams();
    osDelay(5);
  }
}

static void PingTask(void *arg)
{
  (void)arg;
  uint32_t seq = 1U;
  osDelay(50);
  for (;;)
  {
    send_periodic_ping(seq++);
    osDelay(1000);
  }
}
#endif

int main(void)
{
  HAL_Init();
  SystemPower_Config();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_GPDMA1_Init();
  MX_USART1_Init();
  MX_USART3_Init();
  start_uart_rx();

#if (UART_TEST_ENGINE == ENGINE_FREERTOS_GPDMA)
  osKernelInitialize();
  const osThreadAttr_t rxAttr   = { .name = "UartRxTask",   .stack_size = 2048, .priority = osPriorityNormal };
  const osThreadAttr_t pingAttr = { .name = "UartPingTask", .stack_size = 2048, .priority = osPriorityBelowNormal };
  (void)osThreadNew(RxTask,   NULL, &rxAttr);
  (void)osThreadNew(PingTask, NULL, &pingAttr);
  osKernelStart();
  while (1) {}
#else
  print_banner();
  uint32_t last_ping = HAL_GetTick();
  uint32_t seq = 1U;
  while (1)
  {
    process_rx_streams();
    if ((HAL_GetTick() - last_ping) >= 1000U)
    {
      last_ping = HAL_GetTick();
      send_periodic_ping(seq++);
    }
  }
#endif
}

#if (UART_TEST_ENGINE != ENGINE_BAREMETAL_IT)
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
  if (huart->Instance == USART1)
  {
    for (uint16_t i = 0U; i < Size; i++) U1_ISR_PushByte(u1_rx_dma[i]);
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart1, u1_rx_dma, DMA_RX_CHUNK) == HAL_OK)
    {
      if (huart1.hdmarx) __HAL_DMA_DISABLE_IT(huart1.hdmarx, DMA_IT_HT);
    }
    else { g_u1_rearm = 1U; }
  }
  else if (huart->Instance == USART3)
  {
    for (uint16_t i = 0U; i < Size; i++) U3_ISR_PushByte(u3_rx_dma[i]);
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart3, u3_rx_dma, DMA_RX_CHUNK) == HAL_OK)
    {
      if (huart3.hdmarx) __HAL_DMA_DISABLE_IT(huart3.hdmarx, DMA_IT_HT);
    }
    else { g_u3_rearm = 1U; }
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  __HAL_UART_CLEAR_OREFLAG(huart);
  __HAL_UART_CLEAR_FEFLAG(huart);
  __HAL_UART_CLEAR_NEFLAG(huart);
  if (huart->Instance == USART1)      { g_u1_err++; g_u1_rearm = 1U; }
  else if (huart->Instance == USART3) { g_u3_err++; g_u3_rearm = 1U; }
}
#endif

#if (UART_TEST_ENGINE != ENGINE_BAREMETAL_IT)
static void dma_init_ch(DMA_HandleTypeDef *hdma, DMA_Channel_TypeDef *inst,
                        uint32_t req, uint32_t dir)
{
  hdma->State                       = HAL_DMA_STATE_RESET;
  hdma->Instance                    = inst;
  hdma->Init.Request                = req;
  hdma->Init.BlkHWRequest           = DMA_BREQ_SINGLE_BURST;
  hdma->Init.Direction              = dir;
  hdma->Init.SrcInc                 = (dir == DMA_MEMORY_TO_PERIPH) ? DMA_SINC_INCREMENTED : DMA_SINC_FIXED;
  hdma->Init.DestInc                = (dir == DMA_MEMORY_TO_PERIPH) ? DMA_DINC_FIXED       : DMA_DINC_INCREMENTED;
  hdma->Init.SrcDataWidth           = DMA_SRC_DATAWIDTH_BYTE;
  hdma->Init.DestDataWidth          = DMA_DEST_DATAWIDTH_BYTE;
  hdma->Init.SrcBurstLength         = 1;
  hdma->Init.DestBurstLength        = 1;
  hdma->Init.TransferAllocatedPort  = DMA_SRC_ALLOCATED_PORT0 | DMA_DEST_ALLOCATED_PORT0;
  hdma->Init.TransferEventMode      = DMA_TCEM_BLOCK_TRANSFER;
  hdma->Init.Mode                   = DMA_NORMAL;
  hdma->Init.Priority               = DMA_LOW_PRIORITY_LOW_WEIGHT;
  if (HAL_DMA_Init(hdma) != HAL_OK) Error_Handler();
  if (HAL_DMA_ConfigChannelAttributes(hdma, DMA_CHANNEL_NPRIV) != HAL_OK) Error_Handler();
  __HAL_DMA_CLEAR_FLAG(hdma, DMA_FLAG_TC | DMA_FLAG_HT | DMA_FLAG_DTE | DMA_FLAG_ULE | DMA_FLAG_USE | DMA_FLAG_SUSP | DMA_FLAG_TO);
}
#endif

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  if (huart->Instance == USART1)
  {
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_USART1;
    PeriphClkInit.Usart1ClockSelection = RCC_USART1CLKSOURCE_PCLK2;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK) Error_Handler();

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitStruct.Pin       = GPIO_PIN_9;
    GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    GPIO_InitStruct.Pin  = GPIO_PIN_10;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

#if (UART_TEST_ENGINE != ENGINE_BAREMETAL_IT)
    dma_init_ch(&hdma_usart1_tx, GPDMA1_Channel0, GPDMA1_REQUEST_USART1_TX, DMA_MEMORY_TO_PERIPH);
    __HAL_LINKDMA(huart, hdmatx, hdma_usart1_tx);
    dma_init_ch(&hdma_usart1_rx, GPDMA1_Channel1, GPDMA1_REQUEST_USART1_RX, DMA_PERIPH_TO_MEMORY);
    __HAL_LINKDMA(huart, hdmarx, hdma_usart1_rx);
    HAL_NVIC_SetPriority(GPDMA1_Channel0_IRQn, 5, 0);
    HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_EnableIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_SetPriority(GPDMA1_Channel1_IRQn, 5, 0);
    HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel1_IRQn);
    HAL_NVIC_EnableIRQ(GPDMA1_Channel1_IRQn);
#endif
    HAL_NVIC_SetPriority(USART1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
  }
  else if (huart->Instance == USART3)
  {
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_USART3;
    PeriphClkInit.Usart3ClockSelection = RCC_USART3CLKSOURCE_PCLK1;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK) Error_Handler();

    __HAL_RCC_USART3_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    GPIO_InitStruct.Pin       = GPIO_PIN_8;
    GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull      = GPIO_NOPULL;
    GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_LOW;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

    GPIO_InitStruct.Pin  = GPIO_PIN_9;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

#if (UART_TEST_ENGINE != ENGINE_BAREMETAL_IT)
    dma_init_ch(&hdma_usart3_tx, GPDMA1_Channel2, GPDMA1_REQUEST_USART3_TX, DMA_MEMORY_TO_PERIPH);
    __HAL_LINKDMA(huart, hdmatx, hdma_usart3_tx);
    dma_init_ch(&hdma_usart3_rx, GPDMA1_Channel3, GPDMA1_REQUEST_USART3_RX, DMA_PERIPH_TO_MEMORY);
    __HAL_LINKDMA(huart, hdmarx, hdma_usart3_rx);
    HAL_NVIC_SetPriority(GPDMA1_Channel2_IRQn, 5, 0);
    HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel2_IRQn);
    HAL_NVIC_EnableIRQ(GPDMA1_Channel2_IRQn);
    HAL_NVIC_SetPriority(GPDMA1_Channel3_IRQn, 5, 0);
    HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel3_IRQn);
    HAL_NVIC_EnableIRQ(GPDMA1_Channel3_IRQn);
#endif
    HAL_NVIC_SetPriority(USART3_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
  }
}

static void MX_GPDMA1_Init(void)
{
  __HAL_RCC_GPDMA1_CLK_ENABLE();
}

static void MX_USART1_Init(void)
{
  huart1.Instance                    = USART1;
  huart1.Init.BaudRate               = 115200;
  huart1.Init.WordLength             = UART_WORDLENGTH_8B;
  huart1.Init.StopBits               = UART_STOPBITS_1;
  huart1.Init.Parity                 = UART_PARITY_NONE;
  huart1.Init.Mode                   = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl              = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling           = UART_OVERSAMPLING_16;
  huart1.Init.OneBitSampling         = UART_ONE_BIT_SAMPLE_DISABLE;
  huart1.Init.ClockPrescaler         = UART_PRESCALER_DIV1;
  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart1) != HAL_OK) Error_Handler();
}

static void MX_USART3_Init(void)
{
  huart3.Instance                    = USART3;
  huart3.Init.BaudRate               = 115200;
  huart3.Init.WordLength             = UART_WORDLENGTH_8B;
  huart3.Init.StopBits               = UART_STOPBITS_1;
  huart3.Init.Parity                 = UART_PARITY_NONE;
  huart3.Init.Mode                   = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl              = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling           = UART_OVERSAMPLING_16;
  huart3.Init.OneBitSampling         = UART_ONE_BIT_SAMPLE_DISABLE;
  huart3.Init.ClockPrescaler         = UART_PRESCALER_DIV1;
  huart3.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart3) != HAL_OK) Error_Handler();
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  __HAL_RCC_GPIOH_CLK_ENABLE();
  HAL_GPIO_WritePin(GPIOH, LED_RED_Pin | LED_GREEN_Pin, GPIO_PIN_SET);
  GPIO_InitStruct.Pin   = LED_RED_Pin | LED_GREEN_Pin;
  GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull  = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);
}

static void SystemPower_Config(void)
{
  if (HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY) != HAL_OK) Error_Handler();
}

void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK) Error_Handler();

  RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_MSI;
  RCC_OscInitStruct.MSIState            = RCC_MSI_ON;
  RCC_OscInitStruct.MSICalibrationValue = RCC_MSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.MSIClockRange       = RCC_MSIRANGE_4;
  RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_MSI;
  RCC_OscInitStruct.PLL.PLLMBOOST       = RCC_PLLMBOOST_DIV1;
  RCC_OscInitStruct.PLL.PLLM            = 1;
  RCC_OscInitStruct.PLL.PLLN            = 80;
  RCC_OscInitStruct.PLL.PLLP            = 2;
  RCC_OscInitStruct.PLL.PLLQ            = 2;
  RCC_OscInitStruct.PLL.PLLR            = 2;
  RCC_OscInitStruct.PLL.PLLRGE          = RCC_PLLVCIRANGE_0;
  RCC_OscInitStruct.PLL.PLLFRACN        = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) Error_Handler();

  RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                                   | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2
                                   | RCC_CLOCKTYPE_PCLK3;
  RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK) Error_Handler();
}

void Error_Handler(void)
{
  __disable_irq();
  while (1) {}
}
