#include "gas_wire.hpp"
#include "gas_math.h"

namespace gas {
namespace {
constexpr size_t kMaxPayloadBytes = 1024;
constexpr size_t kMaxDeviceId = 64;

bool valid_id(const std::string& id)
{
    if (id.empty() || id.size() > kMaxDeviceId) return false;
    for (const char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}

std::string hex(const uint8_t (&id)[GAS_ID_BYTES])
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(GAS_ID_BYTES * 2);
    bool nonzero = false;
    for (uint8_t byte : id) {
        nonzero |= byte != 0;
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return nonzero ? result : std::string();
}

std::string number(uint64_t value) { return '"' + std::to_string(value) + '"'; }
std::string quoted(const std::string& value) { return '"' + value + '"'; }
}

std::string encode_state(const WireState& state)
{
    const auto boot = hex(state.boot_id);
    if (!valid_id(state.device_id) || boot.empty() || !state.boot_sequence || !state.sequence) return {};
    const char* source = nullptr;
    switch (state.source) {
    case Source::Synthetic: source = "synthetic"; break;
    case Source::Reed: source = "reed"; break;
    case Source::None: source = "none"; break;
    }
    if (!source) return {};
    const auto& snapshot = state.counter;
    const bool ready = snapshot.state == CounterState::Ready;
    if (!ready && snapshot.state != CounterState::Uncommissioned) return {};
    const auto& record = snapshot.record;
    uint64_t total = 0;
    if (ready && (!gas_record_valid(&record) ||
                  !gas_total_ml(record.baseline_ml, record.pulse_count, record.ml_per_pulse, &total))) return {};
    const bool valid = ready && snapshot.authoritative && state.source != Source::None;
    const std::string epoch = ready ? hex(record.epoch) : std::string();
    std::string correction = "null";
    if (ready && record.revision > 1) {
        const auto operation = hex(record.operation);
        const auto previous = hex(record.previous_epoch);
        if (operation.empty() || previous.empty()) return {};
        correction = "{\"operation_id\":" + quoted(operation) + ",\"previous_epoch\":" + quoted(previous) +
                     ",\"previous_total_ml\":" + number(record.previous_total_ml) +
                     ",\"previous_pulse_count\":" + number(record.previous_pulse_count) + "}";
    }
    std::string result = "{\"schema_version\":2,\"device_id\":" + quoted(state.device_id) +
        ",\"boot_id\":" + quoted(boot) + ",\"boot_sequence\":" + number(state.boot_sequence) +
        ",\"sequence\":" + number(state.sequence) + ",\"epoch\":" + (ready ? quoted(epoch) : "null") +
        ",\"revision\":" + number(ready ? record.revision : 0) +
        ",\"baseline_ml\":" + (ready ? number(record.baseline_ml) : "null") +
        ",\"pulse_count\":" + (ready ? number(record.pulse_count) : "null") +
        ",\"ml_per_pulse\":" + (ready ? number(record.ml_per_pulse) : "null") +
        ",\"volume_ml\":" + (valid ? number(total) : "null") +
        ",\"source\":" + quoted(source) + ",\"integrity\":" + quoted(valid ? "ok" : "unavailable") +
        ",\"correction\":" + correction + "}";
    return result.size() <= kMaxPayloadBytes ? result : std::string();
}
}
