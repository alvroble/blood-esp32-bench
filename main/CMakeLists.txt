# Builds the kernels four ways into one app:
#   blood    Blood, with the port that $BLOOD names
#   clang    C, with the clang that Blood uses ($BLOOD_CC), the same -O and the same CPU flags
#   checked  as `clang`, with the index and overflow checks that Blood does by default
#   gcc      C, with ESP-IDF's GCC at -O2
#
# BENCH_OPT is the -O of the first three: 3 (default) or s.
idf_component_register(SRCS "main.c" "../c/kernels_gcc.c" PRIV_REQUIRES esp_timer)

set(root "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(out "${CMAKE_CURRENT_BINARY_DIR}/kernels")
file(MAKE_DIRECTORY "${out}")

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    foreach(name BLOOD BLOOD_CC BLOOD_STD_STORE)
        if(NOT DEFINED ENV{${name}})
            message(FATAL_ERROR "Set ${name}; README.md says how")
        endif()
    endforeach()
endif()
set(opt 3)
if(DEFINED ENV{BENCH_OPT})
    set(opt $ENV{BENCH_OPT})
endif()
set(port "unnamed")
if(DEFINED ENV{BENCH_PORT})
    set(port $ENV{BENCH_PORT})
endif()

# The flags both ports give clang for each chip.
if(IDF_TARGET STREQUAL "esp32s3")
    set(cpu --target=xtensa-esp-unknown-elf -mcpu=esp32s3)
elseif(IDF_TARGET STREQUAL "esp32p4")
    set(cpu --target=riscv32-esp-unknown-elf -march=rv32imafc_zicsr_zifencei -mabi=ilp32f)
else()
    message(FATAL_ERROR "This benchmark runs on esp32s3 and esp32p4")
endif()

# Blood never fuses a multiply and an add, so C may not either: every result must match bit for bit.
set(c_flags ${cpu} -O${opt} -std=gnu17 -ffp-contract=off -ffunction-sections -fdata-sections)
set(checks -fsanitize=signed-integer-overflow,unsigned-integer-overflow
           -fsanitize-trap=signed-integer-overflow,unsigned-integer-overflow)
set_source_files_properties("../c/kernels_gcc.c" PROPERTIES COMPILE_OPTIONS "-O2;-ffp-contract=off")
foreach(variant clang checked)
    set(extra "")
    if(variant STREQUAL "checked")
        set(extra ${checks})
    endif()
    add_custom_command(
        OUTPUT "${out}/${variant}.o"
        COMMAND "$ENV{BLOOD_CC}" ${c_flags} ${extra} -c "${root}/c/kernels_${variant}.c"
                -o "${out}/${variant}.o"
        DEPENDS "${root}/c/kernels_${variant}.c" "${root}/c/kernels.h"
        VERBATIM)
    target_sources(${COMPONENT_LIB} PRIVATE "${out}/${variant}.o")
endforeach()

# Blood keeps a database next to the sources, so each build works on its own copy.
file(GLOB sources CONFIGURE_DEPENDS "${root}/blood/*.blood")
add_custom_command(
    OUTPUT "${out}/libkernels.a" "${out}/kernels.h"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${root}/blood" "${out}/blood"
    COMMAND ${CMAKE_COMMAND} -E chdir "${out}/blood"
            "$ENV{BLOOD}" build . --emit staticlib --opt ${opt} --target ${IDF_TARGET}
            -o "${out}/libkernels.a" --emit-header "${out}/kernels.h"
    DEPENDS ${sources} "$ENV{BLOOD}"
    VERBATIM)
add_custom_target(blood_kernels DEPENDS "${out}/libkernels.a" "${out}/kernels.h")
add_dependencies(${COMPONENT_LIB} blood_kernels)
add_prebuilt_library(kernels "${out}/libkernels.a" REQUIRES esp_rom)
target_link_libraries(${COMPONENT_LIB} PRIVATE kernels)
target_include_directories(${COMPONENT_LIB} PRIVATE "${out}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE BENCH_PORT="${port}" BENCH_OPT="${opt}")
