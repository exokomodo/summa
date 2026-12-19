#define SUMMA_MSGPACK_IMPLEMENTATION
#include <summa/msgpack/msgpack.h>

#include <stdio.h>

int main(void) {
    static const uint8_t PAYLOAD[] = {0xdeu, 0xadu, 0xbeu, 0xefu};

    SummaMsgpackValue msg = summa_msgpack_map();
    SummaMsgpackValue k = {0}, v = {0};

    summa_msgpack_cstr("device", &k);
    summa_msgpack_cstr("sensor-01", &v);
    summa_msgpack_map_set(&msg, k, v);

    summa_msgpack_cstr("ts", &k);
    summa_msgpack_timestamp(1700000000LL, 250000000u, &v);
    summa_msgpack_map_set(&msg, k, v);

    summa_msgpack_cstr("raw", &k);
    summa_msgpack_bin(PAYLOAD, sizeof(PAYLOAD), &v);
    summa_msgpack_map_set(&msg, k, v);

    SummaMsgpackValue temps = summa_msgpack_array();
    summa_msgpack_array_push(&temps, summa_msgpack_float64(21.5));
    summa_msgpack_array_push(&temps, summa_msgpack_float64(22.0));
    summa_msgpack_cstr("temps", &k);
    summa_msgpack_map_set(&msg, k, temps);

    SummaMsgpackBuffer buf = {0};
    if (summa_msgpack_encode(&msg, &buf) != SUMMA_MSGPACK_OK) {
        summa_msgpack_value_free(&msg);
        return 1;
    }
    printf("encoded %zu bytes, valid=%s\n", buf.len, summa_msgpack_validate(buf.data, buf.len) ? "true" : "false");

    SummaMsgpackValue decoded = {0};
    if (summa_msgpack_decode(buf.data, buf.len, &decoded, nullptr) == SUMMA_MSGPACK_OK) {
        const SummaMsgpackValue* dev = summa_msgpack_map_get_cstr(&decoded, "device");
        const SummaMsgpackValue* ts  = summa_msgpack_map_get_cstr(&decoded, "ts");
        if (dev && ts) {
            printf("device=%s ts=%lld.%09u equal=%s\n",
                   dev->as.str.data,
                   (long long)ts->as.timestamp.seconds,
                   ts->as.timestamp.nanoseconds,
                   summa_msgpack_value_equal(&msg, &decoded) ? "true" : "false");
        }
        summa_msgpack_value_free(&decoded);
    }

    summa_msgpack_buffer_free(&buf);
    summa_msgpack_value_free(&msg);
    return 0;
}
