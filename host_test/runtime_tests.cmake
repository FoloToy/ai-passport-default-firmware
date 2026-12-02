# Real runtime and display adapters with mocked hardware services.
add_executable(test_runtime "${CMAKE_CURRENT_LIST_DIR}/test_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../main/passport_runtime.c")
target_link_libraries(test_runtime PRIVATE passport_model)
target_include_directories(test_runtime PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../main")
target_compile_options(test_runtime PRIVATE -Wall -Wextra -Werror)
add_test(NAME runtime COMMAND test_runtime)
add_executable(test_present "${CMAKE_CURRENT_LIST_DIR}/test_present.c"
    "${CMAKE_CURRENT_LIST_DIR}/../components/bsp/src/bsp_display_lvgl.c")
target_include_directories(test_present PRIVATE "${CMAKE_CURRENT_LIST_DIR}/present_stubs"
    "${CMAKE_CURRENT_LIST_DIR}/../components/bsp/include")
target_compile_options(test_present PRIVATE -Wall -Wextra -Werror)
add_test(NAME present_adapter COMMAND test_present)
