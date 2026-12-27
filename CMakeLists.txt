cmake_minimum_required(VERSION 3.16)
project(RecompTools LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Recomp requires a 64-bit compiler target; 32-bit builds are not supported.")
endif()
include(CheckCXXSourceCompiles)
check_cxx_source_compiles([=[
#if defined(_M_ARM64EC) || (!defined(__x86_64__) && !defined(_M_X64))
#error Native x86-64 target required
#endif
static_assert(sizeof(void*) == 8, "64-bit pointers required");
int main() { return 0; }
]=] RECOMP_NATIVE_X64)
if(NOT RECOMP_NATIVE_X64)
    message(FATAL_ERROR "Recomp requires a native x86-64 compiler target.")
endif()
add_library(recomp_le STATIC src/le.cpp src/sha256.cpp src/fixups.cpp)
target_include_directories(recomp_le PUBLIC include)
target_compile_features(recomp_le PUBLIC cxx_std_17)
set_target_properties(recomp_le PROPERTIES CXX_EXTENSIONS OFF)
add_executable(le-tool src/main.cpp)
target_link_libraries(le-tool PRIVATE recomp_le)
include(CTest)
if(BUILD_TESTING)
    add_executable(host-tests tests/test_host.cpp)
    target_include_directories(host-tests PRIVATE include)
    target_compile_features(host-tests PRIVATE cxx_std_17)
    add_test(NAME host-tests COMMAND host-tests)
endif()
if(BUILD_TESTING)
    add_executable(le-tests tests/test_le.cpp)
    target_link_libraries(le-tests PRIVATE recomp_le)
    add_test(NAME le-tests COMMAND le-tests)
endif()

# Generic x86 analysis interface; Zydis is opt-in and not fetched automatically.
add_library(recomp_x86 STATIC src/x86.cpp)
target_include_directories(recomp_x86 PUBLIC include)
target_compile_features(recomp_x86 PUBLIC cxx_std_17)
set_target_properties(recomp_x86 PROPERTIES CXX_EXTENSIONS OFF)

if(BUILD_TESTING)
    add_executable(x86-tests tests/test_x86.cpp)
    target_link_libraries(x86-tests PRIVATE recomp_x86)
    add_test(NAME x86-tests COMMAND x86-tests)
endif()

option(RECOMP_WITH_ZYDIS "Build the optional Zydis 4 x86 decoder" OFF)
if(RECOMP_WITH_ZYDIS)
    find_package(zydis 4 CONFIG REQUIRED)
    add_library(recomp_zydis STATIC src/x86_zydis.cpp)
    target_link_libraries(recomp_zydis PUBLIC recomp_x86 PRIVATE Zydis::Zydis)
    add_executable(x86-tool src/x86_main.cpp)
    target_link_libraries(x86-tool PRIVATE recomp_zydis)
    if(BUILD_TESTING)
        add_executable(zydis-tests tests/test_zydis.cpp)
        target_link_libraries(zydis-tests PRIVATE recomp_zydis)
        add_test(NAME zydis-tests COMMAND zydis-tests)
    endif()
endif()

# Checked 32-bit logical addresses, hosted in a native x86-64 process.
add_library(recomp_memory STATIC src/memory.cpp)
target_include_directories(recomp_memory PUBLIC include)
target_compile_features(recomp_memory PUBLIC cxx_std_17)
set_target_properties(recomp_memory PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
    add_executable(memory-tests tests/test_memory.cpp)
    target_link_libraries(memory-tests PRIVATE recomp_memory)
    add_test(NAME memory-tests COMMAND memory-tests)
endif()

# Generic x86 architectural state and ALU helpers; no instruction execution.
add_library(recomp_cpu STATIC src/cpu.cpp)
target_link_libraries(recomp_cpu PUBLIC recomp_memory)
target_compile_features(recomp_cpu PUBLIC cxx_std_17)
set_target_properties(recomp_cpu PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
    add_executable(cpu-tests tests/test_cpu.cpp)
    target_link_libraries(cpu-tests PRIVATE recomp_cpu)
    add_test(NAME cpu-tests COMMAND cpu-tests)
endif()

# Compare the generic byte shift/rotate helpers with the host CPU on Linux.
# The asm oracle is optional; the portable tests run on Windows/MSVC as well.
if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    add_executable(cpu-native-tests tests/test_cpu_native.cpp)
    target_link_libraries(cpu-native-tests PRIVATE recomp_cpu)
    target_compile_options(cpu-native-tests PRIVATE -mno-red-zone)
    add_test(NAME cpu-native-tests COMMAND cpu-native-tests)
endif()

# Explicit x87 data format and checked stack state; no floating-point ALU.
add_library(recomp_x87 STATIC src/x87.cpp)
target_include_directories(recomp_x87 PUBLIC include)
target_compile_features(recomp_x87 PUBLIC cxx_std_17)
set_target_properties(recomp_x87 PROPERTIES CXX_EXTENSIONS OFF)
if(BUILD_TESTING)
    add_executable(x87-tests tests/test_x87.cpp)
    target_link_libraries(x87-tests PRIVATE recomp_x87)
    add_test(NAME x87-tests COMMAND x87-tests)
endif()
