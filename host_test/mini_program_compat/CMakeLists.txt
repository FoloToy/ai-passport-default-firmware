cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(passport_miniprogram_compat C)
  enable_testing()
endif()
set(CMAKE_C_STANDARD 11)
get_filename_component(COMPAT_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
find_program(COMPAT_NODE node REQUIRED)
find_package(JPEG REQUIRED)
find_path(COMPAT_CJSON_INCLUDE cJSON.h HINTS
  "$ENV{IDF_PATH}/components/json/cJSON"
  "$ENV{HOME}/esp/esp-idf-v5.5.3/components/json/cJSON")
find_file(COMPAT_CJSON_SOURCE cJSON.c HINTS "${COMPAT_CJSON_INCLUDE}")
find_path(COMPAT_ESP_JPEG_INCLUDE esp_jpeg_dec.h HINTS
  "${COMPAT_PROJECT_ROOT}/managed_components/espressif__esp_new_jpeg/include"
  "${COMPAT_PROJECT_ROOT}/../hideseek-radio-ble/managed_components/espressif__esp_new_jpeg/include")
if(NOT COMPAT_CJSON_INCLUDE OR NOT COMPAT_CJSON_SOURCE OR NOT COMPAT_ESP_JPEG_INCLUDE)
  message(FATAL_ERROR "Mini-program compatibility test needs IDF cJSON and actual esp_new_jpeg headers; set COMPAT_CJSON_INCLUDE/SOURCE and COMPAT_ESP_JPEG_INCLUDE or install the firmware's declared dependencies.")
endif()
add_executable(mini_program_receiver
  receiver_bridge.c host_jpeg_adapter.c
  "${COMPAT_PROJECT_ROOT}/main/passport_card_protocol.c"
  "${COMPAT_PROJECT_ROOT}/main/passport_card_receiver.c"
  "${COMPAT_PROJECT_ROOT}/main/passport_rtttl.c"
  "${COMPAT_PROJECT_ROOT}/main/passport_card_store.c"
  "${COMPAT_PROJECT_ROOT}/main/passport_card_images.c"
  "${COMPAT_PROJECT_ROOT}/main/passport_card_avatars.c"
  "${COMPAT_CJSON_SOURCE}")
target_include_directories(mini_program_receiver PRIVATE
  "${COMPAT_PROJECT_ROOT}/main" "${COMPAT_CJSON_INCLUDE}" "${COMPAT_ESP_JPEG_INCLUDE}")
target_link_libraries(mini_program_receiver PRIVATE JPEG::JPEG)
target_compile_options(mini_program_receiver PRIVATE -Wall -Wextra -Werror -Wno-misleading-indentation)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(mini_program_receiver PRIVATE -fsanitize=undefined -fno-omit-frame-pointer)
  target_link_options(mini_program_receiver PRIVATE -fsanitize=undefined)
endif()
# These three upstream fixtures are available in the internal development checkout.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/client/traeCardBle.js" AND
   EXISTS "${CMAKE_CURRENT_LIST_DIR}/client/avatarPng.js" AND
   EXISTS "${CMAKE_CURRENT_LIST_DIR}/client/deviceCharacters.js")
  add_test(NAME mini_program_compat COMMAND "${COMPAT_NODE}"
    "${CMAKE_CURRENT_LIST_DIR}/client_roundtrip.js" "$<TARGET_FILE:mini_program_receiver>"
    "${CMAKE_CURRENT_BINARY_DIR}/results")
  set_tests_properties(mini_program_compat PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
else()
  message(STATUS "Mini-program client roundtrip is optional and requires the three files listed in client/SOURCE.json")
endif()
