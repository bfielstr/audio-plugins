# splitr: a high-pass and a low-pass side by side. Only for the disting NT so far (nt/, built for the module by
# nt/Makefile): there is no VST3 plug-in, and this file builds the tests.
project(Splitr VERSION 0.34.0.0)

add_library(splitr_core INTERFACE) # (header-only: nt/SplitrEngine.h)
target_include_directories(splitr_core INTERFACE ${CMAKE_SOURCE_DIR}/plugins)
target_link_libraries(splitr_core INTERFACE pluginkit_core)

if(NOT MSVC) # (it is written for GCC, the module's compiler, and Clang)
    add_executable(splitr_nt_tests nt/tests/nt_tests.cpp)
    target_include_directories(splitr_nt_tests PRIVATE ${CMAKE_SOURCE_DIR}/third_party/distingnt/include)
    target_link_libraries(splitr_nt_tests PRIVATE splitr_core)
    add_test(NAME splitr_nt COMMAND splitr_nt_tests)
endif()
