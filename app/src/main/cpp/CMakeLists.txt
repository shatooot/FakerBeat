cmake_minimum_required(VERSION 3.22.1)
project(mastering_native LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(
    readerwriterqueue
    GIT_REPOSITORY https://github.com/cameron314/readerwriterqueue.git
    GIT_TAG master
)
FetchContent_MakeAvailable(readerwriterqueue)

find_package(oboe REQUIRED CONFIG)

add_library(mastering_native SHARED
    jni_bridge.cpp
)
target_compile_features(mastering_native PRIVATE cxx_std_20)
target_include_directories(mastering_native PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mastering_native PRIVATE oboe::oboe readerwriterqueue log)
