#include "gas_counter.hpp"
#include "gas_math.h"
#include "gas_nvs.hpp"
#include "gas_ota.hpp"
#include "gas_wire.hpp"
#include "portal_settings.hpp"
#include "device_web/auth_http.hpp"
#include "device_web/json.hpp"

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include <atomic>
#include <charconv>
#include <cstring>
#include <map>
#include <new>

namespace {
constexpr char kGasLogTag[] = "gas_meter";
constexpr uint64_t kPulseIntervalMs = 5000;
constexpr uint64_t kActiveMs = 60000;
constexpr uint64_t kPauseMs = 240000;
constexpr uint64_t kPublishIntervalMs = 10000;
constexpr uint64_t kTestMlPerPulse = 10000;

std::string id_hex(const uint8_t (&id)[GAS_ID_BYTES])
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(GAS_ID_BYTES * 2);
    for (const auto byte : id) { result += digits[byte >> 4]; result += digits[byte & 15]; }
    return result;
}

bool parse_id(const std::string& value, uint8_t (&id)[GAS_ID_BYTES])
{
    if (value.size() != GAS_ID_BYTES * 2) return false;
    auto digit = [](char c) -> int { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i < GAS_ID_BYTES; ++i) {
        const auto high = digit(value[i * 2]), low = digit(value[i * 2 + 1]);
        if (high < 0 || low < 0) return false;
        id[i] = static_cast<uint8_t>((high << 4) | low);
    }
    return true;
}

uint64_t current_us(void*) { return static_cast<uint64_t>(esp_timer_get_time()); }

class Runtime final : public gas::OtaBarrier {
public:
    bool initialize()
    {
        const auto status = counter_.restore();
        if (status != gas::CounterState::Ready && status != gas::CounterState::Uncommissioned) return false;
        if (!boot_.start(&boot_sequence_)) return false;
        esp_fill_random(boot_id_, sizeof(boot_id_));
#if CONFIG_GAS_TEST_GENERATOR
        if (status == gas::CounterState::Uncommissioned) {
            uint8_t epoch[GAS_ID_BYTES], operation[GAS_ID_BYTES];
            esp_fill_random(epoch, sizeof(epoch));
            esp_fill_random(operation, sizeof(operation));
            if (counter_.commission(0, kTestMlPerPulse, epoch, operation) != gas::CounterResult::Ok) return false;
        }
#endif
        const auto now = static_cast<uint64_t>(esp_timer_get_time() / 1000);
        checkpoint_ = new (&checkpoint_storage_) gas::PeriodicCheckpoint(counter_, now);
        active_end_ = now + kActiveMs;
        next_pulse_ = now + kPulseIntervalMs;
        initialized_.store(true);
        return true;
    }

    void ready(managed_example::PortalSettings& portal) { portal_ = &portal; }

    void poll(uint64_t now)
    {
        if (!initialized_.load()) return;
#if CONFIG_GAS_TEST_GENERATOR
        if (!counter_.snapshot().paused && now >= next_pulse_) {
            if (counter_.pulse() == gas::CounterResult::Ok) {
                ESP_LOGI(kGasLogTag, "TEST pulse accepted");
                next_pulse_ += kPulseIntervalMs;
                if (next_pulse_ > active_end_) {
                    next_pulse_ = active_end_ + kPauseMs + kPulseIntervalMs;
                    active_end_ += kActiveMs + kPauseMs;
                }
            }
        }
#endif
        if (checkpoint_->poll(now) == gas::CounterResult::StorageUncertain)
            ESP_LOGE(kGasLogTag, "Gas checkpoint failed");
        if (!portal_ || now < next_publish_) return;
        next_publish_ = now + kPublishIntervalMs;
        if (sequence_ == UINT64_MAX) return;
        gas::WireState state;
        state.device_id = CONFIG_MANAGED_DEVICE_HOSTNAME;
        std::memcpy(state.boot_id, boot_id_, sizeof(boot_id_));
        state.boot_sequence = boot_sequence_;
        state.sequence = ++sequence_;
#if CONFIG_GAS_TEST_GENERATOR
        state.source = gas::Source::Synthetic;
#else
        state.source = gas::Source::None;
#endif
        state.counter = counter_.snapshot();
        const auto payload = gas::encode_state(state);
        if (!payload.empty()) portal_->publish_state(payload);
    }

