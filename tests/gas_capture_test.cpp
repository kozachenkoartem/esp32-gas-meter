#include "gas_capture.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>

class Storage final : public gas::RecordStorage {
public:
    std::array<uint8_t, GAS_RECORD_BYTES> data{};
    bool present = false;
    gas::StorageResult read(uint8_t (&out)[GAS_RECORD_BYTES]) override {
        if (!present) return gas::StorageResult::NotFound;
        std::copy(data.begin(), data.end(), out);
        return gas::StorageResult::Ok;
    }
    gas::StorageResult write(const uint8_t (&value)[GAS_RECORD_BYTES]) override {
        std::copy(value, value + GAS_RECORD_BYTES, data.begin());
        present = true;
        return gas::StorageResult::Ok;
    }
};

static uint64_t clock_now(void* context) { return *static_cast<uint64_t*>(context); }

int main()
{
    using gas::CounterResult;
    const uint8_t epoch1[GAS_ID_BYTES] = {1}, epoch2[GAS_ID_BYTES] = {2};
    const uint8_t op1[GAS_ID_BYTES] = {3}, op2[GAS_ID_BYTES] = {4};
    const uint8_t boot[GAS_ID_BYTES] = {7};
    Storage storage;
    gas::Counter counter(storage);
    assert(counter.restore() == gas::CounterState::Uncommissioned);
    assert(counter.commission(0, 10000, epoch1, op1) == CounterResult::Ok);
    gas::Capture capture(counter);
    for (uint64_t i = 1; i <= 40; ++i) assert(capture.pulse(i * 1000) == CounterResult::Ok);
    auto snapshot = capture.snapshot();
    assert(snapshot.event_count == gas::GAS_EVENT_WINDOW && snapshot.events[0].sequence == 9 &&
           snapshot.events[gas::GAS_EVENT_WINDOW - 1].sequence == 40 && snapshot.counter.record.pulse_count == 40);
    uint64_t now = 41000;
    assert(capture.correct(1, epoch1, op2, epoch2, boot, 500000, clock_now, &now) == CounterResult::Ok);
    assert(capture.pulse(42000) == CounterResult::Ok);
    snapshot = capture.snapshot();
    assert(snapshot.pulse_sequence == 41 && snapshot.counter.record.pulse_count == 1 &&
           snapshot.counter.record.previous_pulse_count == 40 && snapshot.event_count == gas::GAS_EVENT_WINDOW);
    assert(!std::memcmp(snapshot.events[gas::GAS_EVENT_WINDOW - 2].epoch, epoch1, GAS_ID_BYTES));
    assert(!std::memcmp(snapshot.events[gas::GAS_EVENT_WINDOW - 1].epoch, epoch2, GAS_ID_BYTES));
    assert(capture.correct(1, epoch1, op2, epoch2, boot, 500000, clock_now, &now) == CounterResult::Replay);
    assert(capture.pulse(41000) == CounterResult::Invalid);
    snapshot = capture.snapshot();
    assert(snapshot.integrity_fault && !snapshot.counter.authoritative && snapshot.pulse_sequence == 41);

    Storage second_storage;
    gas::Counter second_counter(second_storage);
    assert(second_counter.restore() == gas::CounterState::Uncommissioned);
    assert(second_counter.commission(0, 10000, epoch1, op1) == CounterResult::Ok);
    gas::Capture second(second_counter);
    assert(second.pulse(1000) == CounterResult::Ok);
    now = 999;
    assert(second.correct(1, epoch1, op2, epoch2, boot, 500000, clock_now, &now) == CounterResult::Invalid);
    assert(second.snapshot().counter.record.revision == 1 && second.snapshot().integrity_fault);

    Storage third_storage;
    gas::Counter third_counter(third_storage);
    assert(third_counter.restore() == gas::CounterState::Uncommissioned);
    assert(third_counter.commission(0, 10000, epoch1, op1) == CounterResult::Ok);
    gas::Capture third(third_counter);
    assert(third.pulse(100) == CounterResult::Ok);
    assert(third.prepare_restart() == CounterResult::Ok);
    assert(third.pulse(200) == CounterResult::Unavailable);
    third.resume();
    assert(third.snapshot().integrity_fault && !third.snapshot().counter.authoritative);
    assert(third.pulse(300) == CounterResult::Unavailable);
    now = 400;
    assert(third.correct(1, epoch1, op2, epoch2, boot, 500000, clock_now, &now) == CounterResult::Ok);
    assert(!third.snapshot().integrity_fault && third.snapshot().historical_gap &&
           third.snapshot().capture_generation == 3 && third.snapshot().counter.authoritative);
    assert(third.pulse(500) == CounterResult::Ok);
    assert(third.snapshot().events[1].capture_generation == 3);

    Storage fourth_storage;
    gas::Counter fourth_counter(fourth_storage);
    assert(fourth_counter.restore() == gas::CounterState::Uncommissioned);
    assert(fourth_counter.commission(0, 10000, epoch1, op1) == CounterResult::Ok);
    gas::Capture fourth(fourth_counter);
    assert(fourth.pulse(100) == CounterResult::Ok);
    now = 1000;
    assert(fourth.correct(1, epoch1, op2, epoch2, boot, 500000, clock_now, &now) == CounterResult::Ok);
    const uint8_t epoch3[GAS_ID_BYTES] = {5}, op3[GAS_ID_BYTES] = {6};
    now = 500;
    assert(fourth.correct(2, epoch2, op3, epoch3, boot, 600000, clock_now, &now) == CounterResult::Invalid);
    assert(fourth.snapshot().integrity_fault && fourth.pulse(750) == CounterResult::Unavailable);

    Storage restored_storage;
    gas::Counter initial(restored_storage);
    assert(initial.restore() == gas::CounterState::Uncommissioned);
    assert(initial.commission(0, 10000, epoch1, op1) == CounterResult::Ok);
    gas::Counter restored(restored_storage);
    assert(restored.restore() == gas::CounterState::Ready && restored.snapshot().authoritative);
    gas::Capture recovered(restored);
    now = 1000;
    assert(recovered.correct(1, epoch1, op2, epoch2, boot, 500000, clock_now, &now) == CounterResult::Ok);
    assert(!recovered.snapshot().historical_gap && recovered.snapshot().capture_generation == 1 &&
           recovered.snapshot().counter.authoritative);
}
