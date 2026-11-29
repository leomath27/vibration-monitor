/* Vibration monitor firmware: NUCLEO-F446RE + ADXL345, FreeRTOS.
 *
 *  EXTI0 ISR (ADXL345 FIFO watermark)
 *      | task notification
 *  SensorTask  (prio 3)  drains the sensor FIFO over SPI, 16 samples per IRQ
 *      | blockQ (sample blocks)
 *  DspTask     (prio 2)  256-point window -> RMS, FFT peak, alarm; drives LED
 *      | resultQ
 *  CommsTask   (prio 1)  framed telemetry over UART via DMA, 1 Hz status     */
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "board.h"
#include "adxl345.h"
#include "vibmon.h"
#include "protocol.h"

#define WATERMARK        16u
#define BLOCK_MAX        ADXL345_FIFO_DEPTH
/* INT1 is level-high while the FIFO is above the watermark, so if samples arrive
 * during a drain no new rising edge occurs. Poll every 10 ms (8 samples) as a
 * backstop; the 32-entry FIFO holds 40 ms, so nothing is lost. */
#define SENSOR_TIMEOUT   pdMS_TO_TICKS(10)
#define STATUS_PERIOD    pdMS_TO_TICKS(1000)

typedef struct {
    uint8_t n;
    int16_t z[BLOCK_MAX];
} sample_block_t;

typedef struct {
    vibmon_result_t r;
    uint32_t dsp_cycles;
} result_msg_t;

enum { ERR_SENSOR_NOT_FOUND = 1, ERR_SENSOR_BUS = 2 };

static adxl345_t g_sensor;
static vibmon_t g_vm;                        /* ~5 KB: kept off the task stacks */
static QueueHandle_t g_blockQ, g_resultQ;
static TaskHandle_t g_sensorTask, g_dspTask, g_commsTask;

static volatile uint32_t g_samples, g_dropped;

/* ---- ISR hooks called from board.c ------------------------------------ */
void sensor_irq_handler(void)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(g_sensorTask, &woken);
    portYIELD_FROM_ISR(woken);
}

void uart2_tx_done_isr(void)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(g_commsTask, &woken);
    portYIELD_FROM_ISR(woken);
}

/* ---- Tasks ------------------------------------------------------------- */
static void SensorTask(void *arg)
{
    (void)arg;
    adxl345_sample_t buf[BLOCK_MAX];
    for (;;) {
        ulTaskNotifyTake(pdTRUE, SENSOR_TIMEOUT);

        int overrun = 0;
        if (adxl345_check_overrun(&g_sensor, &overrun) == ADXL345_OK && overrun) {
            g_dropped += ADXL345_FIFO_DEPTH;  /* at least one FIFO's worth was lost */
        }
        size_t n = 0;
        if (adxl345_read_fifo(&g_sensor, buf, BLOCK_MAX, &n) != ADXL345_OK || n == 0) {
            continue;
        }
        sample_block_t blk = { .n = (uint8_t)n };
        for (size_t i = 0; i < n; i++) blk.z[i] = buf[i].z;
        g_samples += n;
        if (xQueueSend(g_blockQ, &blk, 0) != pdPASS) {
            g_dropped += n;                   /* DSP fell behind: count, never block */
        }
    }
}

static void DspTask(void *arg)
{
    (void)arg;
    sample_block_t blk;
    for (;;) {
        xQueueReceive(g_blockQ, &blk, portMAX_DELAY);
        for (uint8_t i = 0; i < blk.n; i++) {
            result_msg_t m;
            uint32_t t0 = cycles_now();
            if (vibmon_push(&g_vm, adxl345_to_mg(blk.z[i]), &m.r)) {
                m.dsp_cycles = cycles_now() - t0;
                led_set(m.r.alarm);
                xQueueSend(g_resultQ, &m, 0);
            }
        }
    }
}

static void send_frame(const uint8_t *frame, size_t len)
{
    uart2_write_dma(frame, len);
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));   /* 27 bytes @ 115200 = 2.3 ms */
}

static uint16_t lowest_stack_free(void)
{
    UBaseType_t a = uxTaskGetStackHighWaterMark(g_sensorTask);
    UBaseType_t b = uxTaskGetStackHighWaterMark(g_dspTask);
    UBaseType_t c = uxTaskGetStackHighWaterMark(NULL);
    UBaseType_t m = a < b ? a : b;
    return (uint16_t)(m < c ? m : c);
}

