cmake_minimum_required(VERSION 3.22.1)
project(gitarafx C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)

# Silniki efektów są wspólne z wtyczką na iPhone'a (chorus) i testowane osobno na Linuksie.
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../..)
set(CHORUS_DSP ${ROOT}/../chorus-auv3/DSP)
set(LOFI_DSP ${ROOT}/dsp)

find_package(oboe REQUIRED CONFIG)

add_library(gitarafx SHARED
    AudioEngine.cpp
    FxChain.cpp
    Recorder.cpp
    jni.cpp
    ${CHORUS_DSP}/ChorusDSP.c
    ${LOFI_DSP}/LofiDSP.c)

target_include_directories(gitarafx PRIVATE ${CHORUS_DSP} ${LOFI_DSP})
target_compile_options(gitarafx PRIVATE -Wall -O3)
target_link_libraries(gitarafx oboe::oboe android log)
