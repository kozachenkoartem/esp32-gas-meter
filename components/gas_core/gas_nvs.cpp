#include "gas_nvs.hpp"

#include "nvs.h"

#include <cstring>

namespace gas {
namespace {
constexpr char kNamespace[] = "gas_meter";
constexpr char kRecordKey[] = "gas_record";
constexpr char kBootKey[] = "gas_boot";
static_assert(static_cast<size_t>(GAS_BOOT_RECORD_BYTES) <= static_cast<size_t>(GAS_RECORD_BYTES));

StorageResult convert(esp_err_t error)
{
    if (error == ESP_OK) return StorageResult::Ok;
    if (error == ESP_ERR_NVS_NOT_FOUND) return StorageResult::NotFound;
    if (error == ESP_ERR_NVS_INVALID_LENGTH) return StorageResult::Corrupt;
    return StorageResult::Failed;
}
StorageResult read_fixed(const char* key, uint8_t* bytes, size_t expected)
{
    nvs_handle_t handle = 0;
    auto error = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (error != ESP_OK) return convert(error);
    size_t size = 0;
    error = nvs_get_blob(handle, key, nullptr, &size);
    if (error != ESP_OK) {
        nvs_close(handle);
        return convert(error);
    }
    if (size != expected || expected > GAS_RECORD_BYTES) {
        nvs_close(handle);
        return StorageResult::Corrupt;
    }
    uint8_t bounded[GAS_RECORD_BYTES];
    error = nvs_get_blob(handle, key, bounded, &size);
    nvs_close(handle);
    if (error != ESP_OK) return convert(error);
    if (size != expected) return StorageResult::Corrupt;
    std::memcpy(bytes, bounded, expected);
    return StorageResult::Ok;
}

StorageResult write_fixed(const char* key, const uint8_t* bytes, size_t size)
{
    nvs_handle_t handle = 0;
    auto error = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (error != ESP_OK) return convert(error);
    error = nvs_set_blob(handle, key, bytes, size);
    if (error == ESP_OK) error = nvs_commit(handle);
    nvs_close(handle);
    return convert(error);
}
}

StorageResult NvsRecordStorage::read(uint8_t (&bytes)[GAS_RECORD_BYTES])
{ return read_fixed(kRecordKey, bytes, sizeof(bytes)); }
StorageResult NvsRecordStorage::write(const uint8_t (&bytes)[GAS_RECORD_BYTES])
{ return write_fixed(kRecordKey, bytes, sizeof(bytes)); }
StorageResult NvsBootStorage::read(uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES])
{ return read_fixed(kBootKey, bytes, sizeof(bytes)); }
StorageResult NvsBootStorage::write(const uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES])
{ return write_fixed(kBootKey, bytes, sizeof(bytes)); }
}
