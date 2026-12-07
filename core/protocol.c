#include "signalcore/signalcore.h"
#include <float.h>
#include <string.h>
_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24,
               "Protocol needs binary32");
uint16_t sc_crc16(const uint8_t *data, size_t size) {
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}
static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (i * 8));
}
static void putfloat(uint8_t *p, float f) {
    uint32_t bits;
    memcpy(&bits, &f, 4);
    put32(p, bits);
}
size_t sc_encode(uint8_t *out, size_t capacity, const sc_frame *frame, uint16_t size, uint32_t rate,
                 uint32_t overruns, const sc_metrics *m) {
    size_t total = 54u + 2u * size;
    if (!out || !frame || !m || !sc_valid_config(rate, size) || capacity < total)
        return 0;
    memcpy(out, "SCOR", 4);
    out[4] = 1;
    out[5] = 0;
    put16(out + 6, (uint16_t)(36 + 2 * size));
    put32(out + 8, frame->sequence);
    put32(out + 12, rate);
    put16(out + 16, size);
    put16(out + 18, 0);
    put32(out + 20, frame->first_sample);
    put32(out + 24, overruns);
    put32(out + 28, frame->clipped);
    put32(out + 32, m->triggers);
    putfloat(out + 36, m->rms);
    putfloat(out + 40, m->peak_to_peak);
    putfloat(out + 44, m->dominant_hz);
    putfloat(out + 48, m->dc);
    for (unsigned i = 0; i < size; i++)
        put16(out + 52 + 2 * i, (uint16_t)frame->samples[i]);
    put16(out + total - 2, sc_crc16(out, total - 2));
    return total;
}
