#include "gas_boot.hpp"

#include <array>
#include <cassert>
#include <thread>

class FakeBootStorage final : public gas::BootStorage {
public:
    std::array<uint8_t, gas::GAS_BOOT_RECORD_BYTES> data{};
    bool present = false, fail_write = false, persist_on_failure = false, corrupt_readback = false;
    unsigned writes = 0;
    gas::StorageResult read(uint8_t (&bytes)[gas::GAS_BOOT_RECORD_BYTES]) override {
        if (!present) return gas::StorageResult::NotFound;
        for (size_t i = 0; i < data.size(); ++i) bytes[i] = data[i];
        if (corrupt_readback) bytes[0] ^= 1;
        return gas::StorageResult::Ok;
    }
    gas::StorageResult write(const uint8_t (&bytes)[gas::GAS_BOOT_RECORD_BYTES]) override {
        ++writes;
        if (!fail_write || persist_on_failure) {
            for (size_t i = 0; i < data.size(); ++i) data[i] = bytes[i];
            present = true;
        }
        return fail_write ? gas::StorageResult::Failed : gas::StorageResult::Ok;
    }
};

int main()
{
    FakeBootStorage storage;
    gas::BootSequencer first(storage);
    uint64_t first_value = 0, concurrent_value = 0;
    std::thread a([&] { assert(first.start(&first_value)); });
    std::thread b([&] { assert(first.start(&concurrent_value)); });
    a.join(); b.join();
    assert(first_value == 1 && concurrent_value == 1 && storage.writes == 1);
    gas::BootSequencer second(storage);
    uint64_t value = 0;
    assert(second.start(&value) && value == 2 && storage.writes == 2);

    storage.fail_write = true;
    storage.persist_on_failure = true;
    gas::BootSequencer uncertain(storage);
    value = 99;
    assert(!uncertain.start(&value) && value == 99);
    storage.fail_write = false;
    assert(!uncertain.start(&value) && value == 99);
    gas::BootSequencer after_failure(storage);
    assert(after_failure.start(&value) && value == 4);

    storage.data[0] ^= 1;
    gas::BootSequencer corrupt(storage);
    value = 99;
    assert(!corrupt.start(&value) && value == 99);
    assert(!corrupt.start(nullptr));
}