    bool prepare() override
    {
        if (!initialized_.load()) return true;
        if (counter_.snapshot().state == gas::CounterState::Uncommissioned) return true;
        return counter_.prepare_restart() == gas::CounterResult::Ok;
    }
    void resume() override { if (initialized_.load()) counter_.resume(); }

    std::string status() const
    {
        const auto snapshot = counter_.snapshot();
        uint64_t total = 0;
        char formatted[32]{};
        const bool available = snapshot.state == gas::CounterState::Ready && snapshot.authoritative &&
            gas_total_ml(snapshot.record.baseline_ml, snapshot.record.pulse_count, snapshot.record.ml_per_pulse, &total) &&
            gas_format_m3(total, formatted, sizeof(formatted));
        return "{\"revision\":\"" + std::to_string(snapshot.record.revision) + "\",\"epoch\":\"" +
            id_hex(snapshot.record.epoch) + "\",\"reading\":" + (available ? device_web::json_quote(formatted) : "null") + "}";
    }

    gas::CounterResult correct(uint64_t revision, const uint8_t (&epoch)[GAS_ID_BYTES],
                               const uint8_t (&operation)[GAS_ID_BYTES], uint64_t reading)
    {
        if (!initialized_.load()) return gas::CounterResult::Unavailable;
        uint8_t next_epoch[GAS_ID_BYTES];
        esp_fill_random(next_epoch, sizeof(next_epoch));
        if (!revision) {
            if (counter_.snapshot().state != gas::CounterState::Uncommissioned) return gas::CounterResult::Conflict;
            return counter_.commission(reading, kTestMlPerPulse, next_epoch, operation);
        }
        return counter_.correct(revision, epoch, operation, next_epoch, boot_id_, reading, current_us, nullptr);
    }

private:
    gas::NvsRecordStorage storage_;
    gas::Counter counter_{storage_};
    gas::NvsBootStorage boot_storage_;
    gas::BootSequencer boot_{boot_storage_};
    alignas(gas::PeriodicCheckpoint) unsigned char checkpoint_storage_[sizeof(gas::PeriodicCheckpoint)]{};
    gas::PeriodicCheckpoint* checkpoint_ = nullptr;
    managed_example::PortalSettings* portal_ = nullptr;
    std::atomic<bool> initialized_{false};
    uint8_t boot_id_[GAS_ID_BYTES]{};
    uint64_t boot_sequence_ = 0;
    uint64_t sequence_ = 0;
    uint64_t active_end_ = 0;
    uint64_t next_pulse_ = 0;
    uint64_t next_publish_ = 0;
};

Runtime runtime;

esp_err_t gas_response(httpd_req_t* request, const char* status, const std::string& body)
{
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_send(request, body.data(), body.size());
}

esp_err_t gas_handler(httpd_req_t* request)
{
    auto& auth = *static_cast<device_web::AuthHttp*>(request->user_ctx);
    const bool mutation = request->method == HTTP_POST;
    if (mutation && !auth.same_origin(request)) return gas_response(request, "403 Forbidden", "{\"error\":\"Cross-origin request denied\"}");
    const auto access = auth.authorize(request, mutation, false, static_cast<uint64_t>(esp_timer_get_time() / 1000));
    if (access != device_auth::AuthResult::Ok) return auth.reject_access(request, access);
    if (!mutation) return gas_response(request, "200 OK", runtime.status());
    constexpr size_t kMaxBody = 512;
    if (request->content_len <= 0 || static_cast<size_t>(request->content_len) > kMaxBody) {
        httpd_resp_set_hdr(request, "Connection", "close");
        gas_response(request, "413 Payload Too Large", "{\"error\":\"Invalid request size\"}");
        return ESP_FAIL;
    }
    std::string body(request->content_len, '\0');
    for (size_t received = 0; received < body.size();) {
        const int count = httpd_req_recv(request, body.data() + received, body.size() - received);
        if (count <= 0) return ESP_FAIL;
        received += static_cast<size_t>(count);
    }
    const auto length = httpd_req_get_hdr_value_len(request, "Content-Type");
    if (!length || length > 128) return gas_response(request, "400 Bad Request", "{\"error\":\"Invalid content type\"}");
    std::string type(length + 1, '\0');
    if (httpd_req_get_hdr_value_str(request, "Content-Type", type.data(), type.size()) != ESP_OK) return ESP_FAIL;
    type.resize(length);
    std::map<std::string, std::string> fields;
    if (!device_web::parse_json(type, body, {"reading", "revision", "epoch", "operation"}, kMaxBody, &fields) || fields.size() != 4)
        return gas_response(request, "400 Bad Request", "{\"error\":\"Invalid correction\"}");
    uint64_t revision = 0, reading = 0;
    const auto& text = fields["revision"];
    const auto number = std::from_chars(text.data(), text.data() + text.size(), revision);
    uint8_t epoch[GAS_ID_BYTES], operation[GAS_ID_BYTES];
    if (number.ec != std::errc{} || number.ptr != text.data() + text.size() ||
        !gas_parse_m3(fields["reading"].c_str(), &reading) || !parse_id(fields["epoch"], epoch) ||
        !parse_id(fields["operation"], operation))
        return gas_response(request, "400 Bad Request", "{\"error\":\"Invalid correction\"}");
    const auto result = runtime.correct(revision, epoch, operation, reading);
    if (result == gas::CounterResult::Ok || result == gas::CounterResult::Replay)
        return gas_response(request, "200 OK", runtime.status());
    if (result == gas::CounterResult::Conflict)
        return gas_response(request, "409 Conflict", "{\"error\":\"Reading changed; refresh and retry\"}");
    return gas_response(request, "503 Service Unavailable", "{\"error\":\"Gas counter unavailable\"}");
}

