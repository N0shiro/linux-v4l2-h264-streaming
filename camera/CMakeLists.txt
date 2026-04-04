cmake_minimum_required(VERSION 3.10)

project(camera LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_executable(camera
    src/main.cpp
    src/CameraDevice.cpp
    src/H264Encoder.cpp
    src/RingBuffer.cpp
)

target_include_directories(camera
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(camera
    PRIVATE
        x264
        Threads::Threads
)
