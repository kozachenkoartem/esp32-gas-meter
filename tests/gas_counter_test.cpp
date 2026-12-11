#include "gas_counter.hpp"
#include "gas_math.h"

#include <cassert>
#include <thread>
#include <vector>

class FakeStore final : public gas::RecordStorage {
public:
    mutable bool fail_read = false;
    mutable bool corrupt_readback = false;
    bool fail_write = false;
    bool write_then_fail = false;
    bool corrupt_size = false;
    bool present = false;
    unsigned writes = 0;
    std::vector<uint8_t> bytes;

    gas::StorageResult read(uint8_t (&out)[GAS_RECORD_BYTES]) override {
        if (fail_read) return gas::StorageResult::Failed;
        if (!present) return gas::StorageResult::NotFound;
        if (corrupt_size || bytes.size() != GAS_RECORD_BYTES) return gas::StorageResult::Corrupt;
        for (size_t i = 0; i < GAS_RECORD_BYTES; ++i) out[i] = bytes[i];
        if (corrupt_readback) out[0] ^= 1;
        return gas::StorageResult::Ok;
    }
    gas::StorageResult write(const uint8_t (&value)[GAS_RECORD_BYTES]) override {
        ++writes;
        if (fail_write && !write_then_fail) return gas::StorageResult::Failed;
        bytes.assign(value, value + GAS_RECORD_BYTES);
        present = true;
        return fail_write ? gas::StorageResult::Failed : gas::StorageResult::Ok;
    }
};

static uint64_t clock_now(void* context) { return *static_cast<uint64_t*>(context); }