static void CommsTask(void *arg)
{
    (void)arg;
    static uint8_t frame[PROTO_MAX_FRAME];      /* DMA source must outlive the call */
    TickType_t next_status = xTaskGetTickCount() + STATUS_PERIOD;
    uint32_t last_total = portGET_RUN_TIME_COUNTER_VALUE();
    uint32_t last_idle = ulTaskGetIdleRunTimeCounter();

    for (;;) {
        TickType_t now = xTaskGetTickCount();
        TickType_t wait = (next_status > now) ? next_status - now : 0;
        result_msg_t m;
        if (xQueueReceive(g_resultQ, &m, wait) == pdPASS) {
            msg_result_t out = { m.r.seq, m.r.rms_mg, m.r.peak_hz, m.r.peak_mg, m.r.alarm,
                                 m.dsp_cycles / (SYSCLK_HZ / 1000000u) };
            send_frame(frame, proto_encode_result(&out, frame, sizeof frame));
        }
        if (xTaskGetTickCount() >= next_status) {
            next_status += STATUS_PERIOD;
            uint32_t total = portGET_RUN_TIME_COUNTER_VALUE(), idle = ulTaskGetIdleRunTimeCounter();
            uint32_t dt = total - last_total, di = idle - last_idle;   /* wrap-safe */
            last_total = total; last_idle = idle;
            msg_status_t s = {
                .uptime_ms = xTaskGetTickCount() * portTICK_PERIOD_MS,
                .cpu_load_x10 = (uint16_t)(dt ? 1000u - (uint32_t)((uint64_t)di * 1000u / dt) : 0u),
                .samples = g_samples,
                .dropped = g_dropped,
                .stack_free = lowest_stack_free(),
            };
            send_frame(frame, proto_encode_status(&s, frame, sizeof frame));
        }
    }
}

/* ---- Start-up ---------------------------------------------------------- */
static void fatal(uint8_t code)
{
    uint8_t frame[PROTO_MAX_FRAME];
    msg_error_t e = { code };
    for (;;) {                                   /* report + fast blink until reset */
        uart2_write_blocking(frame, proto_encode_error(&e, frame, sizeof frame));
        for (int i = 0; i < 6; i++) {
            led_set(i & 1);
            for (volatile uint32_t d = 0; d < 1000000u; d++) {}
        }
    }
}

int main(void)
{
    clock_init();
    led_init();
    uart2_init();
    spi2_init();

    adxl345_bus_t bus = { spi2_xfer, NULL };
    adxl345_status_t st = adxl345_init(&g_sensor, bus, WATERMARK);
    if (st != ADXL345_OK) {
        fatal(st == ADXL345_ERR_DEVID ? ERR_SENSOR_NOT_FOUND : ERR_SENSOR_BUS);
    }
    vibmon_init(&g_vm, (vibmon_alarm_cfg_t){ .on_mg = 150.0f, .off_mg = 100.0f, .count = 3 });

    g_blockQ = xQueueCreate(8, sizeof(sample_block_t));
    g_resultQ = xQueueCreate(4, sizeof(result_msg_t));
    configASSERT(g_blockQ && g_resultQ);

    BaseType_t ok = pdPASS;
    ok &= xTaskCreate(SensorTask, "sensor", 384, NULL, 3, &g_sensorTask);
    ok &= xTaskCreate(DspTask,    "dsp",    384, NULL, 2, &g_dspTask);
    ok &= xTaskCreate(CommsTask,  "comms",  384, NULL, 1, &g_commsTask);
    configASSERT(ok == pdPASS);

    sensor_irq_init();                           /* only after the task handle exists */
    vTaskStartScheduler();
    for (;;) {}
}

/* ---- FreeRTOS hooks: fail loudly ------------------------------------- */
void vApplicationStackOverflowHook(TaskHandle_t t, char *name)
{
    (void)t; (void)name;
    __disable_irq();
    led_set(1);
    for (;;) {}
}

void vApplicationMallocFailedHook(void)
{
    __disable_irq();
    led_set(1);
    for (;;) {}
}

void vAssertCalled(const char *file, int line)
{
    (void)file; (void)line;
    __disable_irq();
    led_set(1);
    for (;;) {}
}
