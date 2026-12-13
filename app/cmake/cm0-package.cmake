# Install layout and the Debian package for the Cardputer Zero.
#
#   /usr/bin/usb-quarantine                       the app
#   /usr/share/usb-quarantine/fonts/              Inter, JetBrains Mono, Source Serif 4
#   /usr/share/APPLaunch/applications/*.desktop   the launcher entry
#   /usr/share/APPLaunch/share/images/            the launcher icon
#
# Nothing else: no service, no helper, nothing that runs as root.

include(GNUInstallDirs)

set(APP_DISPLAY_NAME "USB Quarantine" CACHE STRING "Launcher name")
set(APP_DEBIAN_REVISION "1" CACHE STRING "Debian revision")
set(APP_MAINTAINER "at0m-b0mb <99875896+at0m-b0mb@users.noreply.github.com>" CACHE STRING "Maintainer")

set(APP_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/package")
configure_file("${CMAKE_CURRENT_LIST_DIR}/templates/app.desktop.in"
               "${APP_GENERATED_DIR}/usb-quarantine.desktop" @ONLY)

install(TARGETS usb_quarantine RUNTIME DESTINATION bin)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Inter-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Inter-SemiBold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/JetBrainsMono-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/SourceSerif4-Semibold.ttf"
    DESTINATION share/usb-quarantine/fonts)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/images/usb-quarantine_100.png"
    DESTINATION share/APPLaunch/share/images)
install(FILES "${APP_GENERATED_DIR}/usb-quarantine.desktop"
    DESTINATION share/APPLaunch/applications)

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../README.md"
    DESTINATION share/doc/usb-quarantine)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE" DESTINATION share/doc/usb-quarantine RENAME copyright)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Inter-OFL.txt"
              "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/JetBrainsMono-OFL.txt"
              "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/SourceSerif4-OFL.txt"
    DESTINATION share/doc/usb-quarantine)

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_OUTPUT_FILE_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/../dist")
set(CPACK_PACKAGE_NAME "usb-quarantine")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_CONTACT "${APP_MAINTAINER}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "See what a USB device really is before a computer trusts it")
set(CPACK_PACKAGE_DESCRIPTION
"Plug an unknown USB stick, cable or gadget into the Cardputer Zero and
 this reads what it says it is: a drive, a keyboard, a network adapter, or
 several at once. It compares that with what the thing looks like and
 grades it A to F. It reads the device's own description, which a device
 can lie in, and says so; it never calls anything safe. Runs without root.")
set(CPACK_PACKAGE_FILE_NAME "usb-quarantine_${PROJECT_VERSION}-${APP_DEBIAN_REVISION}_arm64")
set(CPACK_DEBIAN_PACKAGE_NAME "usb-quarantine")
set(CPACK_DEBIAN_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_DEBIAN_PACKAGE_RELEASE "${APP_DEBIAN_REVISION}")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "arm64")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${APP_MAINTAINER}")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
# shlibdeps reads the binary for its libraries. There is nothing else to
# depend on: no interpreter, no helper, no sudo.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)

include(CPack)
