#pragma once

#include "gas_counter.hpp"

#include <array>
#include <mutex>

namespace gas {

enum { GAS_EVENT_WINDOW = 32 };

struct PulseEvent {
    uint64_t sequence = 0;
    uint64_t uptime_us = 0;
    uint64_t amount_ml = 0;
    uint64_t capture_generation = 0;
    uint8_t epoch[GAS_ID_BYTES]{};
};

struct CaptureSnapshot {
    CounterSnapshot counter;
    uint64_t pulse_sequence = 0;
    size_t event_count = 0;
    std::array<PulseEvent, GAS_EVENT_WINDOW> events{};
    bool integrity_fault = false;
    bool historical_gap = false;
    uint64_t capture_generation = 1;
};

/* Единственный владелец Counter; будущий ISR передаёт события через очередь. */
class Capture {
public:
    explicit Capture(Counter& counter) : counter_(counter) {}
    CounterResult pulse(uint64_t uptime_us);
    CounterResult correct(uint64_t expected_revision, const uint8_t expected_epoch[GAS_ID_BYTES],
                          const uint8_t operation[GAS_ID_BYTES], const uint8_t new_epoch[GAS_ID_BYTES],
                          const uint8_t origin_boot[GAS_ID_BYTES], uint64_t baseline_ml,
                          CutoffClock clock, void* clock_context);
    CounterResult prepare_restart();
    void resume();
    CaptureSnapshot snapshot() const;

private:
    void mark_fault();
    Counter& counter_;
    mutable std::mutex mutex_;
    std::array<PulseEvent, GAS_EVENT_WINDOW> events_{};
    uint64_t pulse_sequence_ = 0;
    uint64_t last_uptime_us_ = 0;
    uint64_t correction_cutoff_us_ = 0;
    size_t next_ = 0;
    size_t size_ = 0;
    bool has_event_ = false;
    bool has_correction_ = false;
    bool integrity_fault_ = false;
    bool historical_gap_ = false;
    uint64_t capture_generation_ = 1;
};
}
