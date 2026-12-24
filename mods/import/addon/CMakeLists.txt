# The importer's add-ons: readers for other games in a .pemod file (WebAssembly), run by WAMR with
# nothing but the functions pe_imp_addon.c offers. See docs/IMPORT_ADDONS.md. In a folder of its own
# because WAMR's build script sets directory-wide options.
include(FetchContent)
FetchContent_Declare(pe_wamr
    URL https://github.com/bytecodealliance/wasm-micro-runtime/archive/0fa421193212b3fb45c7f59ec53662cc2851fcc7.tar.gz   # WAMR-2.4.6
    URL_HASH SHA256=b88e781ec4b27fc568de0f758a87dd1be13e8b275efaa32bcf9d5046493dc9e7 SOURCE_SUBDIR pe-unused)
FetchContent_MakeAvailable(pe_wamr)
string(TOLOWER "${CMAKE_SYSTEM_NAME}" WAMR_BUILD_PLATFORM)
if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64"))
    set(WAMR_BUILD_TARGET AARCH64)
else()
    set(WAMR_BUILD_TARGET X86_64)
endif()
set(WAMR_BUILD_INTERP 1)
set(WAMR_BUILD_FAST_INTERP 0)
set(WAMR_BUILD_AOT 0)
set(WAMR_BUILD_JIT 0)
set(WAMR_BUILD_LIBC_BUILTIN 0)
set(WAMR_BUILD_LIBC_WASI 0)
set(WAMR_BUILD_SIMD 0)
set(WAMR_BUILD_REF_TYPES 1)
set(WAMR_BUILD_BULK_MEMORY 1)
set(WAMR_BUILD_INSTRUCTION_METERING 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)      # checks in the interpreter: no signal handlers in the game
set(WAMR_DISABLE_STACK_HW_BOUND_CHECK 1)
set(WAMR_ROOT_DIR ${pe_wamr_SOURCE_DIR})
include(${WAMR_ROOT_DIR}/build-scripts/runtime_lib.cmake)
list(FILTER WAMR_RUNTIME_LIB_SOURCE EXCLUDE REGEX "win_atomic\\.cpp$")   # C++, and empty without shared memory
if(APPLE)
    # WAMR asks for all its memory as MAP_JIT on Apple silicon, which macOS refuses to a signed release (hardened
    # runtime). An interpreter runs no generated code: the same file without it.
    set(memmap ${WAMR_ROOT_DIR}/core/shared/platform/common/posix/posix_memmap.c)
    file(READ ${memmap} text)
    string(REPLACE "MAP_PRIVATE | MAP_JIT" "MAP_PRIVATE" fixed "${text}")
    if(fixed STREQUAL text)
        message(FATAL_ERROR "WAMR's posix_memmap.c changed: check how it asks for memory on macOS")
    endif()
    file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/pe_wamr_memmap.c CONTENT "${fixed}" @ONLY)
    list(FILTER WAMR_RUNTIME_LIB_SOURCE EXCLUDE REGEX "posix_memmap\\.c$")
    list(APPEND WAMR_RUNTIME_LIB_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/pe_wamr_memmap.c)
endif()
add_library(pe-wamr OBJECT ${WAMR_RUNTIME_LIB_SOURCE})
target_include_directories(pe-wamr INTERFACE ${pe_wamr_SOURCE_DIR}/core/iwasm/include)
set_target_properties(pe-wamr PROPERTIES POSITION_INDEPENDENT_CODE ON C_STANDARD 11 C_EXTENSIONS ON)
if(MSVC)
    target_compile_options(pe-wamr PRIVATE /w)
else()
    target_compile_options(pe-wamr PRIVATE -w)
endif()
if(PE_SANITIZERS)
    # WAMR reads its instance data unaligned on purpose (x86-64 and arm64 allow it).
    target_compile_options(pe-wamr PRIVATE -fno-sanitize=undefined)
endif()
