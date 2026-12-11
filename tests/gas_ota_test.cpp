#include "gas_ota.hpp"

#include <cassert>

struct Barrier final : gas::OtaBarrier {
    bool allowed = true;
    bool fail_after_pause = false;
    bool paused = false;
    unsigned prepares = 0, resumes = 0;
    bool prepare() override { ++prepares; paused = allowed || fail_after_pause; return allowed; }
    void resume() override { ++resumes; paused = false; }
};

struct Target final : device_ota::OtaTarget {
    Barrier& barrier;
    bool selected = false;
    bool select_result = true;
    bool prepared = false;
    size_t size = 0;
    device_ota::OtaSelectionPreparation result = device_ota::OtaSelectionPreparation::Ready;
    explicit Target(Barrier& value) : barrier(value) {}
    bool begin(size_t value) override { size = value; return true; }
    bool write(const void*, size_t) override { return true; }
    bool finish() override { return true; }
    size_t image_size() const override { return size; }
    void reject_image() override {}
    void abort() override {}
    device_ota::OtaSelectionPreparation prepare_selection() override { assert(barrier.paused); prepared = true; return result; }
    bool select() override { assert(barrier.paused && prepared); selected = true; return select_result; }
};

static device_ota::OtaTransactionResult run(gas::OtaTarget& target)
{
    device_ota::OtaTransaction transaction(target, 16);
    const char image[] = "test";
    assert(transaction.begin(sizeof(image)) == device_ota::OtaTransactionResult::Ok);
    assert(transaction.write(image, sizeof(image)) == device_ota::OtaTransactionResult::Ok);
    return transaction.finish();
}

int main()
{
    {
        Barrier barrier; Target underlying(barrier); gas::OtaTarget target(underlying, barrier);
        assert(run(target) == device_ota::OtaTransactionResult::RestartRequired);
        assert(barrier.paused && underlying.selected && barrier.resumes == 0);
    }
    {
        Barrier barrier; barrier.allowed = false; Target underlying(barrier); gas::OtaTarget target(underlying, barrier);
        assert(run(target) == device_ota::OtaTransactionResult::Failed);
        assert(!barrier.paused && !underlying.prepared && !underlying.selected);
    }
    {
        Barrier barrier; barrier.allowed = false; barrier.fail_after_pause = true;
        Target underlying(barrier); gas::OtaTarget target(underlying, barrier);
        assert(run(target) == device_ota::OtaTransactionResult::Failed);
        assert(barrier.paused && barrier.resumes == 0 && !underlying.prepared && !underlying.selected);
    }
    {
        Barrier barrier; Target underlying(barrier); underlying.result = device_ota::OtaSelectionPreparation::Failed;
        gas::OtaTarget target(underlying, barrier);
        assert(run(target) == device_ota::OtaTransactionResult::Failed);
        assert(!barrier.paused && barrier.resumes == 1 && !underlying.selected);
    }
    {
        Barrier barrier; Target underlying(barrier); underlying.select_result = false; gas::OtaTarget target(underlying, barrier);
        assert(run(target) == device_ota::OtaTransactionResult::RestartRequiredUncertain);
        assert(barrier.paused && underlying.selected && barrier.resumes == 0);
    }
    {
        Barrier barrier; Target underlying(barrier); underlying.result = device_ota::OtaSelectionPreparation::RestartRequired;
        gas::OtaTarget target(underlying, barrier);
        assert(run(target) == device_ota::OtaTransactionResult::RestartRequiredUncertain);
        assert(barrier.paused && !underlying.selected && barrier.resumes == 0);
    }
}
