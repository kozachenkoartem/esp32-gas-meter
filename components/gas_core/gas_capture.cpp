#include "gas_capture.hpp"

#include <cstring>

namespace gas {
namespace {
uint64_t fixed_cutoff(void* context) { return *static_cast<const uint64_t*>(context); }
}

void Capture::mark_fault()
{
    if (!integrity_fault_ && capture_generation_ != UINT64_MAX) ++capture_generation_;
    integrity_fault_ = true;
    historical_gap_ = true;
}

CounterResult Capture::pulse(uint64_t uptime_us)
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (integrity_fault_) return CounterResult::Unavailable;
    if (pulse_sequence_ == UINT64_MAX || (has_event_ && uptime_us < last_uptime_us_) ||
        (has_correction_ && uptime_us <= correction_cutoff_us_)) {
        mark_fault();
        return CounterResult::Invalid;
    }
    const auto result = counter_.pulse();
    if (result != CounterResult::Ok) {
        mark_fault();
        return result;
    }
    const auto current = counter_.snapshot();
    PulseEvent event;
    event.sequence = ++pulse_sequence_;
    event.uptime_us = uptime_us;
    event.amount_ml = current.record.ml_per_pulse;
    event.capture_generation = capture_generation_;
    std::memcpy(event.epoch, current.record.epoch, GAS_ID_BYTES);
    events_[next_] = event;
    next_ = (next_ + 1) % GAS_EVENT_WINDOW;
    if (size_ < GAS_EVENT_WINDOW) ++size_;
    last_uptime_us_ = uptime_us;
    has_event_ = true;
    return CounterResult::Ok;
}

CounterResult Capture::correct(uint64_t expected_revision, const uint8_t expected_epoch[GAS_ID_BYTES],
                               const uint8_t operation[GAS_ID_BYTES], const uint8_t new_epoch[GAS_ID_BYTES],
                               const uint8_t origin_boot[GAS_ID_BYTES], uint64_t baseline_ml,
                               CutoffClock clock, void* clock_context)
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (!clock) return CounterResult::Invalid;
    const auto current = counter_.snapshot();
    if (operation && !std::memcmp(current.record.operation, operation, GAS_ID_BYTES))
        return counter_.correct(expected_revision, expected_epoch, operation, new_epoch,
                                origin_boot, baseline_ml, clock, clock_context);
    uint64_t cutoff = clock(clock_context);
    if ((has_event_ && cutoff < last_uptime_us_) || (has_correction_ && cutoff < correction_cutoff_us_)) {
        mark_fault();
        return CounterResult::Invalid;
    }
    const auto result = counter_.correct(expected_revision, expected_epoch, operation, new_epoch,
                                         origin_boot, baseline_ml, fixed_cutoff, &cutoff);
    if (result == CounterResult::Ok) {
        correction_cutoff_us_ = counter_.snapshot().record.cutoff_uptime_us;
        has_correction_ = true;
        if ((integrity_fault_ || !current.authoritative) && capture_generation_ != UINT64_MAX) {
            ++capture_generation_;
            integrity_fault_ = false;
            historical_gap_ = true;
        }
    }
    return result;
}

CounterResult Capture::prepare_restart()
{
    std::lock_guard<std::mutex> guard(mutex_);
    return counter_.prepare_restart();
}

void Capture::resume()
{
    std::lock_guard<std::mutex> guard(mutex_);
    counter_.resume();
}

CaptureSnapshot Capture::snapshot() const
{
    std::lock_guard<std::mutex> guard(mutex_);
    CaptureSnapshot snapshot;
    snapshot.counter = counter_.snapshot();
    snapshot.pulse_sequence = pulse_sequence_;
    snapshot.event_count = size_;
    snapshot.integrity_fault = integrity_fault_;
    snapshot.historical_gap = historical_gap_;
    snapshot.capture_generation = capture_generation_;
    if (integrity_fault_) snapshot.counter.authoritative = false;
    const auto first = (next_ + GAS_EVENT_WINDOW - size_) % GAS_EVENT_WINDOW;
    for (size_t i = 0; i < size_; ++i) snapshot.events[i] = events_[(first + i) % GAS_EVENT_WINDOW];
    return snapshot;
}
}
