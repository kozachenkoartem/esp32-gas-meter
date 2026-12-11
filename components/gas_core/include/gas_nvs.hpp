#pragma once

#include "gas_counter.hpp"
#include "gas_boot.hpp"

namespace gas {

/* NVS должен быть инициализирован приложением до обращения к этому хранилищу. */
class NvsRecordStorage final : public RecordStorage {
public:
    StorageResult read(uint8_t (&bytes)[GAS_RECORD_BYTES]) override;
    StorageResult write(const uint8_t (&bytes)[GAS_RECORD_BYTES]) override;
};

class NvsBootStorage final : public BootStorage {
public:
    StorageResult read(uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES]) override;
    StorageResult write(const uint8_t (&bytes)[GAS_BOOT_RECORD_BYTES]) override;
};
}
