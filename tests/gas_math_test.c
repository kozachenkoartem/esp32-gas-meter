#include "gas_math.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void)
{
    uint64_t value = 99;
    assert(gas_parse_m3("123.456789", &value) && value == UINT64_C(123456789));
    assert(gas_parse_m3("0.000001", &value) && value == 1);
    assert(gas_parse_m3("1.2", &value) && value == 1200000);
    assert(gas_parse_m3("0.00001", &value) && value == 10);
    assert(gas_parse_m3("10", &value) && value == 10000000);
    assert(gas_parse_m3("18446744073709.551615", &value) && value == UINT64_MAX);
    const char *invalid[] = {"", "-1", "+1", ".1", "1.", "1,2", "1.0000001",
                             "1e3", " 1", "18446744073709.551616", "18446744073709551616"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        value = 99;
        assert(!gas_parse_m3(invalid[i], &value) && value == 99);
    }
    value = 99;
    assert(!gas_parse_m3(NULL, &value) && value == 99 && !gas_parse_m3("1", NULL));
    char buffer[32];
    assert(gas_format_m3(0, buffer, 9) && !strcmp(buffer, "0.000000"));
    assert(gas_format_m3(1, buffer, 9) && !strcmp(buffer, "0.000001"));
    assert(!gas_format_m3(1, buffer, 8));
    assert(!strcmp(buffer, "0.000001"));
    assert(gas_format_m3(UINT64_MAX, buffer, sizeof(buffer)));
    assert(!strcmp(buffer, "18446744073709.551615"));
    assert(!gas_format_m3(1, buffer, 3) && !gas_format_m3(1, NULL, 0));
    assert(gas_total_ml(120, 3, 10000, &value) && value == 30120);
    assert(gas_total_ml(UINT64_MAX, 0, 1, &value) && value == UINT64_MAX);
    value = 99;
    assert(!gas_total_ml(UINT64_MAX, 1, 1, &value) && value == 99);
    assert(!gas_total_ml(0, UINT64_MAX, 2, &value) && value == 99);
    assert(!gas_total_ml(0, 1, 0, &value) && value == 99 && !gas_total_ml(0, 1, 1, NULL));
}