int main()
{
    using gas::CounterResult;
    using gas::CounterState;
    const uint8_t epoch[GAS_ID_BYTES] = {1}, next_epoch[GAS_ID_BYTES] = {2};
    const uint8_t operation[GAS_ID_BYTES] = {3}, correction[GAS_ID_BYTES] = {4};
    const uint8_t boot[GAS_ID_BYTES] = {7};
    uint64_t now = 42;

    FakeStore store;
    gas::Counter counter(store);
    assert(counter.restore() == CounterState::Uncommissioned);
    assert(counter.pulse() == CounterResult::Unavailable);
    assert(counter.commission(1000000, 10000, epoch, operation) == CounterResult::Ok);
    assert(counter.snapshot().authoritative);
    assert(counter.checkpoint() == CounterResult::Ok && store.writes == 1);
    std::vector<std::thread> writers;
    for (unsigned i = 0; i < 4; ++i)
        writers.emplace_back([&] { for (unsigned n = 0; n < 250; ++n) assert(counter.pulse() == CounterResult::Ok); });
    for (auto& writer : writers) writer.join();
    assert(counter.snapshot().record.pulse_count == 1000 && counter.snapshot().dirty);
    assert(counter.commission(1000000, 10000, epoch, operation) == CounterResult::Replay);
    assert(counter.commission(1000001, 10000, epoch, operation) == CounterResult::Conflict);
    assert(counter.snapshot().record.pulse_count == 1000 && store.writes == 1);
    assert(counter.checkpoint() == CounterResult::Ok && store.writes == 2);

    gas::Counter restarted(store);
    assert(restarted.restore() == CounterState::Ready && restarted.snapshot().record.pulse_count == 1000);
    assert(restarted.snapshot().authoritative);
    assert(restarted.commission(1000000, 10000, epoch, operation) == CounterResult::Replay);
    assert(restarted.snapshot().authoritative && restarted.snapshot().record.pulse_count == 1000);
    assert(restarted.pulse() == CounterResult::Ok);
    assert(restarted.correct(1, epoch, correction, next_epoch, boot, 2000000, clock_now, &now) == CounterResult::Ok);
    assert(restarted.snapshot().authoritative);
    auto snapshot = restarted.snapshot();
    assert(snapshot.record.previous_pulse_count == 1001 && snapshot.record.previous_total_ml == 11010000);
    assert(snapshot.record.baseline_ml == 2000000 && snapshot.record.pulse_count == 0 && !snapshot.dirty);
    assert(restarted.pulse() == CounterResult::Ok);
    now = 999;
    assert(restarted.correct(1, epoch, correction, next_epoch, boot, 2000000, clock_now, &now) == CounterResult::Replay);
    assert(restarted.snapshot().record.pulse_count == 1);
    assert(restarted.correct(1, epoch, correction, next_epoch, boot, 2000001, clock_now, &now) == CounterResult::Conflict);

    assert(restarted.prepare_restart() == CounterResult::Ok);
    assert(restarted.snapshot().paused && !restarted.snapshot().dirty);
    assert(restarted.pulse() == CounterResult::Unavailable);
    restarted.resume();
    assert(!restarted.snapshot().paused && restarted.pulse() == CounterResult::Ok);

    store.fail_write = true;
    store.write_then_fail = true;
    assert(restarted.checkpoint() == CounterResult::StorageUncertain);
    assert(restarted.snapshot().state == CounterState::StorageUncertain);
    assert(!restarted.snapshot().authoritative);
    assert(restarted.pulse() == CounterResult::Unavailable);
    store.fail_write = false;
    gas::Counter restored_after_uncertain_write(store);
    assert(restored_after_uncertain_write.restore() == CounterState::Ready);
    assert(restored_after_uncertain_write.snapshot().authoritative);
    assert(restored_after_uncertain_write.snapshot().record.pulse_count == 2);

    store.bytes[0] ^= 1;
    gas::Counter corrupt(store);
    assert(corrupt.restore() == CounterState::Corrupt);
    const auto writes = store.writes;
    assert(corrupt.commission(0, 1, epoch, operation) == CounterResult::Unavailable && store.writes == writes);

    FakeStore unreadable;
    unreadable.fail_read = true;
    gas::Counter read_error(unreadable);
    assert(read_error.restore() == CounterState::StorageUncertain);
    assert(read_error.commission(0, 1, epoch, operation) == CounterResult::Unavailable && unreadable.writes == 0);

    FakeStore failed_commission;
    failed_commission.fail_write = true;
    gas::Counter failed_start(failed_commission);
    assert(failed_start.restore() == CounterState::Uncommissioned);
    assert(failed_start.commission(0, 1, epoch, operation) == CounterResult::StorageUncertain);
    assert(!failed_commission.present && failed_start.pulse() == CounterResult::Unavailable);

    FakeStore failed_checkpoint;
    gas::Counter live(failed_checkpoint);
    assert(live.restore() == CounterState::Uncommissioned);
    assert(live.commission(0, 10000, epoch, operation) == CounterResult::Ok);
    assert(live.pulse() == CounterResult::Ok);
    failed_checkpoint.fail_write = true;
    assert(live.checkpoint() == CounterResult::StorageUncertain);
    failed_checkpoint.fail_write = false;
    gas::Counter recovered_stale(failed_checkpoint);
    assert(recovered_stale.restore() == CounterState::Ready);
    assert(recovered_stale.snapshot().record.pulse_count == 0 && recovered_stale.snapshot().authoritative);

    FakeStore mismatched;
    gas::Counter mismatch_counter(mismatched);
    assert(mismatch_counter.restore() == CounterState::Uncommissioned);
    assert(mismatch_counter.commission(0, 10000, epoch, operation) == CounterResult::Ok);
    assert(mismatch_counter.pulse() == CounterResult::Ok);
    mismatched.corrupt_readback = true;
    assert(mismatch_counter.checkpoint() == CounterResult::StorageUncertain);
    assert(mismatch_counter.snapshot().state == CounterState::StorageUncertain);

    FakeStore uncertain_correction;
    gas::Counter first(uncertain_correction);
    assert(first.restore() == CounterState::Uncommissioned);
    assert(first.commission(0, 10000, epoch, operation) == CounterResult::Ok);
    assert(first.pulse() == CounterResult::Ok);
    uncertain_correction.fail_write = true;
    uncertain_correction.write_then_fail = true;
    now = 42;
    assert(first.correct(1, epoch, correction, next_epoch, boot, 2000000, clock_now, &now) == CounterResult::StorageUncertain);
    assert(first.pulse() == CounterResult::Unavailable);
    uncertain_correction.fail_write = false;
    gas::Counter retry(uncertain_correction);
    assert(retry.restore() == CounterState::Ready);
    now = 999;
    const uint8_t retry_epoch[GAS_ID_BYTES] = {8}, retry_boot[GAS_ID_BYTES] = {9};
    assert(retry.correct(1, epoch, correction, retry_epoch, retry_boot, 2000000, clock_now, &now) == CounterResult::Replay);
    assert(retry.snapshot().authoritative);

    FakeStore periodic_store;
    gas::Counter periodic_counter(periodic_store);
    assert(periodic_counter.restore() == CounterState::Uncommissioned);
    assert(periodic_counter.commission(0, 10000, epoch, operation) == CounterResult::Ok);
    gas::PeriodicCheckpoint periodic(periodic_counter, 100);
    assert(periodic_counter.pulse() == CounterResult::Ok);
    assert(periodic.poll(600099) == CounterResult::Ok && periodic_store.writes == 1);
    assert(periodic.poll(600100) == CounterResult::Ok && periodic_store.writes == 2);
    gas::Counter periodic_restored(periodic_store);
    assert(periodic_restored.restore() == CounterState::Ready);
    assert(periodic_restored.snapshot().record.pulse_count == 1);
    assert(periodic.poll(1200100) == CounterResult::Ok && periodic_store.writes == 2);
    assert(periodic_counter.pulse() == CounterResult::Ok);
    assert(periodic.poll(1200099) == CounterResult::Invalid && periodic_store.writes == 2);
    assert(periodic_counter.prepare_restart() == CounterResult::Ok && periodic_store.writes == 3);

    FakeStore oversized;
    oversized.present = true;
    oversized.corrupt_size = true;
    gas::Counter bad_size(oversized);
    assert(bad_size.restore() == CounterState::Corrupt && oversized.writes == 0);
}
