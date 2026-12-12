# Include from host_test/CMakeLists.txt after enable_testing().
find_package(Threads REQUIRED)
add_executable(test_audio_owner
    ${CMAKE_CURRENT_LIST_DIR}/audio_owner_tests.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_audio.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_cue.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_cues_data.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_boot_audio.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_boot_audio_data.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_rtttl.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_chime.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_chime_data.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/hr_codec.c)
target_include_directories(test_audio_owner PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/audio_stubs
    ${CMAKE_CURRENT_LIST_DIR}/../main
    ${CMAKE_CURRENT_LIST_DIR}/../components/bsp/include)
target_compile_options(test_audio_owner PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_audio_owner PRIVATE Threads::Threads m)
add_test(NAME audio_owner COMMAND test_audio_owner)
set_tests_properties(audio_owner PROPERTIES TIMEOUT 75 RUN_SERIAL TRUE)

add_executable(test_boot_audio_data
    ${CMAKE_CURRENT_LIST_DIR}/audio_boot_data_tests.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_boot_audio.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_boot_audio_data.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_rtttl.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/hr_codec.c)
target_include_directories(test_boot_audio_data PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../main)
target_compile_options(test_boot_audio_data PRIVATE -Wall -Wextra -Werror)
add_test(NAME boot_audio_data COMMAND test_boot_audio_data)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME boot_audio_asset COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_LIST_DIR}/../tools/build_boot_audio.py --check)

add_executable(test_audio_volume ${CMAKE_CURRENT_LIST_DIR}/test_audio_volume.c)
target_link_libraries(test_audio_volume passport_model)
target_compile_options(test_audio_volume PRIVATE -Wall -Wextra -Werror)
add_test(NAME audio_volume COMMAND test_audio_volume)

add_test(NAME boot_scene_asset COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_LIST_DIR}/../tools/build_boot_scene.py --check)

add_executable(test_audio_levels
    ${CMAKE_CURRENT_LIST_DIR}/test_audio_levels.c
    ${CMAKE_CURRENT_LIST_DIR}/../managed_components/espressif__esp_codec_dev/esp_codec_dev_vol.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_boot_audio.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_boot_audio_data.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_rtttl.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_chime.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/passport_chime_data.c
    ${CMAKE_CURRENT_LIST_DIR}/../main/hr_codec.c)
target_include_directories(test_audio_levels PRIVATE ${CMAKE_CURRENT_LIST_DIR}/audio_stubs ${CMAKE_CURRENT_LIST_DIR}/../main
    ${CMAKE_CURRENT_LIST_DIR}/../managed_components/espressif__esp_codec_dev/include)
target_compile_options(test_audio_levels PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_audio_levels m)
add_test(NAME audio_levels COMMAND test_audio_levels)

add_test(NAME output_audio_assets COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_LIST_DIR}/../tools/check_output_audio.py)

add_test(NAME duel_spoken_cues COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_LIST_DIR}/../tools/build_duel_audio.py --check)

add_executable(test_cue ${CMAKE_CURRENT_LIST_DIR}/test_cue.c ${CMAKE_CURRENT_LIST_DIR}/../main/passport_cue.c)
target_include_directories(test_cue PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../main)
target_compile_options(test_cue PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_cue m)
add_test(NAME synthesized_cues COMMAND test_cue)
