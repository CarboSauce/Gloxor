cmake_minimum_required(VERSION 4.5)
###########
# all ugly variables that had to be set
# thanks to cmake not supporting osdev that much
# feel free to add other hack variables
###########
set(CMAKE_TRY_COMPILE_TARGET_TYPE "STATIC_LIBRARY")
set(CMAKE_SYSTEM_NAME "Generic")
###
set(CMAKE_C_STANDARD 23)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_EXTENSIONS ON)
if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(CMAKE_CXX_COMPILE_OBJECT "${CMAKE_CXX_COMPILE_OBJECT} @<OBJECT>.modmap")
endif()

set(USE_MODULES ON)

project(Gloxor VERSION 1.0 LANGUAGES C CXX ASM_NASM)

include(CMakeOptions.cmake)
include(scripts/get-cpm.cmake)
include(CheckCXXSourceCompiles)


if (NOT DEFINED CXXHEADERS_DIR OR CXXHEADERS_DIR STREQUAL "")
    CPMAddPackage(
        NAME cxxheaders
        GIT_REPOSITORY "https://github.com/CarboSauce/cxx-headers-freestanding.git"
        GIT_TAG "4044351814c538875535f7964cd31ad3bed1c46f"
        DOWNLOAD_ONLY
    )
else()
    set(cxxheaders_SOURCE_DIR ${CXXHEADERS_DIR})
    set(cxxheaders_ADDED ON)
endif()

CPMAddPackage(
    NAME cheaders
    GIT_REPOSITORY "https://github.com/osdev0/freestanding-c-hdrs-gnu.git"
    GIT_TAG "7082a7596238932f20cf0013e8448f74b53e814c"
    DOWNLOAD_ONLY
)

if (cxxheaders_ADDED)
    if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(CXXHEADERS_PREFIX "/libcxx")
    endif()
    set(CMAKE_CXX_STDLIB_MODULES_JSON "${cxxheaders_SOURCE_DIR}${CXXHEADERS_PREFIX}/modules/c++.modules.json")
    set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES "${cxxheaders_SOURCE_DIR}${CXXHEADERS_PREFIX}/include;${CMAKE_SOURCE_DIR}/kernel/;${cheaders_SOURCE_DIR}/${OS_ARCH}/include")
endif()

if (WITH_PIC)
    #set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    list(APPEND KERNEL_COMPILE_FLAGS -fpie)
    list(APPEND KERNEL_LINK_FLAGS -pie)
    #list(APPEND KERNEL_LINK_FLAGS)
else()
    set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
    list(APPEND KERNEL_COMPILE_FLAGS -mcmodel=kernel -fno-pic -fno-pie )
    list(APPEND KERNEL_LINK_FLAGS -no-pie)
endif()

add_compile_definitions(LOG_LEVEL=${LOG_LEVEL})
if (COMPILE_TESTS)
    add_compile_definitions(GLOXTESTING)
endif()
if (FORCE_DEBUG_CHECKS OR CMAKE_BUILD_TYPE EQUAL "DEBUG")
    add_compile_definitions(KERNEL_DEBUG)
endif()


list(APPEND KERNEL_COMPILE_FLAGS
# Used to make linker be willing to put our code in high memory
# alternatively we can use PIE and PIC magic
# red zone is x86_64 abi thing
# in kernel code it needs to be disabled because of interrupts
    -ftls-model=local-exec
    -mno-red-zone
    -fno-stack-protector
    -fno-exceptions
    -fno-rtti
    -fbuiltin
    -fno-threadsafe-statics
    -mgeneral-regs-only
    -mno-mmx
    -mno-sse
    -mno-sse2
    # require popcount
    -mpopcnt
    -nostdlib
    -nostdinc
    -nostdinc++
    -ffreestanding
    -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=/
)
list(APPEND KERNEL_LINK_FLAGS -ffreestanding -nostdlib)

set(GLOX_COMPILE_FLAGS
    $<$<COMPILE_LANG_AND_ID:CXX,Clang,GNU,AppleClang>:$<BUILD_INTERFACE:${KERNEL_COMPILE_FLAGS}>>
    $<$<COMPILE_LANG_AND_ID:C,Clang,GNU,AppleClang>:$<BUILD_INTERFACE:${KERNEL_COMPILE_FLAGS}>>
)

