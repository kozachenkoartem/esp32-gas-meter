#include "gas_record.h"
#include "gas_math.h"

#include <string.h>

enum {
    kVersion = 1,
    kBaselineOffset = 8,
    kCountOffset = 16,
    kScaleOffset = 24,
    kRevisionOffset = 32,
    kEpochOffset = 40,
    kOperationOffset = 56,
    kPreviousEpochOffset = 72,
    kPreviousTotalOffset = 88,
    kPreviousCountOffset = 96,
    kCutoffOffset = 104,
    kCorrectionBootOffset = 112,
    kReservedOffset = 128,
    kChecksumOffset = GAS_RECORD_BYTES - 4,
};

static bool nonzero_id(const uint8_t id[GAS_ID_BYTES])
{
    if (!id) return false;
    for (size_t i = 0; i < GAS_ID_BYTES; ++i)
        if (id[i]) return true;
    return false;
}

static void put_integer(uint8_t *bytes, uint64_t value, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        bytes[i] = (uint8_t)value;
        value >>= 8;
    }
}

static uint64_t get_integer(const uint8_t *bytes, size_t count)
{
    uint64_t value = 0;
    for (size_t i = 0; i < count; ++i) value |= (uint64_t)bytes[i] << (8 * i);
    return value;
}

static uint32_t checksum(const uint8_t *bytes, size_t size)
{
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *bytes++;
        for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1)));
    }
    return ~crc;
}

bool gas_record_valid(const gas_record_t *record)
{
    uint64_t total = 0;
    if (!record || !record->revision || !nonzero_id(record->epoch) || !nonzero_id(record->operation) ||
        !gas_total_ml(record->baseline_ml, record->pulse_count, record->ml_per_pulse, &total)) return false;
    if (record->revision == 1)
        return !nonzero_id(record->previous_epoch) && !record->previous_total_ml &&
               !record->previous_pulse_count && !record->cutoff_uptime_us && !nonzero_id(record->correction_boot);
    return nonzero_id(record->previous_epoch) && memcmp(record->epoch, record->previous_epoch, GAS_ID_BYTES) != 0 &&
           nonzero_id(record->correction_boot) && record->previous_pulse_count <= record->previous_total_ml / record->ml_per_pulse;
}

bool gas_record_commission(gas_record_t *record, uint64_t baseline_ml, uint64_t ml_per_pulse,
                           const uint8_t epoch[GAS_ID_BYTES], const uint8_t operation[GAS_ID_BYTES])
{
    if (!record || !ml_per_pulse || !nonzero_id(epoch) || !nonzero_id(operation)) return false;
    gas_record_t next = {.baseline_ml = baseline_ml, .ml_per_pulse = ml_per_pulse, .revision = 1};
    memcpy(next.epoch, epoch, GAS_ID_BYTES);
    memcpy(next.operation, operation, GAS_ID_BYTES);
    if (!gas_record_valid(&next)) return false;
    *record = next;
    return true;
}

bool gas_record_pulse(gas_record_t *record)
{
    uint64_t total = 0;
    if (!gas_record_valid(record) || record->pulse_count == UINT64_MAX ||
        !gas_total_ml(record->baseline_ml, record->pulse_count + 1, record->ml_per_pulse, &total)) return false;
    ++record->pulse_count;
    return true;
}

