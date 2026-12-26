cmake_minimum_required(VERSION 3.20)
project(orchestration_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(CURL REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(GTest REQUIRED)

add_library(orch_core src/http.cpp src/llama_client.cpp src/db.cpp)
target_include_directories(orch_core PUBLIC include)
target_link_libraries(orch_core PUBLIC 
    CURL::libcurl 
    nlohmann_json::nlohmann_json
    SQLite::SQLite3)

add_executable(orch_app src/main.cpp)
target_link_libraries(orch_app PRIVATE orch_core)

add_executable(orch_tests tests/llama_client_test.cpp tests/db_test.cpp)
target_link_libraries(orch_tests PRIVATE orch_core GTest::gtest_main GTest::gmock)

enable_testing()
add_test(NAME orch_tests COMMAND orch_tests)
