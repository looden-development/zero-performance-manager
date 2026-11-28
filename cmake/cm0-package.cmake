#
# SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
#
# SPDX-License-Identifier: MIT
# Packaging and install layout for CardputerZero Debian builds.

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    message(FATAL_ERROR "The Cardputer Zero package requires an ARM64 target")
endif()

set(APP_DISPLAY_NAME "Zero Performance Manager")
set(APP_PACKAGE_DESCRIPTION "System telemetry and authorized hardware tuning for Cardputer Zero")
set(APP_DEB_MAINTAINER "Looden Development <loodendevelopment@duck.com>")
set(pkgdir "${CMAKE_CURRENT_LIST_DIR}")
set(docdir "usr/share/doc/${PROJECT_NAME}")
set(helpers "usr/libexec/zero-performance")

configure_file("${pkgdir}/templates/app.desktop.in" "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.desktop" @ONLY)
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION usr/bin)
install(TARGETS zpm-cpu-profile zpm-boot-config zpm-videomem RUNTIME DESTINATION "${helpers}")
install(TARGETS zpm-boot-start RUNTIME DESTINATION "${helpers}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

install(FILES config/zero-performance-manager.conf DESTINATION etc)
install(FILES boot-integration/zpm-apply-boot-profile.service DESTINATION usr/lib/systemd/system)
install(FILES authorization/org.zero-performance.cpu-profile.policy boot-integration/org.zero-performance.boot-profile.policy
    authorization/org.zero-performance.videomem.policy DESTINATION usr/share/polkit-1/actions)
install(FILES authorization/00-zero-performance.rules boot-integration/00-zero-performance-boot.rules
    authorization/00-zero-performance-videomem.rules DESTINATION usr/share/polkit-1/rules.d)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.desktop" DESTINATION usr/share/APPLaunch/applications)
install(SCRIPT "${pkgdir}/validate-launcher-icon.cmake")
install(FILES assets/images/zero-performance-manager.png DESTINATION usr/share/APPLaunch/share/images)

install(FILES docs/copyright DESTINATION "${docdir}")
install(FILES docs/README.Debian THIRD_PARTY.md LICENSE DESTINATION "${docdir}")
install(DIRECTORY LICENSES/ DESTINATION "${docdir}/LICENSES")
install(FILES src/view/fonts/OFL.txt DESTINATION "${docdir}/src/view/fonts")

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
set(CPACK_OUTPUT_FILE_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/dist")
set(CPACK_PACKAGE_NAME "${PROJECT_NAME}")
set(CPACK_PACKAGE_CONTACT "${APP_DEB_MAINTAINER}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${APP_PACKAGE_DESCRIPTION}")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}~preview3")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE arm64)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION utils)
set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)
# Direct ELF dependencies for the Debian 13 ARM64 build, plus the broker and
# programs used by the maintainer scripts. pkexec pulls in a matching polkitd.
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= 2.34), libstdc++6 (>= 11), libgcc-s1, libfreetype6, libpng16-16t64, pkexec, adduser, systemd")
if(FMT_INCLUDE_DIR AND FMT_LIBRARY)
    string(APPEND CPACK_DEBIAN_PACKAGE_DEPENDS ", libfmt10")
endif()
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)
configure_file("${pkgdir}/templates/conffiles.in" "${CMAKE_CURRENT_BINARY_DIR}/conffiles" COPYONLY)
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${CMAKE_CURRENT_BINARY_DIR}/conffiles"
    "${pkgdir}/debian/preinst" "${pkgdir}/debian/postinst" "${pkgdir}/debian/prerm" "${pkgdir}/debian/postrm")
include(CPack)
