cmake_minimum_required(VERSION 3.25)
project(api_gateway LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(fmt CONFIG REQUIRED)
find_package(Boost CONFIG REQUIRED COMPONENTS asio beast uuid)
find_package(GTest CONFIG REQUIRED)
find_package(yaml-cpp CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(gateway_core STATIC
    src/core/router.cpp
    src/core/address.cpp
    src/core/config_validator.cpp
    src/core/headers.cpp
    src/core/rate_limiting/algorithms/token_bucket.cpp
    src/core/rate_limiting/algorithm_factory.cpp
    src/core/rate_limiting/rate_limiter.cpp
    src/core/load_balancing/algorithm_factory.cpp
    src/core/load_balancing/upstream_selector.cpp
    src/core/metrics.cpp
)

target_include_directories(gateway_core PUBLIC src)

add_library(gateway_config STATIC
    src/config/yaml_loader.cpp
)
target_link_libraries(gateway_config
    PUBLIC gateway_core
    PRIVATE yaml-cpp::yaml-cpp
)

add_executable(gateway 
    src/main.cpp
    src/net/http_server.cpp
    src/net/upstream_client.cpp
    src/net/proxy_headers.cpp
    src/net/connection_pool.cpp
    src/net/access_log.cpp
    src/net/monitoring_server.cpp
)
target_compile_definitions(gateway PRIVATE BOOST_ASIO_NO_DEPRECATED)
target_link_libraries(gateway PRIVATE
    gateway_core
    gateway_config
    fmt::fmt
    spdlog::spdlog
    nlohmann_json::nlohmann_json
    Boost::asio
    Boost::beast
    Boost::uuid
)

enable_testing()

add_executable(core_tests
    tests/core/router_test.cpp
    tests/core/address_test.cpp
    tests/core/config_validator_test.cpp
    tests/core/headers_test.cpp
    tests/core/token_bucket_test.cpp
    tests/core/rate_limiter_test.cpp
    tests/core/upstream_selector_test.cpp
    tests/core/metrics_test.cpp
)

target_link_libraries(core_tests PRIVATE gateway_core GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(core_tests)

add_executable(config_tests
    tests/config/yaml_loader_test.cpp
)

target_link_libraries(config_tests PRIVATE gateway_config GTest::gtest_main)

gtest_discover_tests(config_tests)