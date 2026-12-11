cmake_minimum_required(VERSION 3.16)
project(gas_core_tests LANGUAGES C CXX)
enable_testing()
find_package(Threads REQUIRED)
add_library(gas_core_host STATIC ../../components/gas_core/gas_math.c
    ../../components/gas_core/gas_record.c ../../components/gas_core/gas_counter.cpp
    ../../components/gas_core/gas_boot.cpp ../../components/gas_core/gas_capture.cpp ../../components/gas_core/gas_wire.cpp)
target_include_directories(gas_core_host PUBLIC ../../components/gas_core/include
    ../../shared/esp-device-components/components/device_storage/include)
target_compile_features(gas_core_host PUBLIC cxx_std_17)
target_compile_options(gas_core_host PRIVATE -Wall -Wextra -Werror)
target_link_libraries(gas_core_host PUBLIC Threads::Threads)
foreach(test gas_math gas_record gas_counter gas_boot gas_capture gas_wire)
    if(test STREQUAL "gas_counter" OR test STREQUAL "gas_boot" OR test STREQUAL "gas_capture" OR test STREQUAL "gas_wire")
        set(source "../${test}_test.cpp")
    else()
        set(source "../${test}_test.c")
    endif()
    add_executable(${test}_test ${source})
    target_compile_options(${test}_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_libraries(${test}_test PRIVATE gas_core_host)
    add_test(NAME ${test} COMMAND ${test}_test)
endforeach()
add_executable(gas_nvs_test ../gas_nvs_test.cpp ../../components/gas_core/gas_nvs.cpp
    ../../shared/esp-device-components/components/device_storage/tests/fake_nvs.cpp)
target_include_directories(gas_nvs_test PRIVATE ../../components/gas_core/include
    ../../shared/esp-device-components/components/device_storage/tests
    ../../shared/esp-device-components/components/device_storage/tests/fake_esp)
target_compile_features(gas_nvs_test PRIVATE cxx_std_17)
target_compile_options(gas_nvs_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(gas_nvs_test PRIVATE Threads::Threads)
add_test(NAME gas_nvs COMMAND gas_nvs_test)
add_executable(gas_ota_test ../gas_ota_test.cpp ../../components/gas_core/gas_ota.cpp
    ../../shared/esp-device-components/components/device_ota/src/transaction.cpp)
target_include_directories(gas_ota_test PRIVATE ../../components/gas_core/include
    ../../shared/esp-device-components/components/device_ota/include)
target_compile_features(gas_ota_test PRIVATE cxx_std_17)
target_compile_options(gas_ota_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME gas_ota COMMAND gas_ota_test)