set(WARNING_FLAGS
    $<$<COMPILE_LANG_AND_ID:CXX,Clang,GNU,AppleClang>:$<BUILD_INTERFACE:-Wall;-Wextra>>
)

if (USE_LTO)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ${USE_LTO})
endif()

set(USE_CUSTOM_DEFAULT_ALLOCATOR ON)
add_subdirectory(libraries)
add_subdirectory(kernel)


include(ExternalProject)

set(LIMINE_VERSION "12.9.0")
set(LIMINE_DIR ${OUTPUT_DIR}/limine-binary)
set(LIMINE_ARCHIVE ${OUTPUT_DIR}/limine-${LIMINE_VERSION}-binary.zip)
set(LIMINE_URL "https://github.com/Limine-bootloader/Limine/releases/download/v${LIMINE_VERSION}/limine-binary.zip" "Limine URL to download")

add_custom_target(limine
    COMMAND ${CMAKE_COMMAND}
        -DLIMINE_URL=${LIMINE_URL}
        -DOUTPUT_DIR=${OUTPUT_DIR}
        -DLIMINE_ARCHIVE=${LIMINE_ARCHIVE}
        -DLIMINE_VERSION=${LIMINE_VERSION}
        -DLIMINE_DIR=${LIMINE_DIR}
        -P "${CMAKE_SOURCE_DIR}/scripts/build-limine.cmake"
    OUTPUT "${LIMINE_DIR}/limine"

    VERBATIM
)

set(OS_ISO "${OUTPUT_DIR}/os.iso")
add_custom_command(
    OUTPUT "${OS_ISO}"

    COMMAND "${CMAKE_SOURCE_DIR}/scripts/mklimineimg.sh"
        "$<TARGET_FILE:kernel>"
        "${OUTPUT_DIR}"
        "${LIMINE_DIR}"

    DEPENDS
        kernel
        limine
        "${CMAKE_SOURCE_DIR}/scripts/mklimineimg.sh"
        "${OUTPUT_DIR}/limine.conf"

    VERBATIM
)

add_custom_target(iso DEPENDS "${OS_ISO}" )
add_dependencies(iso kernel limine)

set(QEMU_COMMAND "qemu-system-x86_64" CACHE STRING "Command used to launch QEMU")
set(QEMU_ARGS "" CACHE STRING "Additional args passed to QEMU")
separate_arguments(QEMU_ARGS_LIST NATIVE_COMMAND "${QEMU_ARGS}")
add_custom_target(run-qemu
    COMMAND
        ${CMAKE_CURRENT_SOURCE_DIR}/scripts/run-qemu.sh
        "${QEMU_COMMAND}"
        "${OS_ISO}"
        "${QEMU_ARGS}"
    DEPENDS
        iso
    USES_TERMINAL
)

set(GDB_COMMAND "gdb" CACHE STRING "Command used to launch GDB")
set(GDB_PORT "1234" CACHE STRING "QEMU GDB server port")

add_custom_target(run-qemu-gdb
    COMMAND
        "${CMAKE_COMMAND}" -E env
        "GDB_COMMAND=${GDB_COMMAND}"
        "GDB_PORT=${GDB_PORT}"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run-qemu-gdb.sh"
        "${QEMU_COMMAND}"
        "${OS_ISO}"
        "$<TARGET_FILE:kernel>"
        ${QEMU_ARGS_LIST}
    DEPENDS
        iso
    USES_TERMINAL
)

set(LLDB_COMMAND "gdb" CACHE STRING "Command used to launch LLDB")
add_custom_target(run-qemu-lldb
    COMMAND
        "${CMAKE_COMMAND}" -E env
        "GDB_COMMAND=${LLDB_COMMAND}"
        "GDB_PORT=${GDB_PORT}"
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/run-qemu-lldb.sh"
        "${QEMU_COMMAND}"
        "${OS_ISO}"
        "$<TARGET_FILE:kernel>"
        ${QEMU_ARGS_LIST}
    DEPENDS
        iso
    USES_TERMINAL
)
