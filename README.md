# UART Link Test — Master (`B-U585I-IOT02A`)

> **Paired Slave Repo:** [`UART_TEST_SLAVE_DMC`](https://github.com/JithinSreenu/UART_TEST_SLAVE_DMC)  
> **Hardware Target:** STMicroelectronics **B-U585I-IOT02A** Discovery Kit (`STM32U585AII6Q`, 160 MHz)  
> **Quick Guide:** [`USER_MANUAL.md`](USER_MANUAL.md) · **Prebuilt Binaries (All 3 Engines):** [`Prebuilt/`](Prebuilt)

Standalone diagnostic firmware built specifically to verify raw **UART TX/RX communication**, **`GPDMA1` Idle-Line DMA**, and **FreeRTOS + `GPDMA1`** between the **`B-U585I-IOT02A` Master** and the **EM04 Slave Damper Motor Card (`DMC`)** — visible live on **both ST-Link Serial Monitors (`115200 baud, 8N1`)**.

---

## Companion Ecosystem Links

| Component | Repository |
|---|---|
| **UART Test — Master `B-U585I-IOT02A` (This Repo)** | https://github.com/JithinSreenu/UART_TEST_MASTER_BU585 |
| **UART Test — Slave `EM04 DMC`** | https://github.com/JithinSreenu/UART_TEST_SLAVE_DMC |
| **`B-U585I-IOT02A` Full Prosthetic Master Firmware** | https://github.com/JithinSreenu/SMT_LMB_BU585_FM_WARE_V_2_0 |
| **`EM04` Production Master Firmware (`MCC`)** | https://github.com/JithinSreenu/Master_Controller_V_0_1 |
| **`EM04` Production Slave Firmware (`DMC`)** | https://github.com/JithinSreenu/Slave_Motor_Controller_V_0_1 |
| **Prosthetic Telemetry Studio `v1.4.6`** | https://github.com/JithinSreenu/Prosthetic_Telemetry_Studio_V1_4_6 |

---

## Three Switchable Test Engines (`Core/Inc/main.h`)

Change `#define UART_TEST_ENGINE` in [`Core/Inc/main.h`](Core/Inc/main.h) (or flash directly from [`Prebuilt/`](Prebuilt)) to test every transport layer step-by-step:

| `UART_TEST_ENGINE` | Mode | Architecture | Prebuilt Binary |
|---|---|---|---|
| **`0`** | `ENGINE_BAREMETAL_IT` | Minimal RXNE interrupt + polling TX (`TIM6` 1 ms tick) — pure pin/wire/baud continuity test | `Prebuilt/UART_TEST_MASTER_BU585_0_BareMetal_IT.*` |
| **`1`** | `ENGINE_BAREMETAL_GPDMA` | **`GPDMA1` Ch0..Ch3** (`HAL_UARTEx_ReceiveToIdle_DMA` + `HAL_UART_Transmit_DMA`) in bare-metal `while(1)` | `Prebuilt/UART_TEST_MASTER_BU585_1_BareMetal_GPDMA.*` |
| **`2`** *(default)* | `ENGINE_FREERTOS_GPDMA` | **FreeRTOS CMSIS-RTOS v2** (`UartRxTask` + `UartPingTask`) + **`GPDMA1` Idle-Line DMA** (`TIM6` HAL timebase) | `Prebuilt/UART_TEST_MASTER_BU585_2_FreeRTOS_GPDMA.*` |

---

## Hardware Pinout & Wiring (`115200 baud, 8N1`)

### 1. PC Serial Monitor (`USART1` — Onboard ST-Link V3E USB)
| Signal | MCU Pin | Notes |
|---|---|---|
| `USART1_TX` | **`PA9`** (`AF7`) | Sends logs to PC ST-Link VCP |
| `USART1_RX` | **`PA10`** (`AF7`, Pull-Up) | Receives interactive text (`STATUS` or custom line) |

### 2. Master ↔ EM04 Slave DMC Link (`USART3` on Arduino `CN13`)
| `B-U585I-IOT02A` (`CN13`) | Direction | EM04 Slave DMC Test Point (`SlaveCard.pdf` Page 5) |
|---|---|---|
| **`D1`** (`PD8`, `USART3_TX`) | ──▶ | **`TP305`** (`URX_CANL` / `PG10` `USART1_RX` via `R306 = 0 Ω`) |
| **`D0`** (`PD9`, `USART3_RX`) | ◀── | **`TP304`** (`UTX_CANH` / `PB6` `USART1_TX` via `R303 = 0 Ω`) |
| **`GND`** | ═══ | **`TP303`** (or **`TP208`/`TP209`** `GND`) |

> **Hardware Rule:** On `B-U585I-IOT02A`, Arduino `CN13` (`D0`/`D1`) shares `PD8`/`PD9` with `STMod+ CN2` (UM2839). Keep `CN2` disconnected during testing.

---

## GPDMA1 Channel Map (Modes `1` & `2`)

| Channel | Request | Direction | Purpose |
|---|---|---|---|
| `GPDMA1_Channel0` | `GPDMA1_REQUEST_USART1_TX` | Memory → Periph | PC ST-Link VCP TX DMA |
| `GPDMA1_Channel1` | `GPDMA1_REQUEST_USART1_RX` | Periph → Memory | PC ST-Link VCP Idle-Line RX DMA |
| `GPDMA1_Channel2` | `GPDMA1_REQUEST_USART3_TX` | Memory → Periph | Slave link TX DMA (`PD8`) |
| `GPDMA1_Channel3` | `GPDMA1_REQUEST_USART3_RX` | Periph → Memory | Slave link Idle-Line RX DMA (`PD9`) |

---

## Expected ST-Link Serial Monitor Output

```text
====================================================
 UART TEST MASTER (B-U585I-IOT02A) | Engine 2: FREERTOS_GPDMA (CMSIS-RTOS v2 + GPDMA1 Idle-DMA)
 PC ST-Link VCP : USART1 (PA9 TX / PA10 RX @ 115200)
 Slave Link     : USART3 PD8(D1 TX)->DMC TP305, PD9(D0 RX)<-DMC TP304
 Type any text + Enter to send to Slave (or STATUS)
====================================================
[MASTER TX -> D1/PD8] PING 1 | rxLines=0 u3Err=0
[MASTER RX <- D0/PD9] SLAVE_BEAT 1
[MASTER RX <- D0/PD9] SLAVE_ACK: PING 1
[MASTER TX -> D1/PD8] PING 2 | rxLines=2 u3Err=0
```

- **Green LED (`PH7`)** toggles once per second on every `PING` transmitted on `PD8`/`D1`.
- **Red LED (`PH6`)** toggles whenever a complete line arrives from the Slave on `PD9`/`D0`.
- See **[`USER_MANUAL.md`](USER_MANUAL.md)** for complete step-by-step setup, flashing, mode switching, and fault isolation.
