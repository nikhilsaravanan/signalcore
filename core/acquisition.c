#include "signalcore/signalcore.h"
#include <math.h>
#include <string.h>
bool sc_valid_config(uint32_t rate, uint16_t size) {
    return rate > 0 && rate <= 1000000 && size >= 32 && size <= SC_MAX_SAMPLES &&
           (size & (size - 1)) == 0;
}
bool sc_pool_init(sc_pool *pool, uint16_t size) {
    if (!pool || !sc_valid_config(SC_DEFAULT_RATE, size))
        return false;
    memset(pool, 0, sizeof(*pool));
    pool->size = size;
    pool->active = -1;
    return true;
}
bool sc_pool_push(sc_pool *pool, int16_t sample, bool clipped) {
    if (pool->offset == 0) {
        pool->active = -1;
        for (int i = 0; i < 2; i++)
            if (pool->frames[i].owner == SC_FREE) {
                pool->active = i;
                break;
            }
        if (pool->active < 0)
            pool->overruns++;
        else {
            sc_frame *f = &pool->frames[pool->active];
            f->owner = SC_FILLING;
            f->sequence = pool->sequence;
            f->first_sample = pool->sample_index;
            f->clipped = 0;
        }
    }
    if (pool->active >= 0) {
        sc_frame *f = &pool->frames[pool->active];
        f->samples[pool->offset] = sample;
        f->clipped += clipped;
    }
    pool->sample_index++;
    pool->offset++;
    if (pool->offset == pool->size) {
        pool->offset = 0;
        pool->sequence++;
        if (pool->active >= 0) {
            pool->frames[pool->active].owner = SC_READY;
            return true;
        }
    }
    return false;
}
sc_frame *sc_pool_take(sc_pool *pool) {
    sc_frame *selected = NULL;
    for (int i = 0; i < 2; i++)
        if (pool->frames[i].owner == SC_READY) {
            sc_frame *f = &pool->frames[i];
            if (!selected || (uint32_t)(pool->sequence - f->sequence) >
                                 (uint32_t)(pool->sequence - selected->sequence))
                selected = f;
        }
    if (selected)
        selected->owner = SC_PROCESSING;
    return selected;
}
bool sc_pool_release(sc_pool *pool, sc_frame *frame) {
    if ((frame != &pool->frames[0] && frame != &pool->frames[1]) || frame->owner != SC_PROCESSING)
        return false;
    frame->owner = SC_FREE;
    return true;
}
bool sc_source_init(sc_source *s, uint32_t rate, float f1, float a1, float f2, float a2, float dc,
                    float noise, uint32_t seed) {
    if (!s || !sc_valid_config(rate, 32) || !isfinite(f1) || !isfinite(f2) || !isfinite(a1) ||
        !isfinite(a2) || !isfinite(dc) || !isfinite(noise) || f1 < 0 || f2 < 0 ||
        f1 >= rate * .5f || f2 >= rate * .5f || fabsf(a1) > 4 || fabsf(a2) > 4 || fabsf(dc) > 4 ||
        noise < 0 || noise > 4)
        return false;
    memset(s, 0, sizeof(*s));
    s->step[0] = (uint32_t)((double)f1 / rate * 4294967296.0);
    s->step[1] = (uint32_t)((double)f2 / rate * 4294967296.0);
    s->amplitude[0] = (int32_t)lroundf(a1 * 32768);
    s->amplitude[1] = (int32_t)lroundf(a2 * 32768);
    s->dc = (int32_t)lroundf(dc * 32768);
    s->noise = (int32_t)lroundf(noise * 32768);
    s->rng = seed ? seed : 1;
    for (unsigned i = 0; i < 1024; i++)
        s->sine[i] = (int16_t)lround(32767 * sin(2 * SC_PI * i / 1024));
    return true;
}
int16_t sc_source_next(sc_source *s, bool *clipped) {
    int64_t value = s->dc;
    for (int i = 0; i < 2; i++) {
        value += (int64_t)s->amplitude[i] * s->sine[s->phase[i] >> 22] / 32768;
        s->phase[i] += s->step[i];
    }
    s->rng ^= s->rng << 13;
    s->rng ^= s->rng >> 17;
    s->rng ^= s->rng << 5;
    value += (int64_t)((int32_t)(s->rng & 65535) - 32768) * s->noise / 32768;
    *clipped = value > 32767 || value < -32768;
    if (value > 32767)
        value = 32767;
    if (value < -32768)
        value = -32768;
    return (int16_t)value;
}
