#include "gas_counter.hpp"

#include <cstring>

namespace gas {

CounterState Counter::restore()
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ != CounterState::Uninitialized) return state_;
    uint8_t bytes[GAS_RECORD_BYTES];
    const auto result = storage_.read(bytes);
    if (result == StorageResult::NotFound) {
        state_ = CounterState::Uncommissioned;
    } else if (result == StorageResult::Corrupt) {
        state_ = CounterState::Corrupt;
    } else if (result != StorageResult::Ok) {
        state_ = CounterState::StorageUncertain;
    } else if (!gas_record_decode(bytes, sizeof(bytes), &record_)) {
        state_ = CounterState::Corrupt;
    } else {
        state_ = CounterState::Ready;
        authoritative_ = true;
    }
    return state_;
}

CounterSnapshot Counter::snapshot() const
{
    std::lock_guard<std::mutex> guard(mutex_);
    return {state_, record_, dirty_, paused_, state_ == CounterState::Ready && authoritative_};
}

bool Counter::write_verified(const gas_record_t& record)
{
    uint8_t encoded[GAS_RECORD_BYTES];
    if (!gas_record_encode(&record, encoded)) return false;
    if (storage_.write(encoded) != StorageResult::Ok) return false;
    uint8_t readback[GAS_RECORD_BYTES];
    if (storage_.read(readback) != StorageResult::Ok) return false;
    for (size_t i = 0; i < GAS_RECORD_BYTES; ++i)
        if (encoded[i] != readback[i]) return false;
    return true;
}

CounterResult Counter::commission(uint64_t baseline_ml, uint64_t ml_per_pulse,
                                  const uint8_t epoch[GAS_ID_BYTES], const uint8_t operation[GAS_ID_BYTES])
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ == CounterState::Ready && !paused_ && record_.revision == 1 && operation &&
        !std::memcmp(record_.operation, operation, GAS_ID_BYTES)) {
        if (epoch && !std::memcmp(record_.epoch, epoch, GAS_ID_BYTES) &&
            record_.baseline_ml == baseline_ml && record_.ml_per_pulse == ml_per_pulse)
            return CounterResult::Replay;
        return CounterResult::Conflict;
    }
    if (state_ != CounterState::Uncommissioned) return CounterResult::Unavailable;
    gas_record_t candidate{};
    if (!gas_record_commission(&candidate, baseline_ml, ml_per_pulse, epoch, operation)) return CounterResult::Invalid;
    if (!write_verified(candidate)) {
        state_ = CounterState::StorageUncertain;
        return CounterResult::StorageUncertain;
    }
    record_ = candidate;
    state_ = CounterState::Ready;
    dirty_ = false;
    authoritative_ = true;
    return CounterResult::Ok;
}

CounterResult Counter::pulse()
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ != CounterState::Ready || paused_) return CounterResult::Unavailable;
    if (!gas_record_pulse(&record_)) {
        state_ = CounterState::IntegrityFault;
        authoritative_ = false;
        return CounterResult::Invalid;
    }
    dirty_ = true;
    return CounterResult::Ok;
}

CounterResult Counter::checkpoint()
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ != CounterState::Ready) return CounterResult::Unavailable;
    if (!dirty_) return CounterResult::Ok;
    if (!write_verified(record_)) {
        state_ = CounterState::StorageUncertain;
        return CounterResult::StorageUncertain;
    }
    dirty_ = false;
    return CounterResult::Ok;
}

CounterResult PeriodicCheckpoint::poll(uint64_t now_ms)
{
    if (now_ms < last_ms_) return CounterResult::Invalid;
    if (now_ms - last_ms_ < interval_ms_) return CounterResult::Ok;
    last_ms_ = now_ms;
    return counter_.checkpoint();
}

CounterResult Counter::prepare_restart()
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ != CounterState::Ready) return CounterResult::Unavailable;
    if (paused_) return CounterResult::Ok;
    if (dirty_ && !write_verified(record_)) {
        state_ = CounterState::StorageUncertain;
        return CounterResult::StorageUncertain;
    }
    dirty_ = false;
    paused_ = true;
    return CounterResult::Ok;
}

void Counter::resume()
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ == CounterState::Ready) paused_ = false;
}

CounterResult Counter::correct(uint64_t expected_revision, const uint8_t expected_epoch[GAS_ID_BYTES],
                               const uint8_t operation[GAS_ID_BYTES], const uint8_t new_epoch[GAS_ID_BYTES],
                               const uint8_t origin_boot[GAS_ID_BYTES], uint64_t baseline_ml,
                               CutoffClock clock, void* clock_context)
{
    std::lock_guard<std::mutex> guard(mutex_);
    if (state_ != CounterState::Ready || paused_) return CounterResult::Unavailable;
    if (!operation || !clock) return CounterResult::Invalid;
    bool replay = true;
    for (size_t i = 0; i < GAS_ID_BYTES; ++i)
        if (record_.operation[i] != operation[i]) { replay = false; break; }
    const uint64_t cutoff_uptime_us = replay ? record_.cutoff_uptime_us : clock(clock_context);
    const uint8_t* effective_epoch = replay ? record_.epoch : new_epoch;
    const uint8_t* effective_boot = replay ? record_.correction_boot : origin_boot;
    gas_record_t candidate = record_;
    const auto result = gas_record_correct(&candidate, expected_revision, expected_epoch, operation,
                                           effective_epoch, effective_boot, baseline_ml, cutoff_uptime_us);
    if (result == GAS_CORRECTION_REPLAY) return CounterResult::Replay;
    if (result == GAS_CORRECTION_CONFLICT) return CounterResult::Conflict;
    if (result != GAS_CORRECTION_APPLIED) return CounterResult::Invalid;
    if (!write_verified(candidate)) {
        state_ = CounterState::StorageUncertain;
        return CounterResult::StorageUncertain;
    }
    record_ = candidate;
    dirty_ = false;
    authoritative_ = true;
    return CounterResult::Ok;
}
}
