if(NOT DEFINED ICON)
    set(ICON "${CMAKE_CURRENT_LIST_DIR}/../assets/images/zero-performance-manager.png")
endif()
file(READ "${ICON}" header OFFSET 0 LIMIT 33 HEX)
# Signature, 13-byte IHDR, 256x256, depth 8, RGBA (6), standard compression/filter, no interlace, IHDR CRC.
if(NOT header STREQUAL "89504e470d0a1a0a0000000d49484452000001000000010008060000005c72a866")
    message(FATAL_ERROR "APPLaunch icon must be a 256x256 non-interlaced RGBA8 PNG: ${ICON}")
endif()
