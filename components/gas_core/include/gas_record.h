#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GAS_ID_BYTES = 16, GAS_RECORD_BYTES = 144 };

typedef struct {
    uint64_t baseline_ml;
    uint64_t pulse_count;
    uint64_t ml_per_pulse;
    uint64_t revision;
    uint8_t epoch[GAS_ID_BYTES];
    uint8_t operation[GAS_ID_BYTES];
    uint8_t previous_epoch[GAS_ID_BYTES];
    uint64_t previous_total_ml;
    uint64_t previous_pulse_count;
    uint64_t cutoff_uptime_us;
    uint8_t correction_boot[GAS_ID_BYTES];
} gas_record_t;

typedef enum {
    GAS_CORRECTION_APPLIED,
    GAS_CORRECTION_REPLAY,
    GAS_CORRECTION_CONFLICT,
    GAS_CORRECTION_INVALID,
} gas_correction_result_t;

/* Все операции с одной записью, включая чтение и кодирование, сериализуются вызывающей стороной. */
bool gas_record_valid(const gas_record_t *record);
bool gas_record_commission(gas_record_t *record, uint64_t baseline_ml, uint64_t ml_per_pulse,
                           const uint8_t epoch[GAS_ID_BYTES], const uint8_t operation[GAS_ID_BYTES]);
bool gas_record_pulse(gas_record_t *record);
/* При повторе операции вызывающий код использует сохранённые epoch, boot и cutoff исходной операции. */
gas_correction_result_t gas_record_correct(gas_record_t *record, uint64_t expected_revision,
    const uint8_t expected_epoch[GAS_ID_BYTES], const uint8_t operation[GAS_ID_BYTES],
    const uint8_t new_epoch[GAS_ID_BYTES], const uint8_t origin_boot[GAS_ID_BYTES],
    uint64_t baseline_ml, uint64_t cutoff_uptime_us);
bool gas_record_encode(const gas_record_t *record, uint8_t bytes[GAS_RECORD_BYTES]);
bool gas_record_decode(const uint8_t *bytes, size_t size, gas_record_t *record);

#ifdef __cplusplus
}
#endif
