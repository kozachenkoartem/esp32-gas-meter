#pragma once

#include "gas_counter.hpp"

#include <string>

namespace gas {

enum class Source { Synthetic, Reed, None };

struct WireState {
    std::string device_id;
    uint8_t boot_id[GAS_ID_BYTES]{};
    uint64_t boot_sequence = 0;
    uint64_t sequence = 0;
    Source source = Source::None;
    CounterSnapshot counter;
};

/* Пустой результат означает недопустимое состояние или превышение лимита MQTT. */
std::string encode_state(const WireState& state);

}
