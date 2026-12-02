add_executable(test_room_app
    "${CMAKE_CURRENT_LIST_DIR}/test_room_app.c"
    "${CMAKE_CURRENT_LIST_DIR}/../main/passport_room_app.c")
target_include_directories(test_room_app PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/room_app_stubs"
    "${CMAKE_CURRENT_LIST_DIR}/../main")
target_link_libraries(test_room_app PRIVATE passport_model passport_room_core passport_duel)
target_compile_options(test_room_app PRIVATE -Wall -Wextra -Werror)
add_test(NAME room_app COMMAND test_room_app)
