cmake_minimum_required(VERSION 3.20)
project(lockfree_l3_orderbook_arena LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(l3_book_bench src/main.cpp)
target_include_directories(l3_book_bench PRIVATE include)

if (MSVC)
  target_compile_options(l3_book_bench PRIVATE /O2 /W4)
else()
  target_compile_options(l3_book_bench PRIVATE -O3 -march=native -Wall -Wextra -Wpedantic)
endif()
