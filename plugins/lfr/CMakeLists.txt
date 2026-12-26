# lfr: six slewed random LFOs. Only for the disting NT so far (nt/, built for the module by
# nt/Makefile): there is no VST3 plug-in, and this file builds the tests.
project(Lfr VERSION 0.34.0.0)

add_library(lfr_core INTERFACE) # (header-only: nt/LfrEngine.h)
target_include_directories(lfr_core INTERFACE ${CMAKE_SOURCE_DIR}/plugins)
target_link_libraries(lfr_core INTERFACE pluginkit_core)

if(NOT MSVC) # (it is written for GCC, the module's compiler, and Clang)
    add_executable(lfr_nt_tests nt/tests/nt_tests.cpp)
    target_include_directories(lfr_nt_tests PRIVATE ${CMAKE_SOURCE_DIR}/third_party/distingnt/include)
    target_link_libraries(lfr_nt_tests PRIVATE lfr_core)
    add_test(NAME lfr_nt COMMAND lfr_nt_tests)
endif()
