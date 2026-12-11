#pragma once

#include "gas_counter.hpp"

#include <mutex>

namespace gas {

enum { GAS_BOOT_RECORD_BYTES = 24 };

class BootStorage {
public:
    virtual ~BootStorage() = default;
    virtual StorageResult read(uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES]) = 0;
    virtual StorageResult write(const uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES]) = 0;
};

/* Один экземпляр на устройство; последовательность подтверждается до публикации. */
class BootSequencer {
public:
    explicit BootSequencer(BootStorage& storage) : storage_(storage) {}
    bool start(uint64_t* sequence);

private:
    BootStorage& storage_;
    std::mutex mutex_;
    bool attempted_ = false;
    bool ready_ = false;
    uint64_t sequence_ = 0;
};
}
