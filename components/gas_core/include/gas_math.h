#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GAS_ML_PER_M3 = 1000000, GAS_M3_DECIMALS = 6 };

bool gas_parse_m3(const char *text, uint64_t *millilitres);
bool gas_format_m3(uint64_t millilitres, char *buffer, size_t capacity);
bool gas_total_ml(uint64_t baseline_ml, uint64_t pulse_count, uint64_t ml_per_pulse,
                  uint64_t *total_ml);

#ifdef __cplusplus
}
#endif
