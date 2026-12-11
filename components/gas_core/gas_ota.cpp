#include "gas_ota.hpp"

namespace gas {
bool OtaTarget::begin(size_t size) { return target_.begin(size); }
bool OtaTarget::write(const void* data, size_t size) { return target_.write(data, size); }
bool OtaTarget::finish() { return target_.finish(); }
size_t OtaTarget::image_size() const { return target_.image_size(); }
void OtaTarget::reject_image() { target_.reject_image(); }
void OtaTarget::abort() { target_.abort(); }

device_ota::OtaSelectionPreparation OtaTarget::prepare_selection()
{
    if (!barrier_.prepare()) return device_ota::OtaSelectionPreparation::Failed;
    const auto result = target_.prepare_selection();
    if (result == device_ota::OtaSelectionPreparation::Failed) barrier_.resume();
    return result;
}

bool OtaTarget::select() { return target_.select(); }
}
