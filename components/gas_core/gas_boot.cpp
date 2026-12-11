#include "gas_boot.hpp"

#include <cstring>

namespace gas {
namespace {
constexpr uint8_t kVersion = 1;
constexpr size_t kValueOffset = 8;
constexpr size_t kChecksumOffset = GAS_BOOT_RECORD_BYTES - 4;

uint32_t checksum(const uint8_t* bytes, size_t size)
{
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= *bytes++;
        for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1)));
    }
    return ~crc;
}

void put(uint8_t* bytes, uint64_t value, size_t size)
{
    for (size_t i = 0; i < size; ++i) { bytes[i] = static_cast<uint8_t>(value); value >>= 8; }
}

uint64_t get(const uint8_t* bytes, size_t size)
{
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i) value |= static_cast<uint64_t>(bytes[i]) << (8 * i);
    return value;
}

bool decode(const uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES], uint64_t* value)
{
    if (std::memcmp(bytes, "GBT1", 4) || bytes[4] != kVersion || bytes[5] || bytes[6] || bytes[7] ||
        bytes[16] || bytes[17] || bytes[18] || bytes[19] ||
        get(bytes + kChecksumOffset, 4) != checksum(bytes, kChecksumOffset)) return false;
    const uint64_t decoded = get(bytes + kValueOffset, 8);
    if (!decoded) return false;
    *value = decoded;
    return true;
}

void encode(uint64_t value, uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES])
{
    std::memset(bytes, 0, sizeof(bytes));
    std::memcpy(bytes, "GBT1", 4);
    bytes[4] = kVersion;
    put(bytes + kValueOffset, value, 8);
    put(bytes + kChecksumOffset, checksum(bytes, kChecksumOffset), 4);
}
}

bool BootSequencer::start(uint64_t* sequence)
{
    if (!sequence) return false;
    std::lock_guard<std::mutex> guard(mutex_);
    if (attempted_) {
        if (ready_) *sequence = sequence_;
        return ready_;
    }
    attempted_ = true;
    uint8_t bytes[GAS_BOOT_RECORD_BYTES]{};
    const auto status = storage_.read(bytes);
    uint64_t previous = 0;
    if (status == StorageResult::Ok) {
        if (!decode(bytes, &previous)) return false;
    } else if (status != StorageResult::NotFound) return false;
    if (previous == UINT64_MAX) return false;
    const auto next = previous + 1;
    encode(next, bytes);
    if (storage_.write(bytes) != StorageResult::Ok) return false;
    uint8_t readback[GAS_BOOT_RECORD_BYTES]{};
    if (storage_.read(readback) != StorageResult::Ok || std::memcmp(bytes, readback, sizeof(bytes))) return false;
    sequence_ = next;
    ready_ = true;
    *sequence = next;
    return true;
}
}
