# boot.dol: cargador que reparte el juego entre MEM1 y MEM2 (ver boot.c)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(soh_boot boot.c boot_unpack.c)
set_target_properties(soh_boot PROPERTIES SUFFIX ".elf")
target_link_libraries(soh_boot PRIVATE ZLIB::ZLIB)
# Debe coincidir con BOOT_BASE_ADDR de boot_format.h
target_link_options(soh_boot PRIVATE "-Wl,--section-start,.init=0x81180000")

get_target_property(SOH_BINARY_DIR soh BINARY_DIR)
set(SOH_BOOT_DOL "${SOH_BINARY_DIR}/boot.dol")
set(SOH_BOOT_REPORT "${SOH_BINARY_DIR}/memoria.txt")

add_custom_command(
    OUTPUT "${SOH_BOOT_DOL}"
    BYPRODUCTS "${SOH_BOOT_REPORT}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/pack_boot.py"
            --loader $<TARGET_FILE:soh_boot>
            --program $<TARGET_FILE:soh>
            --output "${SOH_BOOT_DOL}"
            --report "${SOH_BOOT_REPORT}"
    DEPENDS soh_boot soh
            "${CMAKE_CURRENT_SOURCE_DIR}/pack_boot.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/boot_format.h"
    COMMENT "Generando boot.dol"
    VERBATIM)

add_custom_target(soh_boot_dol ALL DEPENDS "${SOH_BOOT_DOL}")
