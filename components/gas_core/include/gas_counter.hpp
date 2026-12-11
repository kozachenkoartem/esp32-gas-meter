#pragma once

#include "gas_record.h"

#include <mutex>

namespace gas {

enum class CounterState { Uninitialized, Uncommissioned, Ready, StorageUncertain, Corrupt, IntegrityFault };
enum class CounterResult { Ok, Replay, Conflict, Invalid, Unavailable, StorageUncertain };
enum class StorageResult { Ok, NotFound, Corrupt, Failed };

class RecordStorage {
public:
    virtual ~RecordStorage() = default;
    virtual StorageResult read(uint8_t (&bytes)[GAS_RECORD_BYTES]) = 0;
    virtual StorageResult write(const uint8_t (&bytes)[GAS_RECORD_BYTES]) = 0;
};

/* Источник времени вызывается под mutex; он не должен блокироваться или вызывать Counter. */
using CutoffClock = uint64_t (*)(void* context);

struct CounterSnapshot {
    CounterState state = CounterState::Uninitialized;
    gas_record_t record{};
    bool dirty = false;
    bool paused = false;
    /* После перезапуска значение соответствует последней успешной записи. */
    bool authoritative = false;
};

/* Один владелец на ключ хранения; ISR передаёт события задаче, не вызывая этот API. */
class Counter {
public:
    explicit Counter(RecordStorage& storage) : storage_(storage) {}
    CounterState restore();
    CounterSnapshot snapshot() const;
    /* Повтор первичной установки распознаётся до первой коррекции без сброса импульсов. */
    CounterResult commission(uint64_t baseline_ml, uint64_t ml_per_pulse,
                             const uint8_t epoch[GAS_ID_BYTES], const uint8_t operation[GAS_ID_BYTES]);
    CounterResult pulse();
    CounterResult checkpoint();
    CounterResult prepare_restart();
    void resume();
    /* epoch и boot создаются устройством; повтор операции использует сохранённые значения. */
    CounterResult correct(uint64_t expected_revision, const uint8_t expected_epoch[GAS_ID_BYTES],
                          const uint8_t operation[GAS_ID_BYTES], const uint8_t new_epoch[GAS_ID_BYTES],
                          const uint8_t origin_boot[GAS_ID_BYTES], uint64_t baseline_ml,
                          CutoffClock clock, void* clock_context);

private:
    bool write_verified(const gas_record_t& record);

    RecordStorage& storage_;
    mutable std::mutex mutex_;
    CounterState state_ = CounterState::Uninitialized;
    gas_record_t record_{};
    bool dirty_ = false;
    bool paused_ = false;
    bool authoritative_ = false;
};

/* Вызывается одной задачей с монотонным временем в миллисекундах. */
class PeriodicCheckpoint {
public:
    static constexpr uint64_t kDefaultIntervalMs = 10 * 60 * 1000;
    explicit PeriodicCheckpoint(Counter& counter, uint64_t start_ms,
                                uint64_t interval_ms = kDefaultIntervalMs)
        : counter_(counter), last_ms_(start_ms), interval_ms_(interval_ms) {}
    CounterResult poll(uint64_t now_ms);

private:
    Counter& counter_;
    uint64_t last_ms_;
    uint64_t interval_ms_;
};
}
