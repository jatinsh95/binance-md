cmake_minimum_required(VERSION 3.16)

# ---------- Common project sources ----------
set(COMMON_SOURCES
    ${CMAKE_SOURCE_DIR}/src/order_book.cpp
    ${CMAKE_SOURCE_DIR}/src/market_data_writer.cpp
    ${CMAKE_SOURCE_DIR}/src/lob_writer.cpp
    ${CMAKE_SOURCE_DIR}/src/metrics.cpp
)

# ---------- Common include dirs ----------
set(COMMON_INCLUDES
    ${CMAKE_SOURCE_DIR}/includes
)

# ---------- Test 1 ----------
add_executable(test_order_book
    test_order_book.cpp
    ${COMMON_SOURCES}
)

target_include_directories(test_order_book PRIVATE
    ${COMMON_INCLUDES}
)

target_link_libraries(test_order_book PRIVATE
    Threads::Threads
)

add_test(NAME test_order_book COMMAND test_order_book)

# ---------- Test 2 ----------
add_executable(test_csv_escape
    test_csv_escape.cpp
    ${COMMON_SOURCES}
)

target_include_directories(test_csv_escape PRIVATE
    ${COMMON_INCLUDES}
)

target_link_libraries(test_csv_escape PRIVATE
    Threads::Threads
)

add_test(NAME test_csv_escape COMMAND test_csv_escape)

# ---------- Test 3 ----------
add_executable(test_scaling
    test_scaling.cpp
    ${COMMON_SOURCES}
)

target_include_directories(test_scaling PRIVATE
    ${COMMON_INCLUDES}
)

target_link_libraries(test_scaling PRIVATE
    Threads::Threads
)

add_test(NAME test_scaling COMMAND test_scaling)
