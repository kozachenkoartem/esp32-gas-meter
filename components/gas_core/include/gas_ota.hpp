#pragma once

#include "device_ota/transaction.hpp"

namespace gas {

/* Реализация обрабатывает очередь и сохраняет снимок; при неопределённой записи
   prepare() может вернуть false, оставив приём остановленным до восстановления. */
class OtaBarrier {
public:
    virtual ~OtaBarrier() = default;
    virtual bool prepare() = 0;
    virtual void resume() = 0;
};

class OtaTarget final : public device_ota::OtaTarget {
public:
    OtaTarget(device_ota::OtaTarget& target, OtaBarrier& barrier) : target_(target), barrier_(barrier) {}
    bool begin(size_t size) override;
    bool write(const void* data, size_t size) override;
    bool finish() override;
    size_t image_size() const override;
    void reject_image() override;
    void abort() override;
    device_ota::OtaSelectionPreparation prepare_selection() override;
    bool select() override;

private:
    device_ota::OtaTarget& target_;
    OtaBarrier& barrier_;
};
}
