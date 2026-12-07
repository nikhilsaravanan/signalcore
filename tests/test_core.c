#include "signalcore/signalcore.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                           \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
static unsigned tests;
static void ownership(void) {
    sc_pool p;
    CHECK(!sc_pool_init(&p, 0));
    CHECK(!sc_pool_init(&p, 255));
    CHECK(sc_pool_init(&p, 32));
    CHECK(sc_pool_take(&p) == NULL);
    for (int i = 0; i < 32; i++)
        CHECK(sc_pool_push(&p, (int16_t)i, false) == (i == 31));
    sc_frame *a = sc_pool_take(&p);
    CHECK(a && a->owner == SC_PROCESSING);
    for (int i = 0; i < 32; i++)
        sc_pool_push(&p, 55, false);
    sc_frame *b = sc_pool_take(&p);
    CHECK(b && a != b);
    for (int i = 0; i < 96; i++)
        sc_pool_push(&p, 99, true);
    CHECK(p.overruns == 3);
    CHECK(a->samples[0] == 0 && b->samples[0] == 55);
    CHECK(!sc_pool_release(&p, NULL));
    CHECK(sc_pool_release(&p, a));
    CHECK(!sc_pool_release(&p, a));
    for (int i = 0; i < 32; i++)
        sc_pool_push(&p, 77, true);
    a = sc_pool_take(&p);
    CHECK(a && a->sequence == 5 && a->first_sample == 160 && a->clipped == 32);
    CHECK(sc_pool_release(&p, a));
    CHECK(sc_pool_release(&p, b));
    tests++;
}
static void source(void) {
    sc_source a, b;
    bool clip = false;
    CHECK(!sc_valid_config(0, 256));
    CHECK(!sc_valid_config(4096, 3));
    CHECK(!sc_source_init(&a, 0, 256, .5f, 0, 0, 0, 0, 1));
    CHECK(!sc_source_init(&a, 4096, NAN, .5f, 0, 0, 0, 0, 1));
    CHECK(sc_source_init(&a, 4096, 256, .5f, 0, 0, .1f, .01f, 1));
    b = a;
    for (int i = 0; i < 1024; i++) {
        bool cb;
        CHECK(sc_source_next(&a, &clip) == sc_source_next(&b, &cb));
        CHECK(clip == cb);
    }
    CHECK(sc_source_init(&a, 4096, 256, 1.5f, 0, 0, 0, 0, 1));
    int clips = 0;
    for (int i = 0; i < 256; i++) {
        sc_source_next(&a, &clip);
        clips += clip;
    }
    CHECK(clips > 0);
    tests++;
}
static void dsp(void) {
    int16_t x[256];
    sc_metrics m;
    sc_trigger t = {false, 0, 100};
    sc_source s;
    CHECK(sc_source_init(&s, 4096, 256, .5f, 512, .1f, .1f, 0, 1));
    for (int i = 0; i < 256; i++) {
        bool c;
        x[i] = sc_source_next(&s, &c);
    }
    CHECK(sc_analyze(x, 256, 4096, &t, &m));
    CHECK(fabsf(m.dominant_hz - 256) < .01f);
    CHECK(fabsf(m.rms - sqrtf(.26f / 2)) < .0002f);
    CHECK(fabsf(m.dc - .1f) < .0001f);
    CHECK(fabsf(m.spectrum[16] - .5f) < .001f);
    /* Capture starts above threshold: first edge has no preceding low. */
    CHECK(m.triggers == 15);
    CHECK(!sc_analyze(x, 255, 4096, &t, &m));
    memset(x, 0, sizeof x);
    CHECK(sc_analyze(x, 256, 4096, NULL, &m));
    CHECK(m.rms == 0 && m.dominant_hz == 0);
    for (int i = 0; i < 256; i++)
        x[i] = 1234;
    CHECK(sc_analyze(x, 256, 4096, NULL, &m));
    CHECK(m.rms == 0 && m.peak_to_peak == 0 && m.dominant_hz == 0);
    tests++;
}
static void nyquist(void) {
    int16_t x[256];
    sc_metrics m;
    for (uint16_t n = 32; n <= 256; n *= 2) {
        for (unsigned i = 0; i < n; i++)
            x[i] = (i % 2) ? -16384 : 16384;
        CHECK(sc_analyze(x, n, 4096, NULL, &m));
        CHECK(m.dominant_hz == 2048);
        CHECK(fabsf(m.spectrum[n / 2] - .5f) < .0001f);
    }
    tests++;
}
static void trigger_boundary(void) {
    int16_t x[32];
    sc_metrics m;
    sc_trigger t = {false, 100, 20};
    for (int i = 0; i < 32; i++)
        x[i] = 50;
    CHECK(sc_analyze(x, 32, 4096, &t, &m));
    CHECK(m.triggers == 0 && t.armed);
    for (int i = 0; i < 32; i++)
        x[i] = 110;
    CHECK(sc_analyze(x, 32, 4096, &t, &m));
    CHECK(m.triggers == 1);
    CHECK(sc_analyze(x, 32, 4096, &t, &m));
    CHECK(m.triggers == 0);
    tests++;
}
static void protocol(void) {
    CHECK(sc_crc16((const uint8_t *)"123456789", 9) == 0x29b1);
    sc_frame f = {0};
    sc_metrics m = {0};
    uint8_t bytes[SC_MAX_PACKET];
    f.sequence = 0x12345678;
    f.samples[0] = -32768;
    m.rms = .5f;
    CHECK(sc_encode(bytes, 10, &f, 256, 4096, 0, &m) == 0);
    CHECK(sc_encode(bytes, sizeof bytes, &f, 256, 4096, 7, &m) == 566);
    CHECK(memcmp(bytes, "SCOR", 4) == 0 && bytes[4] == 1 && bytes[8] == 0x78);
    CHECK(bytes[52] == 0 && bytes[53] == 0x80);
    CHECK(sc_crc16(bytes, 564) == (uint16_t)(bytes[564] | bytes[565] << 8));
    tests++;
}
int main(void) {
    ownership();
    source();
    dsp();
    nyquist();
    trigger_boundary();
    protocol();
    printf("%u C test groups passed\n", tests);
    return 0;
}
