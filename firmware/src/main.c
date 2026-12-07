#include "signalcore/signalcore.h"
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#define RATE CONFIG_SC_SAMPLE_RATE
#define SIZE CONFIG_SC_FRAME_SIZE
BUILD_ASSERT(SIZE >= 32 && SIZE <= 256 && (SIZE & (SIZE - 1)) == 0);
BUILD_ASSERT(CONFIG_SYS_CLOCK_TICKS_PER_SEC >= RATE,
             "Increase kernel tick rate to support requested sample rate");
static sc_pool pool;
static sc_source source;
static struct k_spinlock pool_lock;
K_SEM_DEFINE(ready, 0, 1);
struct wire_packet {
    uint16_t length;
    uint8_t bytes[SC_MAX_PACKET];
};
K_MSGQ_DEFINE(telemetry_queue, sizeof(struct wire_packet), 4, 4);
/* Debugger-visible diagnostics, never text on the binary UART. */
atomic_t telemetry_drops;
uint32_t dsp_max_cycles;
static const struct device *uart = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static void acquire(struct k_timer *timer) {
    ARG_UNUSED(timer);
    bool clipped;
    int16_t sample = sc_source_next(&source, &clipped);
    k_spinlock_key_t key = k_spin_lock(&pool_lock);
    bool complete = sc_pool_push(&pool, sample, clipped);
    k_spin_unlock(&pool_lock, key);
    if (complete)
        k_sem_give(&ready);
}
K_TIMER_DEFINE(sample_timer, acquire, NULL);
static void processing(void *a, void *b, void *c) {
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    sc_trigger trigger = {false, 0, 100};
    uint32_t expected = 0;
    /* Do not race initialization in main. Wait for the first completed frame. */
    k_sem_take(&ready, K_FOREVER);
    if (IS_ENABLED(CONFIG_SC_FAULTS))
        k_sleep(K_MSEC(250));
    for (;;) {
        sc_frame *frame;
        uint32_t overruns;
        k_spinlock_key_t key = k_spin_lock(&pool_lock);
        frame = sc_pool_take(&pool);
        overruns = pool.overruns;
        k_spin_unlock(&pool_lock, key);
        if (!frame) {
            k_sem_take(&ready, K_FOREVER);
            continue;
        }
        if (frame->first_sample != expected)
            trigger.armed = false;
        expected = frame->first_sample + SIZE;
        sc_metrics metrics;
        struct wire_packet packet;
        uint32_t start = k_cycle_get_32();
        sc_analyze(frame->samples, SIZE, RATE, &trigger, &metrics);
        uint32_t cycles = k_cycle_get_32() - start;
        if (cycles > dsp_max_cycles)
            dsp_max_cycles = cycles;
        packet.length = (uint16_t)sc_encode(packet.bytes, sizeof packet.bytes, frame, SIZE, RATE,
                                            overruns, &metrics);
        uint32_t sequence = frame->sequence;
        key = k_spin_lock(&pool_lock);
        sc_pool_release(&pool, frame);
        k_spin_unlock(&pool_lock, key);
        if (IS_ENABLED(CONFIG_SC_FAULTS) && sequence == 8)
            continue;
        if (IS_ENABLED(CONFIG_SC_FAULTS) && sequence == 6)
            packet.bytes[60] ^= 0x80;
        if (k_msgq_put(&telemetry_queue, &packet, K_NO_WAIT))
            atomic_inc(&telemetry_drops);
    }
}
static void transmit(void *a, void *b, void *c) {
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    uint32_t count = 0;
    for (;;) {
        struct wire_packet packet;
        k_msgq_get(&telemetry_queue, &packet, K_FOREVER);
        for (unsigned i = 0; i < packet.length; i++)
            uart_poll_out(uart, packet.bytes[i]);
        count++;
        if (CONFIG_SC_FRAME_LIMIT && count >= CONFIG_SC_FRAME_LIMIT) {
            k_timer_stop(&sample_timer);
            k_sleep(K_FOREVER);
        }
    }
}
K_THREAD_DEFINE(process_thread, 8192, processing, NULL, NULL, NULL, 3, 0, 0);
K_THREAD_DEFINE(telemetry_thread, 2048, transmit, NULL, NULL, NULL, 5, 0, 0);
int main(void) {
    if (!device_is_ready(uart))
        return 1;
    sc_pool_init(&pool, SIZE);
    sc_source_init(&source, RATE, 256, IS_ENABLED(CONFIG_SC_FAULTS) ? 1.4f : .5f, 0, 0, .1f, 0, 1);
    const uint32_t ticks = (CONFIG_SYS_CLOCK_TICKS_PER_SEC + RATE - 1) / RATE;
    k_timer_start(&sample_timer, K_TICKS(ticks), K_TICKS(ticks));
    return 0;
}
