# Vibration Monitor (STM32 + FreeRTOS + ADXL345)

Real-time machine-vibration monitor on an **STM32F446 (Cortex-M4F)** running **FreeRTOS**. It reads an
**Analog Devices ADXL345** accelerometer over **SPI** at 800 Hz, finds the dominant vibration frequency with an
FFT, raises an alarm when vibration stays high, and streams CRC-checked telemetry to a **Python** host tool over
UART (DMA).

The sensor driver, DSP and protocol are portable C with no hardware calls, so they are unit-tested on a PC
against a simulated ADXL345, and the same code runs on the board.

```
 ADXL345 ──SPI2──► SensorTask ──queue──► DspTask ──queue──► CommsTask ──UART2 + DMA──► PC: python -m vibmon_host
 (FIFO, INT1)      prio 3                prio 2             prio 1                     live view / CSV / plot
      │ watermark      ▲                 256-pt FFT,        RESULT per window,
      └──► EXTI0 ISR ──┘ task notify     RMS, alarm → LED   STATUS every 1 s
```

## What it does

| | |
|---|---|
| Sensor | ADXL345, 800 Hz, ±4 g full resolution, 32-entry FIFO in stream mode, watermark interrupt at 16 samples |
| Analysis | 256-sample windows (3.125 windows/s): DC (gravity) removal, Hann window, radix-2 FFT, peak frequency with sub-bin interpolation, amplitude with scalloping correction, RMS |
| Alarm | RMS > 150 mg for 3 windows sets it, < 100 mg for 3 windows clears it (hysteresis, no chatter). Green LED LD2 shows it |
| Telemetry | `AA 55 type len payload crc16` frames, resynchronising decoder on both ends. RESULT per window, STATUS at 1 Hz (CPU load, samples, dropped samples, worst stack headroom), ERROR at boot if the sensor is missing |
| Robustness | sensor DEVID check at boot, FIFO overrun detection, dropped-sample counting instead of blocking, 10 ms polling backstop for missed edges, stack-overflow / malloc-failed / assert hooks, SPI timeouts |
| Profiling | DSP time per window from the DWT cycle counter; CPU load from FreeRTOS run-time stats |

## Results so far (no hardware needed)

| Check | Result |
|---|---|
| C unit tests (Unity, ASan + UBSan) | **29/29 pass**: driver, FFT vs. naive DFT, frequency sweep, protocol fuzzing of every byte, alarm hysteresis, end to end with the fake sensor |
| Frequency accuracy | within **±0.75 Hz** from 20 to 380 Hz (bin width 3.125 Hz) |
| Amplitude accuracy | within **3 %** across the sweep |
| Python tests | **12 pass** (decoder + C-simulator → Python cross-check); **5** hardware tests skip until a board is connected |
| Firmware build | `arm-none-eabi-gcc -O2 -Werror`: **17.7 KB flash (3.4 %)**, **31.5 KB RAM (24 %)** including a 24 KB FreeRTOS heap |

## Hardware validation status

| Parameter | Value | Source |
|---|---|---|
| STM32 clock | 84 MHz | Firmware configuration |
| Accelerometer sampling target | 800 Hz | Firmware configuration |
| Sampling interval | 1.25 ms | Calculated from configured rate |
| FFT window | 256 samples | Firmware configuration |
| FFT frequency resolution | 3.125 Hz | Calculated |
| FFT update rate | 3.125 Hz | Calculated |
| ADXL345 device ID | 0xE5 expected | Hardware verification required |
| Average CPU utilization | Not measured | Hardware profiling required |
| Peak CPU utilization | Not measured | Not currently instrumented |
| FFT execution time | Not measured | DWT hardware profiling required |
| Dropped samples | Not measured | Hardware testing required |

Measured values will be filled in from `host/tests/test_hil.py` and the host monitor's CSV log once
hardware runs are complete; raw logs will be committed under `docs/hardware-results/`.

## Hardware

* NUCLEO-F446RE
* ADXL345 breakout board (SPI), 3.3 V

