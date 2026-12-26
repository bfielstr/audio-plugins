# voidr: a huge reverb. Only for the disting NT so far (nt/, built for the module by
# nt/Makefile): there is no VST3 plug-in, and this file builds the tests.
project(Voidr VERSION 0.34.0.0)

add_library(voidr_core INTERFACE) # (header-only: nt/VoidrEngine.h)
target_include_directories(voidr_core INTERFACE ${CMAKE_SOURCE_DIR}/plugins)
target_link_libraries(voidr_core INTERFACE pluginkit_core)

if(NOT MSVC) # (it is written for GCC, the module's compiler, and Clang)
    add_executable(voidr_nt_tests nt/tests/nt_tests.cpp)
    target_include_directories(voidr_nt_tests PRIVATE ${CMAKE_SOURCE_DIR}/third_party/distingnt/include)
    target_link_libraries(voidr_nt_tests PRIVATE voidr_core)
    add_test(NAME voidr_nt COMMAND voidr_nt_tests)
endif()