bool register_gas_routes(httpd_handle_t server, device_web::AuthHttp& auth)
{
    const httpd_uri_t get = {.uri = "/api/gas", .method = HTTP_GET, .handler = gas_handler, .user_ctx = &auth};
    const httpd_uri_t post = {.uri = "/api/gas", .method = HTTP_POST, .handler = gas_handler, .user_ctx = &auth};
    if (httpd_register_uri_handler(server, &get) != ESP_OK) return false;
    return httpd_register_uri_handler(server, &post) == ESP_OK;
}

constexpr char kGasExtension[] = R"JS(
globalThis.deviceExtension=(root,call,show)=>{
  root.innerHTML='<h2>Gas meter</h2><p id="gasCurrent"></p><form id="gasForm"><label>Meter reading, m³ <input id="gasReading" required inputmode="decimal"></label><button>Save reading</button></form><button id="gasRefresh">Refresh</button>';
  const current=root.querySelector('#gasCurrent'), reading=root.querySelector('#gasReading');
  let state=null,alive=true;
  const refresh=async()=>{const value=await call('/api/gas');if(!alive)return;state=value;current.textContent='Current reading: '+(value.reading===null?'not configured':value.reading+' m³');};
  root.querySelector('#gasRefresh').onclick=()=>refresh().catch(e=>show(e.message));
  root.querySelector('#gasForm').onsubmit=async e=>{e.preventDefault();if(!state)return;const button=e.target.querySelector('button');button.disabled=true;try{const bytes=crypto.getRandomValues(new Uint8Array(16));const operation=Array.from(bytes,b=>b.toString(16).padStart(2,'0')).join('');await call('/api/gas','POST',{reading:reading.value.trim(),revision:state.revision,epoch:state.epoch,operation});show('Reading saved.');await refresh();}catch(error){show(error.message);}finally{button.disabled=false;}};
  refresh().catch(e=>show(e.message));return()=>{alive=false;};
};
)JS";
}

#define MANAGED_DEVICE_PREPARE_RESTART() runtime.prepare()
#define MANAGED_DEVICE_INITIALIZE() runtime.initialize()
#define MANAGED_DEVICE_READY(settings) runtime.ready(settings)
#define MANAGED_DEVICE_POLL(now) runtime.poll(now)
#define MANAGED_DEVICE_OTA_MEMBER gas::OtaTarget guarded_target_{target_, runtime};
#define MANAGED_DEVICE_OTA_TARGET guarded_target_
#define MANAGED_DEVICE_EXTENSION kGasExtension
#define MANAGED_DEVICE_EXTRA_ROUTES 2
#define MANAGED_DEVICE_REGISTER_EXTRA(server, auth) register_gas_routes(server, auth)
#define app_main managed_device_app_main
#include "../shared/esp-device-components/examples/managed_device/main/main.cpp"
#undef app_main

extern "C" void app_main() { managed_device_app_main(); }
