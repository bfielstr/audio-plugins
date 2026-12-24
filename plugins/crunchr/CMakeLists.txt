# crunchr: a multiband tape distortion. Only for the disting NT so far (nt/, built for the module by
# nt/Makefile): there is no VST3 plug-in, and this file builds the tests.
project(Crunchr VERSION 0.34.0.0)

add_library(crunchr_core INTERFACE) # (header-only: nt/CrunchrEngine.h)
target_include_directories(crunchr_core INTERFACE ${CMAKE_SOURCE_DIR}/plugins)
target_link_libraries(crunchr_core INTERFACE pluginkit_core)

if(NOT MSVC) # (it is written for GCC, the module's compiler, and Clang)
    add_executable(crunchr_nt_tests nt/tests/nt_tests.cpp)
    target_include_directories(crunchr_nt_tests PRIVATE ${CMAKE_SOURCE_DIR}/third_party/distingnt/include)
    target_link_libraries(crunchr_nt_tests PRIVATE crunchr_core)
    add_test(NAME crunchr_nt COMMAND crunchr_nt_tests)
endif()
