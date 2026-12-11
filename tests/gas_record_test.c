#include "gas_record.h"
#include "gas_math.h"

#include <assert.h>
#include <string.h>

static void rewrite_checksum(uint8_t bytes[GAS_RECORD_BYTES])
{
    enum { checksum_offset = GAS_RECORD_BYTES - 4 };
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < checksum_offset; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1)));
    }
    crc = ~crc;
    for (size_t i = 0; i < 4; ++i) bytes[checksum_offset + i] = (uint8_t)(crc >> (8 * i));
}

int main(void)
{
    const uint8_t epoch1[GAS_ID_BYTES] = {1}, epoch2[GAS_ID_BYTES] = {2}, epoch3[GAS_ID_BYTES] = {5};
    const uint8_t op1[GAS_ID_BYTES] = {3}, op2[GAS_ID_BYTES] = {4};
    const uint8_t boot[GAS_ID_BYTES] = {7}, other_boot[GAS_ID_BYTES] = {8};
    const uint8_t zero[GAS_ID_BYTES] = {0};
    gas_record_t record = {0};
    assert(!gas_record_valid(&record));
    assert(!gas_record_commission(&record, 0, 10000, zero, op1));
    assert(gas_record_commission(&record, 123000000, 10000, epoch1, op1));
    assert(gas_record_pulse(&record) && gas_record_pulse(&record));
    uint64_t total = 0;
    assert(gas_total_ml(record.baseline_ml, record.pulse_count, record.ml_per_pulse, &total));
    assert(total == 123020000);

    gas_record_t before = record;
    assert(gas_record_correct(&record, 0, epoch1, op2, epoch2, boot, 130000000, 123456) == GAS_CORRECTION_CONFLICT);
    assert(!memcmp(&record, &before, sizeof(record)));
    assert(gas_record_correct(&record, 1, epoch1, op2, epoch2, boot, 130000000, 123456) == GAS_CORRECTION_APPLIED);
    assert(record.pulse_count == 0 && record.revision == 2 && record.previous_pulse_count == 2);
    assert(record.previous_total_ml == 123020000 && record.cutoff_uptime_us == 123456);
    assert(gas_record_pulse(&record));
    assert(gas_record_correct(&record, 1, epoch1, op2, epoch2, boot, 130000000, 123456) == GAS_CORRECTION_REPLAY);
    assert(record.pulse_count == 1);
    assert(gas_record_correct(&record, 1, epoch1, op2, epoch2, boot, 130000001, 123456) == GAS_CORRECTION_CONFLICT);
    assert(gas_record_correct(&record, 1, epoch1, op2, epoch3, boot, 130000000, 123456) == GAS_CORRECTION_CONFLICT);
    assert(gas_record_correct(&record, 1, epoch1, op2, epoch2, boot, 130000000, 123457) == GAS_CORRECTION_CONFLICT);
    assert(gas_record_correct(&record, 1, epoch1, op2, epoch2, other_boot, 130000000, 123456) == GAS_CORRECTION_CONFLICT);

    gas_record_t invalid = record;
    invalid.previous_total_ml = 0;
    assert(!gas_record_valid(&invalid));
    invalid = record;
    invalid.previous_pulse_count = UINT64_MAX;
    assert(!gas_record_valid(&invalid));

    uint8_t bytes[GAS_RECORD_BYTES];
    gas_record_t restored = {0};
    assert(gas_record_encode(&record, bytes));
    assert(gas_record_decode(bytes, sizeof(bytes), &restored));
    assert(restored.baseline_ml == record.baseline_ml && restored.pulse_count == record.pulse_count &&
           restored.previous_total_ml == record.previous_total_ml && restored.revision == record.revision &&
           !memcmp(restored.epoch, record.epoch, GAS_ID_BYTES) &&
           !memcmp(restored.correction_boot, boot, GAS_ID_BYTES));
    before = restored;
    bytes[10] ^= 1;
    assert(!gas_record_decode(bytes, sizeof(bytes), &restored));
    assert(!memcmp(&restored, &before, sizeof(restored)));
    assert(!gas_record_decode(bytes, sizeof(bytes) - 1, &restored));
    assert(gas_record_encode(&record, bytes));
    memset(bytes + 88, 0, 8);
    rewrite_checksum(bytes);
    assert(!gas_record_decode(bytes, sizeof(bytes), &restored));
    assert(!memcmp(&restored, &before, sizeof(restored)));

    assert(gas_record_commission(&record, UINT64_MAX, 1, epoch1, op1));
    before = record;
    assert(!gas_record_pulse(&record) && !memcmp(&record, &before, sizeof(record)));
}
