idf_component_register(SRCS "gas_math.c" "gas_record.c" "gas_counter.cpp" "gas_nvs.cpp" "gas_ota.cpp" "gas_boot.cpp" "gas_capture.cpp" "gas_wire.cpp" INCLUDE_DIRS "include"
                       REQUIRES device_ota PRIV_REQUIRES nvs_flash)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
