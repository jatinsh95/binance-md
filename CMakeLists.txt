cmake_minimum_required(VERSION 3.16)
project(binance_lob_capture LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---- macOS: help CMake find Homebrew packages --------------------------
if(APPLE)
    execute_process(
        COMMAND brew --prefix
        OUTPUT_VARIABLE HOMEBREW_PREFIX
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    message(STATUS "Homebrew prefix: ${HOMEBREW_PREFIX}")

    # OpenSSL
    if(NOT OPENSSL_ROOT_DIR)
        set(OPENSSL_ROOT_DIR "${HOMEBREW_PREFIX}/opt/openssl@3")
    endif()

    # Boost
    if(NOT BOOST_ROOT)
        set(BOOST_ROOT "${HOMEBREW_PREFIX}/opt/boost")
    endif()

    # Tell CMake where to find pkg-config managed libs
    list(APPEND CMAKE_PREFIX_PATH
        "${HOMEBREW_PREFIX}/opt/openssl@3"
        "${HOMEBREW_PREFIX}/opt/boost"
        "${HOMEBREW_PREFIX}/opt/zlib"
    )

    # Suppress "ld: warning: ignoring duplicate libraries" on Apple linker
    add_link_options("-Wl,-no_warn_duplicate_libraries")
endif()

# ---- Compiler flags ----------------------------------------------------
add_compile_options(
    -Wall -Wextra -Wpedantic
    $<$<CONFIG:Release>:-O2>
    $<$<CONFIG:Debug>:-g>
)

# Debug + sanitizers (Linux only; macOS ASan has different runtime)
if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT APPLE)
    add_compile_options(-fsanitize=address,undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

# ---- Dependencies ------------------------------------------------------
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
set(Boost_NO_BOOST_CMAKE ON)
find_package(Boost REQUIRED)
find_package(ZLIB REQUIRED)

# ---- Main executable ---------------------------------------------------
add_executable(binance_capture
    src/main.cpp
    src/websocket_client.cpp
    src/market_data_writer.cpp
    src/order_book.cpp
    src/lob_writer.cpp
    src/config.cpp
    src/metrics.cpp
    src/replay.cpp
)

target_include_directories(binance_capture PRIVATE
    ${CMAKE_SOURCE_DIR}/includes
    ${OPENSSL_INCLUDE_DIR}
    ${Boost_INCLUDE_DIRS}
)

target_link_libraries(binance_capture PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
    ZLIB::ZLIB
)

# macOS needs these frameworks for network + TLS
if(APPLE)
    target_link_libraries(binance_capture PRIVATE
        "-framework CoreFoundation"
        "-framework Security"
    )
endif()

# ---- Tests -------------------------------------------------------------
enable_testing()
add_subdirectory(tests)
