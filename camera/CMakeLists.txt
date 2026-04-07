cmake_minimum_required(VERSION 3.10)

project(camera LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

find_path(X264_INCLUDE_DIR
    NAMES x264.h
    HINTS ${X264_ROOT}
    PATH_SUFFIXES
        include
        include/aarch64-linux-gnu
)

find_library(X264_LIBRARY
    NAMES x264
    HINTS ${X264_ROOT}
    PATH_SUFFIXES
        lib
        lib64
        lib/aarch64-linux-gnu
)

if(NOT X264_INCLUDE_DIR OR NOT X264_LIBRARY)
    message(FATAL_ERROR
        "x264 not found. Please install target x264 into the sysroot, or pass -DX264_ROOT=/path/to/x264"
    )
endif()

add_executable(camera
    src/main.cpp
    src/CameraDevice.cpp
    src/H264Encoder.cpp
    src/RingBuffer.cpp
)

target_include_directories(camera
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${X264_INCLUDE_DIR}
)

target_link_libraries(camera
    PRIVATE
        ${X264_LIBRARY}
        Threads::Threads
        ${CMAKE_DL_LIBS}
        m
)
