#include "gas_wire.hpp"

#include <cassert>
#include <iostream>
#include <string>

int main(int argc, char** argv)
{
    gas::WireState state;
    state.device_id = "gas-meter";
    state.boot_id[0] = 1;
    state.boot_sequence = 1;
    state.sequence = 1;
    state.source = gas::Source::Synthetic;
    state.counter.state = gas::CounterState::Uncommissioned;
    auto encoded = gas::encode_state(state);
    assert(encoded.find("\"volume_ml\":null") != std::string::npos);
    assert(encoded.find("\"pulse_count\":null") != std::string::npos);

    const uint8_t epoch[GAS_ID_BYTES] = {2}, operation[GAS_ID_BYTES] = {3};
    state.counter.state = gas::CounterState::Ready;
    state.counter.authoritative = true;
    assert(gas_record_commission(&state.counter.record, 1000000, 10000, epoch, operation));
    assert(gas_record_pulse(&state.counter.record));
    encoded = gas::encode_state(state);
    if (argc == 2 && std::string(argv[1]) == "--emit") {
        std::cout << encoded;
        return 0;
    }
    assert(encoded.find("\"volume_ml\":\"1010000\"") != std::string::npos);
    assert(encoded.find("\"pulse_count\":\"1\"") != std::string::npos);
    assert(encoded.size() <= 1024);
    const uint8_t next_epoch[GAS_ID_BYTES] = {4}, correction[GAS_ID_BYTES] = {5}, boot[GAS_ID_BYTES] = {6};
    assert(gas_record_correct(&state.counter.record, 1, epoch, correction, next_epoch, boot, 9000000, 100) == GAS_CORRECTION_APPLIED);
    state.device_id = std::string(64, 'x');
    state.boot_sequence = UINT64_MAX;
    state.sequence = UINT64_MAX;
    encoded = gas::encode_state(state);
    assert(!encoded.empty() && encoded.size() <= 1024);
    assert(encoded.find("\"previous_total_ml\":\"1010000\"") != std::string::npos);
    state.source = gas::Source::None;
    assert(gas::encode_state(state).find("\"volume_ml\":null") != std::string::npos);
    state.device_id = "bad\"id";
    assert(gas::encode_state(state).empty());
    state.device_id = "valid";
    state.boot_sequence = 0;
    assert(gas::encode_state(state).empty());
}
