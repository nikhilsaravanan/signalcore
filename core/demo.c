#include "signalcore/signalcore.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static bool number(const char *s, uint32_t *out) {
    char *end;
    errno = 0;
    if (!*s || *s == '-')
        return false;
    unsigned long v = strtoul(s, &end, 10);
    if (errno || *end || v > 1000000 || v == 0)
        return false;
    *out = (uint32_t)v;
    return true;
}
int main(int argc, char **argv) {
    uint32_t count = 8, rate = 4096, size = 256;
    bool faults = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--faults")) {
            faults = true;
            continue;
        }
        uint32_t *dest = NULL;
        if (!strcmp(argv[i], "--frames"))
            dest = &count;
        if (!strcmp(argv[i], "--rate"))
            dest = &rate;
        if (!strcmp(argv[i], "--size"))
            dest = &size;
        if (!dest || i + 1 == argc || !number(argv[++i], dest)) {
            fprintf(stderr, "usage: signalcore_demo [--frames N] [--rate HZ] [--size "
                            "32|64|128|256] [--faults]\n");
            return 2;
        }
    }
    if (size > SC_MAX_SAMPLES || !sc_valid_config(rate, (uint16_t)size) || rate <= 512) {
        fprintf(stderr, "Invalid acquisition config (demo tone needs rate > 512)\n");
        return 2;
    }
    static sc_pool pool;
    static sc_source source;
    sc_pool_init(&pool, (uint16_t)size);
    sc_source_init(&source, rate, 256, .5f, 0, 0, .1f, 0, 1);
    sc_trigger trigger = {false, 0, 100};
    uint32_t emitted = 0, processed = 0, expected_sample = 0;
    double total_us = 0, max_us = 0;
    for (uint32_t window = 0; window < count; window++) {
        if (faults && window == 8)
            source.amplitude[0] = (int32_t)(1.4f * 32768);
        for (uint32_t i = 0; i < size; i++) {
            bool c;
            int16_t x = sc_source_next(&source, &c);
            sc_pool_push(&pool, x, c);
        }
        if (faults && window < 3)
            continue;
        sc_frame *f;
        while ((f = sc_pool_take(&pool))) {
            sc_metrics m;
            uint8_t packet[SC_MAX_PACKET];
            if (f->first_sample != expected_sample)
                trigger.armed = false;
            expected_sample = f->first_sample + size;
            clock_t begin = clock();
            sc_analyze(f->samples, (uint16_t)size, rate, &trigger, &m);
            double us = (double)(clock() - begin) * 1000000 / CLOCKS_PER_SEC;
            total_us += us;
            if (us > max_us)
                max_us = us;
            processed++;
            size_t bytes =
                sc_encode(packet, sizeof packet, f, (uint16_t)size, rate, pool.overruns, &m);
            uint32_t seq = f->sequence;
            sc_pool_release(&pool, f);
            if (faults && seq == 6)
                continue;
            if (faults && seq == 4)
                packet[60] ^= 0x80;
            if (fwrite(packet, 1, bytes, stdout) != bytes) {
                perror("telemetry write");
                return 1;
            }
            emitted++;
        }
    }
    if (fflush(stdout)) {
        perror("telemetry flush");
        return 1;
    }
    fprintf(stderr,
            "{\"emitted\":%" PRIu32 ",\"processed\":%" PRIu32 ",\"overruns\":%" PRIu32
            ",\"sample_rate\":%" PRIu32 ",\"frame_size\":%" PRIu32 ","
            "\"virtual_frame_ms\":%.3f,\"dsp_cpu_mean_us\":%.3f,\"dsp_cpu_max_us\":%.3f,\"pool_"
            "bytes\":%zu,\"source_bytes\":%zu,\"metrics_bytes\":%zu}\n",
            emitted, processed, pool.overruns, rate, size, 1000.0 * size / rate,
            processed ? total_us / processed : 0, max_us, sizeof pool, sizeof source,
            sizeof(sc_metrics));
    return 0;
}
