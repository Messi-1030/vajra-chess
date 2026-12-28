cmake_minimum_required(VERSION 3.22.1)
project(vajra_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(vajra SHARED vajra_ffi.cpp)
target_include_directories(vajra PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_options(vajra PRIVATE
    -O3
    -fvisibility=hidden
    -ffunction-sections
    -fdata-sections
    -Wno-unused-function
    -Wno-unused-variable
)

# Google Play mandatory 16 KB ELF page alignment
target_link_options(vajra PRIVATE
    -Wl,-z,max-page-size=16384
    -Wl,--gc-sections
)

find_library(log-lib log)
target_link_libraries(vajra ${log-lib})