gas_correction_result_t gas_record_correct(gas_record_t *record, uint64_t expected_revision,
    const uint8_t expected_epoch[GAS_ID_BYTES], const uint8_t operation[GAS_ID_BYTES],
    const uint8_t new_epoch[GAS_ID_BYTES], const uint8_t origin_boot[GAS_ID_BYTES],
    uint64_t baseline_ml, uint64_t cutoff_uptime_us)
{
    if (!gas_record_valid(record) || !nonzero_id(expected_epoch) || !nonzero_id(operation) ||
        !nonzero_id(new_epoch) || !nonzero_id(origin_boot))
        return GAS_CORRECTION_INVALID;
    if (!memcmp(record->operation, operation, GAS_ID_BYTES)) {
        if (record->revision > 1 && expected_revision == record->revision - 1 &&
            !memcmp(expected_epoch, record->previous_epoch, GAS_ID_BYTES) &&
            !memcmp(new_epoch, record->epoch, GAS_ID_BYTES) && !memcmp(origin_boot, record->correction_boot, GAS_ID_BYTES) &&
            baseline_ml == record->baseline_ml &&
            cutoff_uptime_us == record->cutoff_uptime_us)
            return GAS_CORRECTION_REPLAY;
        return GAS_CORRECTION_CONFLICT;
    }
    if (record->revision != expected_revision || memcmp(record->epoch, expected_epoch, GAS_ID_BYTES))
        return GAS_CORRECTION_CONFLICT;
    if (record->revision == UINT64_MAX || !memcmp(record->epoch, new_epoch, GAS_ID_BYTES))
        return GAS_CORRECTION_INVALID;
    uint64_t previous_total = 0;
    if (!gas_total_ml(record->baseline_ml, record->pulse_count, record->ml_per_pulse, &previous_total))
        return GAS_CORRECTION_INVALID;
    gas_record_t next = *record;
    memcpy(next.previous_epoch, record->epoch, GAS_ID_BYTES);
    memcpy(next.epoch, new_epoch, GAS_ID_BYTES);
    memcpy(next.operation, operation, GAS_ID_BYTES);
    memcpy(next.correction_boot, origin_boot, GAS_ID_BYTES);
    next.previous_total_ml = previous_total;
    next.previous_pulse_count = record->pulse_count;
    next.cutoff_uptime_us = cutoff_uptime_us;
    next.baseline_ml = baseline_ml;
    next.pulse_count = 0;
    ++next.revision;
    if (!gas_record_valid(&next)) return GAS_CORRECTION_INVALID;
    *record = next;
    return GAS_CORRECTION_APPLIED;
}

bool gas_record_encode(const gas_record_t *record, uint8_t bytes[GAS_RECORD_BYTES])
{
    if (!bytes || !gas_record_valid(record)) return false;
    memset(bytes, 0, GAS_RECORD_BYTES);
    memcpy(bytes, "GAS1", 4);
    bytes[4] = kVersion;
    put_integer(bytes + kBaselineOffset, record->baseline_ml, 8);
    put_integer(bytes + kCountOffset, record->pulse_count, 8);
    put_integer(bytes + kScaleOffset, record->ml_per_pulse, 8);
    put_integer(bytes + kRevisionOffset, record->revision, 8);
    memcpy(bytes + kEpochOffset, record->epoch, GAS_ID_BYTES);
    memcpy(bytes + kOperationOffset, record->operation, GAS_ID_BYTES);
    memcpy(bytes + kPreviousEpochOffset, record->previous_epoch, GAS_ID_BYTES);
    put_integer(bytes + kPreviousTotalOffset, record->previous_total_ml, 8);
    put_integer(bytes + kPreviousCountOffset, record->previous_pulse_count, 8);
    put_integer(bytes + kCutoffOffset, record->cutoff_uptime_us, 8);
    memcpy(bytes + kCorrectionBootOffset, record->correction_boot, GAS_ID_BYTES);
    put_integer(bytes + kChecksumOffset, checksum(bytes, kChecksumOffset), 4);
    return true;
}

bool gas_record_decode(const uint8_t *bytes, size_t size, gas_record_t *record)
{
    if (!bytes || !record || size != GAS_RECORD_BYTES || memcmp(bytes, "GAS1", 4) || bytes[4] != kVersion ||
        bytes[5] || bytes[6] || bytes[7] || get_integer(bytes + kChecksumOffset, 4) != checksum(bytes, kChecksumOffset))
        return false;
    for (size_t i = kReservedOffset; i < kChecksumOffset; ++i)
        if (bytes[i]) return false;
    gas_record_t next = {
        .baseline_ml = get_integer(bytes + kBaselineOffset, 8),
        .pulse_count = get_integer(bytes + kCountOffset, 8),
        .ml_per_pulse = get_integer(bytes + kScaleOffset, 8),
        .revision = get_integer(bytes + kRevisionOffset, 8),
        .previous_total_ml = get_integer(bytes + kPreviousTotalOffset, 8),
        .previous_pulse_count = get_integer(bytes + kPreviousCountOffset, 8),
        .cutoff_uptime_us = get_integer(bytes + kCutoffOffset, 8),
    };
    memcpy(next.epoch, bytes + kEpochOffset, GAS_ID_BYTES);
    memcpy(next.operation, bytes + kOperationOffset, GAS_ID_BYTES);
    memcpy(next.previous_epoch, bytes + kPreviousEpochOffset, GAS_ID_BYTES);
    memcpy(next.correction_boot, bytes + kCorrectionBootOffset, GAS_ID_BYTES);
    if (!gas_record_valid(&next)) return false;
    *record = next;
    return true;
}