| ADXL345 | NUCLEO-F446RE | Header pin |
|---|---|---|
| VCC | 3V3 | CN6-4 |
| GND | GND | CN6-6 |
| CS | PB12 | CN10-16 |
| SCL (SCLK) | PB13 | CN10-30 |
| SDO (MISO) | PB14 | CN10-28 |
| SDA (MOSI) | PB15 | CN10-26 |
| INT1 | PB0 | CN8-4 (A3) |

USART2 (PA2/PA3) is the ST-LINK virtual COM port, so only the USB cable is needed for telemetry.

## Build and run

```sh
make deps        # FreeRTOS V11.1.0, CMSIS, ST device headers, Unity (pinned)
make test        # 29 C unit tests with sanitizers
make sim         # software-in-the-loop simulator
./build/sim --text                                        # idle -> 300 mg at 120 Hz -> idle
./build/sim | (cd host && python3 -m vibmon_host --stdin)   # same data through the host tool
cd host && pytest -v                                      # Python tests

make firmware    # needs arm-none-eabi-gcc  (macOS: brew install --cask gcc-arm-embedded)
```

Flash: drag `build/fw/vibmon.bin` onto the `NODE_F446RE` USB drive, or run `make flash` (st-flash),
or open the `.elf` in STM32CubeProgrammer.

Monitor the board:

```sh
cd host
pip install -r requirements.txt
python3 -m vibmon_host --port /dev/tty.usbmodem*  --plot --csv run.csv
VIBMON_PORT=/dev/tty.usbmodem1103 pytest tests/test_hil.py -v     # hardware-in-the-loop checks
```

Tap the desk or hold a phone on vibrate against the board: the peak frequency and RMS jump, and after about a second
the LED turns on.

## NI test station (FlexLogger + NI-DAQmx)

`host/vibmon_host/ni/` automates a vibration qualification sweep against a calibrated NI reference
accelerometer: it drives a shaker through **NI-DAQmx**, runs the test session in **NI FlexLogger** through its
Python Automation API (log naming, test properties, notes, device results written into FlexLogger channels),
compares the device with the reference at each step and writes a pass/fail report. Setup and wiring are in
[`ni/README.md`](ni/README.md).

```sh
make sim && cd host
python3 -m vibmon_host.ni.sweep --profile ../ni/profiles/sine_sweep.json --simulate --out results   # no hardware
```

Simulated run (C simulator as the device): **15/15 steps pass**, worst error **0.05 Hz** and **0.7 %**.
Hardware numbers will be added once the sweep has run on the NI station.

## Layout

```
firmware/core/            portable C: adxl345 driver, dsp (FFT), vibmon pipeline + alarm, protocol, crc16
firmware/port/stm32f446/  register-level drivers (clock, SPI2, USART2 + DMA, EXTI), startup, linker script,
                          FreeRTOSConfig.h, main.c (tasks)
tests/                    Unity tests + fake_adxl345 (register file, FIFO, overrun, fault injection)
sim/                      software-in-the-loop simulator
host/                     Python decoder, live monitor, pytest (unit, integration, hardware-in-the-loop)
host/vibmon_host/ni/      NI test station: DAQmx reference + shaker drive, FlexLogger automation, sweep + report
ni/                       test-station setup guide and sweep profiles
.github/workflows/ci.yml  unit tests, simulator, Python tests, firmware build with artifacts
```

## Design notes

* **Why a watermark interrupt instead of polling at 800 Hz:** the CPU wakes 50 times a second instead of 800,
  and one SPI burst drains 16 samples.
* **Why INT1 is edge-triggered plus a 10 ms timeout:** INT1 stays high while the FIFO is above the watermark,
  so samples that arrive during a drain don't make a new edge. The timeout drains them; the 40 ms FIFO depth
  means nothing is lost.
* **Why queues never block producers:** if the DSP falls behind, samples are counted as dropped and reported
  in STATUS instead of stalling the sensor task.
* **Interrupt priorities:** EXTI0 = 6 and DMA1 Stream6 = 7, both at or below `configMAX_SYSCALL_INTERRUPT_PRIORITY` (5),
  as FreeRTOS requires for `FromISR` calls.
