#include "signalcore/signalcore.h"
#include <math.h>
#include <string.h>
bool sc_analyze(const int16_t *samples, uint16_t n, uint32_t rate, sc_trigger *trigger,
                sc_metrics *m) {
    if (!samples || !m || !sc_valid_config(rate, n))
        return false;
    float real[SC_MAX_SAMPLES], imag[SC_MAX_SAMPLES] = {0};
    memset(m, 0, sizeof(*m));
    int16_t lo = 32767, hi = -32768;
    double sum = 0, energy = 0;
    float window_sum = 0;
    for (unsigned i = 0; i < n; i++) {
        sum += samples[i];
        if (samples[i] < lo)
            lo = samples[i];
        if (samples[i] > hi)
            hi = samples[i];
        if (trigger) {
            int32_t low = (int32_t)trigger->threshold - trigger->hysteresis;
            if (trigger->armed && samples[i] >= trigger->threshold) {
                m->triggers++;
                trigger->armed = false;
            } else if (samples[i] < low)
                trigger->armed = true;
        }
    }
    m->dc = (float)(sum / n / 32768.0);
    m->peak_to_peak = ((float)hi - lo) / 32768;
    for (unsigned i = 0; i < n; i++) {
        float x = samples[i] / 32768.0f - m->dc;
        float w = .5f - .5f * cosf((float)(2 * SC_PI * i / (n - 1)));
        energy += (double)x * (double)x;
        window_sum += w;
        real[i] = x * w;
    }
    m->rms = (float)sqrt(energy / n);
    for (unsigned i = 1, j = 0; i < n; i++) {
        unsigned bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float tmp = real[i];
            real[i] = real[j];
            real[j] = tmp;
        }
    }
    for (unsigned len = 2; len <= n; len <<= 1) {
        float angle = (float)(-2 * SC_PI / len), wr = cosf(angle), wi = sinf(angle);
        for (unsigned start = 0; start < n; start += len) {
            float ur = 1, ui = 0;
            for (unsigned j = 0; j < len / 2; j++) {
                unsigned a = start + j, b = a + len / 2;
                float vr = real[b] * ur - imag[b] * ui, vi = real[b] * ui + imag[b] * ur;
                real[b] = real[a] - vr;
                imag[b] = imag[a] - vi;
                real[a] += vr;
                imag[a] += vi;
                float next = ur * wr - ui * wi;
                ui = ur * wi + ui * wr;
                ur = next;
            }
        }
    }
    float largest = 0;
    for (unsigned i = 0; i <= n / 2; i++) {
        float scale = (i == 0 || i == n / 2) ? 1.0f : 2.0f;
        float magnitude = hypotf(real[i], imag[i]);
        m->spectrum[i] = magnitude * scale / window_sum;
        if (i > 0 && magnitude > largest) {
            largest = magnitude;
            m->dominant_hz = (float)i * rate / n;
        }
    }
    return true;
}
