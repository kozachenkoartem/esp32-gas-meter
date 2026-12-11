#include "gas_nvs.hpp"
#include "fake_nvs.hpp"
#include "nvs.h"

#include <cassert>
#include <cstring>
#include <vector>

int main()
{
    fake_nvs::reset();
    gas::NvsRecordStorage storage;
    uint8_t bytes[GAS_RECORD_BYTES];
    std::memset(bytes, 0x55, sizeof(bytes));
    assert(storage.read(bytes) == gas::StorageResult::NotFound);
    for (auto byte : bytes) assert(byte == 0x55);

    uint8_t value[GAS_RECORD_BYTES];
    std::memset(value, 0x42, sizeof(value));
    assert(storage.write(value) == gas::StorageResult::Ok);
    assert(storage.read(bytes) == gas::StorageResult::Ok && !std::memcmp(bytes, value, sizeof(bytes)));
    gas::NvsBootStorage boot;
    uint8_t boot_bytes[gas::GAS_BOOT_RECORD_BYTES]{};
    assert(boot.read(boot_bytes) == gas::StorageResult::NotFound);
    std::memset(boot_bytes, 0x31, sizeof(boot_bytes));
    assert(boot.write(boot_bytes) == gas::StorageResult::Ok);
    std::memset(boot_bytes, 0, sizeof(boot_bytes));
    assert(boot.read(boot_bytes) == gas::StorageResult::Ok && boot_bytes[0] == 0x31);
    assert(storage.read(bytes) == gas::StorageResult::Ok && !std::memcmp(bytes, value, sizeof(bytes)));

    uint8_t replacement[GAS_RECORD_BYTES];
    std::memset(replacement, 0x77, sizeof(replacement));
    fake_nvs::fail_next_commit(false);
    assert(storage.write(replacement) == gas::StorageResult::Failed);
    assert(storage.read(bytes) == gas::StorageResult::Ok && !std::memcmp(bytes, value, sizeof(bytes)));
    fake_nvs::fail_next_commit(true);
    assert(storage.write(replacement) == gas::StorageResult::Failed);
    assert(storage.read(bytes) == gas::StorageResult::Ok && !std::memcmp(bytes, replacement, sizeof(bytes)));

    nvs_handle_t handle = 0;
    assert(nvs_open("gas_meter", NVS_READWRITE, &handle) == ESP_OK);
    const std::vector<uint8_t> oversized(32768, 0x11);
    assert(nvs_set_blob(handle, "gas_record", oversized.data(), oversized.size()) == ESP_OK);
    assert(nvs_commit(handle) == ESP_OK);
    nvs_close(handle);
    std::memset(bytes, 0x55, sizeof(bytes));
    assert(storage.read(bytes) == gas::StorageResult::Corrupt);
    for (auto byte : bytes) assert(byte == 0x55);
}
