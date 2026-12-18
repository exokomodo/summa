#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_UUID_IMPLEMENTATION
#include <summa/uuid/uuid.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    char uuid_buf[SUMMA_UUID_STR_BUF_SIZE];
    char ulid_buf[SUMMA_ULID_STR_BUF_SIZE];

    SummaUuid v4 = {0};
    if (summa_uuid_v4(&v4) && summa_uuid_format(v4, uuid_buf, sizeof(uuid_buf)) > 0u)
        printf("UUIDv4 : %s\n", uuid_buf);

    SummaUuid v5 = {0};
    if (summa_uuid_v5(SUMMA_UUID_NS_DNS, "www.example.com", 15u, &v5) &&
        summa_uuid_format(v5, uuid_buf, sizeof(uuid_buf)) > 0u) {
        printf("UUIDv5 : %s\n", uuid_buf);
    }

    SummaUuid v7    = {0};
    int64_t   v7_ms = 0;
    if (summa_uuid_v7(&v7) && summa_uuid_v7_timestamp_ms(v7, &v7_ms) &&
        summa_uuid_format(v7, uuid_buf, sizeof(uuid_buf)) > 0u) {
        printf("UUIDv7 : %s (ts=%lld ms)\n", uuid_buf, (long long)v7_ms);
    }

    SummaUlid ul = {0};
    if (summa_ulid_new(&ul) && summa_ulid_format(ul, ulid_buf, sizeof(ulid_buf)) > 0u) {
        summa_uuid_format(summa_ulid_to_uuid(ul), uuid_buf, sizeof(uuid_buf));
        printf("ULID   : %s (ts=%lld ms, uuid=%s)\n", ulid_buf, (long long)summa_ulid_timestamp_ms(ul), uuid_buf);
    }
    return 0;
}
