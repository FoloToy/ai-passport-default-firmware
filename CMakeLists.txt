cmake_minimum_required(VERSION 3.16)
# Release defaults (including QR and the C3's 48 KiB LVGL pool) must not be
# shadowed by a developer's old, untracked root sdkconfig.
if(NOT DEFINED SDKCONFIG)
  set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" PROJECT_VER LIMIT_COUNT 1)
project(AI-PASSPORT-Offline)

# Recovery is a second ESP-IDF app with its own BLE/Wi-Fi configuration.
# Include it in the ordinary build and the exact addresses exported by "flash".
set(PASSPORT_INSTALLER_BUILD_DIR "${CMAKE_BINARY_DIR}/installer-build" CACHE PATH "Recovery build directory")
set(installer_file "${CMAKE_BINARY_DIR}/installer/Passport-Play-Installer.bin")
idf_build_get_property(idf_python PYTHON)
add_custom_target(passport_installer ALL
  COMMAND "${idf_python}" "$ENV{IDF_PATH}/tools/idf.py" -C "${CMAKE_SOURCE_DIR}/recovery"
          -B "${PASSPORT_INSTALLER_BUILD_DIR}" -DIDF_TARGET=esp32c3 app
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/installer"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PASSPORT_INSTALLER_BUILD_DIR}/Passport-Play-Installer.bin" "${installer_file}"
  BYPRODUCTS "${installer_file}"
  VERBATIM)
esptool_py_flash_target_image(flash installer "0x6c0000" "${installer_file}")
add_dependencies(flash passport_installer)
