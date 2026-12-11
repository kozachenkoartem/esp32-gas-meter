#include "gas_math.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { kFormatBufferSize = 32 };

bool gas_parse_m3(const char *text, uint64_t *millilitres)
{
    if (!text || !millilitres || *text < '0' || *text > '9') return false;
    uint64_t whole = 0;
    while (*text >= '0' && *text <= '9') {
        const uint64_t digit = (uint64_t)(*text++ - '0');
        if (whole > (UINT64_MAX - digit) / 10) return false;
        whole = whole * 10 + digit;
    }
    uint64_t fractional = 0;
    unsigned digits = 0;
    if (*text == '.') {
        ++text;
        if (*text < '0' || *text > '9') return false;
        while (*text >= '0' && *text <= '9') {
            if (digits == GAS_M3_DECIMALS) return false;
            fractional = fractional * 10 + (uint64_t)(*text++ - '0');
            ++digits;
        }
    }
    if (*text != '\0') return false;
    while (digits++ < GAS_M3_DECIMALS) fractional *= 10;
    if (whole > (UINT64_MAX - fractional) / GAS_ML_PER_M3) return false;
    *millilitres = whole * GAS_ML_PER_M3 + fractional;
    return true;
}

bool gas_format_m3(uint64_t millilitres, char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return false;
    char formatted[kFormatBufferSize];
    const int written = snprintf(formatted, sizeof(formatted), "%" PRIu64 ".%06" PRIu64,
                                 millilitres / GAS_ML_PER_M3, millilitres % GAS_ML_PER_M3);
    if (written < 0 || (size_t)written >= sizeof(formatted) || (size_t)written >= capacity) return false;
    memcpy(buffer, formatted, (size_t)written + 1);
    return true;
}

bool gas_total_ml(uint64_t baseline_ml, uint64_t pulse_count, uint64_t ml_per_pulse,
                  uint64_t *total_ml)
{
    if (!total_ml || !ml_per_pulse || pulse_count > (UINT64_MAX - baseline_ml) / ml_per_pulse)
        return false;
    *total_ml = baseline_ml + pulse_count * ml_per_pulse;
    return true;
}
