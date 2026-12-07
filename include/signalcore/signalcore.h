#ifndef SIGNALCORE_H
#define SIGNALCORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define SC_MAX_SAMPLES 256u
#define SC_DEFAULT_RATE 4096u
#define SC_MAX_PACKET (54u + 2u * SC_MAX_SAMPLES)
#define SC_PI 3.14159265358979323846
/* Caller serializes pool access. Zephyr wraps every operation in a spinlock. */
typedef enum { SC_FREE, SC_FILLING, SC_READY, SC_PROCESSING } sc_owner;
typedef struct {
    int16_t samples[SC_MAX_SAMPLES];
    sc_owner owner;
    uint32_t sequence, first_sample, clipped;
} sc_frame;
typedef struct {
    sc_frame frames[2];
    uint16_t size, offset;
    int active;
    uint32_t sample_index, sequence, overruns;
} sc_pool;
typedef struct {
    uint32_t phase[2], step[2], rng;
    int32_t amplitude[2], dc, noise;
    int16_t sine[1024];
} sc_source;
typedef struct { bool armed; int16_t threshold; uint16_t hysteresis; } sc_trigger;
typedef struct {
    float dc, rms, peak_to_peak, dominant_hz;
    float spectrum[SC_MAX_SAMPLES / 2 + 1];
    uint32_t triggers;
} sc_metrics;
bool sc_valid_config(uint32_t rate, uint16_t size);
bool sc_pool_init(sc_pool *pool, uint16_t size);
bool sc_pool_push(sc_pool *pool, int16_t sample, bool clipped);
sc_frame *sc_pool_take(sc_pool *pool);
bool sc_pool_release(sc_pool *pool, sc_frame *frame);
bool sc_source_init(sc_source *source, uint32_t rate, float f1, float a1,
                    float f2, float a2, float dc, float noise, uint32_t seed);
int16_t sc_source_next(sc_source *source, bool *clipped);
bool sc_analyze(const int16_t *samples, uint16_t size, uint32_t rate,
                sc_trigger *trigger, sc_metrics *metrics);
uint16_t sc_crc16(const uint8_t *data, size_t size);
size_t sc_encode(uint8_t *out, size_t capacity, const sc_frame *frame,
                 uint16_t size, uint32_t rate, uint32_t overruns,
                 const sc_metrics *metrics);
#endif
