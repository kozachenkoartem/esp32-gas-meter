idf_component_register(
    SRCS "main.cpp"
         "../shared/esp-device-components/examples/managed_device/main/mqtt_settings.cpp"
         "../shared/esp-device-components/examples/managed_device/main/portal_settings.cpp"
    INCLUDE_DIRS "../shared/esp-device-components/examples/managed_device/main"
    REQUIRES device_storage device_tls device_auth device_network device_ota device_web
             device_time device_mqtt esp_https_server esp_wifi gas_core)
