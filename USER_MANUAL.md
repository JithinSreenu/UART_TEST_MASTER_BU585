# User Manual — `UART_TEST_MASTER_BU585` (`B-U585I-IOT02A`)

> Step-by-step bench bring-up guide for testing UART, `GPDMA1`, and FreeRTOS communication between `B-U585I-IOT02A` (Master) and the EM04 DMC PCB (Slave).  
> Companion repo: **https://github.com/JithinSreenu/UART_TEST_SLAVE_DMC**

---

## 1. Why This Test Project Exists

When bringing up a two-board STM32 link (`B-U585` Master + custom EM04 Slave PCB), complex application layers (motor PID, ADCs, AES encryption, custom telemetry framing) can hide simple wiring or DMA issues. This project strips everything down to **two UARTs, two ST-Link Serial Monitors, and 3 progressively richer engines**:

1. **Engine `0` (`BareMetal_IT`):** Proves physical wires, GND, `R303`/`R306`, baudrate (`115200 8N1`), and MCU clock (`160 MHz`) using tiny byte-by-byte RXNE interrupts.
2. **Engine `1` (`BareMetal_GPDMA`):** Adds STM32U5 **`GPDMA1` Channels 0–3** with `DMA_CHANNEL_NPRIV`, Idle-Line `HAL_UARTEx_ReceiveToIdle_DMA`, `DMA_IT_HT` suppression, and `HAL_UART_Transmit_DMA`.
3. **Engine `2` (`FreeRTOS_GPDMA`):** Runs the exact RTOS task architecture (`UartRxTask` + `UartPingTask`, CMSIS-RTOS v2, `TIM6` HAL timebase) used in production prosthetic firmware.

---

## 2. Step-by-Step Wiring (`B-U585I-IOT02A` ↔ EM04 DMC)

1. Disconnect any module plugged into `B-U585I-IOT02A` **`STMod+ CN2`** (because `CN2` shares `PD8`/`PD9`).
2. Connect the **3 inter-board jumper wires** between `B-U585` Arduino header `CN13` and EM04 DMC Page 5 `MCC INTERFACE` (`SlaveCard.pdf`):
   - `B-U585` **`D1`** (`PD8`, `USART3_TX`) ──▶ Slave **`TP305`** (`URX_CANL` / `PG10`)
   - `B-U585` **`D0`** (`PD9`, `USART3_RX`) ◀── Slave **`TP304`** (`UTX_CANH` / `PB6`)
   - `B-U585` **`GND`** ═══ Slave **`TP303`** (or **`TP208` / `TP209`**)
3. **CRITICAL:** Do **not** connect `D0`/`D1` to `TP205`/`TP206` (`VCP_RX`/`VCP_TX`). Those test pads are for the **Slave ST-Link / PC monitor (`UART4`)**, not the Master link (`USART1`).
4. Plug the `B-U585I-IOT02A` **ST-Link USB (`CN8`)** into your PC.

---

## 3. Flashing & Switching Between Engines (`0`, `1`, `2`)

### Option A: Flash Prebuilt Binaries Directly (Zero Compilation Needed)
Inside [`Prebuilt/`](Prebuilt), flash matching Master + Slave binaries using **STM32CubeProgrammer** (or `STM32_Programmer_CLI`):
1. First verify basic pins/wires:
   - Master: `Prebuilt/UART_TEST_MASTER_BU585_0_BareMetal_IT.bin` (`0x08000000`)
   - Slave: `UART_TEST_SLAVE_DMC/Prebuilt/UART_TEST_SLAVE_DMC_0_BareMetal_IT.bin` (`0x08000000`)
2. Next verify `GPDMA1`:
   - Master: `Prebuilt/UART_TEST_MASTER_BU585_1_BareMetal_GPDMA.bin`
   - Slave: `UART_TEST_SLAVE_DMC/Prebuilt/UART_TEST_SLAVE_DMC_1_BareMetal_GPDMA.bin`
3. Finally verify full `FreeRTOS + GPDMA1`:
   - Master: `Prebuilt/UART_TEST_MASTER_BU585_2_FreeRTOS_GPDMA.bin`
   - Slave: `UART_TEST_SLAVE_DMC/Prebuilt/UART_TEST_SLAVE_DMC_2_FreeRTOS_GPDMA.bin`

### Option B: Build in STM32CubeIDE
1. `File → Open Projects from File System...` → select `UART_TEST_MASTER_BU585`.
2. Edit [`Core/Inc/main.h`](Core/Inc/main.h):
   ```c
   #define UART_TEST_ENGINE  ENGINE_FREERTOS_GPDMA  /* 0, 1, or 2 */
   ```
3. Build (`Ctrl+B`) and Run/Debug (`F11`). Both `Core/Src/stm32u5xx_hal_timebase_tim.c` (`TIM6` 1 kHz HAL tick) and `Middlewares/Third_Party/FreeRTOS` are already wired cleanly in `.cproject`.

---

## 4. Using the Serial Monitor (`115200 8N1`)

Open your ST-Link Virtual COM port in Tera Term / PuTTY / CubeIDE Console / Arduino Serial Monitor at **`115200` baud, 8N1, LF or CR+LF line ending**:

- **Automatic test:** Every 1 second, Master transmits `PING <n>` on `PD8`/`D1` and prints `[MASTER TX -> D1/PD8] PING <n> | rxLines=<r> u3Err=<e>`.
- **Manual commands you can type:**
  - `STATUS` (or `?`) → prints `[MASTER STAT] engine=... | u3Tx=... u3RxLines=... u3Err=... u1Err=...`
  - Any other text + Enter (e.g., `HELLO SLAVE`) → forwarded straight to Slave over `USART3`; Slave echoes `SLAVE_ACK: HELLO SLAVE` back to Master!

---

## 5. Fault Isolation Matrix

| Master Serial Monitor Shows | Meaning | Next Step |
|---|---|---|
| Nothing at all (Green LED `PH7` dark) | Wrong COM port or board not flashed / held in Reset | Check Device Manager ST-Link COM port, press `BLACK` Reset button (`B2`), confirm `115200` baud |
| `[MASTER TX] PING ...` prints, **`rxLines=0`**, no `SLAVE_BEAT` or `SLAVE_ACK` | Master is healthy; **Slave TX → Master RX** path or Slave power/boot is down | Check Slave Serial Monitor first! Verify `SYS_LIVE` power (`3.0–4.2 V`), verify `R303 = 0 Ω` on Slave PCB, check `TP304` ↔ `D0 (PD9)` + `GND` |
| **`[MASTER RX] SLAVE_BEAT`** arrives every 1 s, **no `SLAVE_ACK`** | Slave → Master wire (`TP304 → D0`) works; **Master → Slave wire (`D1 → TP305`)** is broken | Check `D1 (PD8)` → `TP305 (PG10)`, check `R306 = 0 Ω` on Slave PCB |
| **`u3Err` increments continuously** (`> 0`) | Framing / noise / missing common ground | Connect `GND` wire (`B-U585 GND ↔ DMC TP303/TP208`), tighten jumper wires, check 3.3 V logic levels |
| Both `SLAVE_BEAT` and `SLAVE_ACK` print cleanly, LEDs both toggle | **100% healthy full-duplex link!** | Repeat with Engine `1` (`GPDMA1`) then Engine `2` (`FreeRTOS + GPDMA1`), then return to production firmware |
