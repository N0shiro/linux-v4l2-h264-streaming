cmake_minimum_required(VERSION 3.10)

project(camera LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_SKIP_RPATH TRUE)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

set(ROCKIT_ROOT "/home/vanilla/sdk/output/out/media_out" CACHE PATH
    "Rockchip media output root, containing include/ and lib/")

find_path(ROCKIT_INCLUDE_DIR
    NAMES rk_mpi_venc.h
    HINTS ${ROCKIT_ROOT}
    PATH_SUFFIXES
        include
        usr/include
    NO_CMAKE_FIND_ROOT_PATH
)

find_library(ROCKIT_LIBRARY
    NAMES rockit
    HINTS ${ROCKIT_ROOT}
    PATH_SUFFIXES
        lib
        usr/lib
    NO_CMAKE_FIND_ROOT_PATH
)

find_library(ROCKCHIP_MPP_LIBRARY
    NAMES rockchip_mpp
    HINTS ${ROCKIT_ROOT}
    PATH_SUFFIXES
        lib
        usr/lib
    NO_CMAKE_FIND_ROOT_PATH
)

find_library(DRM_LIBRARY
    NAMES drm
    HINTS
        ${ROCKIT_ROOT}
        ${ROCKIT_ROOT}/root/usr
    PATH_SUFFIXES
        lib
        usr/lib
    NO_CMAKE_FIND_ROOT_PATH
)

find_library(ASOUND_LIBRARY
    NAMES asound
    HINTS
        ${ROCKIT_ROOT}
        ${ROCKIT_ROOT}/root/usr
    PATH_SUFFIXES
        lib
        usr/lib
    NO_CMAKE_FIND_ROOT_PATH
)

find_library(RKAIQ_LIBRARY
    NAMES rkaiq
    HINTS ${ROCKIT_ROOT}
    PATH_SUFFIXES
        lib
        usr/lib
    NO_CMAKE_FIND_ROOT_PATH
)

if(NOT ROCKIT_INCLUDE_DIR OR NOT ROCKIT_LIBRARY OR NOT ROCKCHIP_MPP_LIBRARY OR NOT DRM_LIBRARY OR NOT ASOUND_LIBRARY OR NOT RKAIQ_LIBRARY)
    message(FATAL_ERROR
        "Rockchip media/AIQ libraries not found. Pass -DROCKIT_ROOT=/path/to/sdk/output/out/media_out"
    )
endif()

add_executable(camera
    src/main.cpp
    src/CameraDevice.cpp
    src/H264Encoder.cpp
    src/IspController.cpp
    src/RingBuffer.cpp
)

target_include_directories(camera
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${ROCKIT_INCLUDE_DIR}
        ${ROCKIT_INCLUDE_DIR}/rkaiq
)

target_link_libraries(camera
    PRIVATE
        ${ROCKIT_LIBRARY}
        ${ROCKCHIP_MPP_LIBRARY}
        ${DRM_LIBRARY}
        ${ASOUND_LIBRARY}
        ${RKAIQ_LIBRARY}
        Threads::Threads
        ${CMAKE_DL_LIBS}
        m
)
