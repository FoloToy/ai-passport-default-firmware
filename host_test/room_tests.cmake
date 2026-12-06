# The multiplayer room was removed from the product. Its pure protocol
# libraries (APW2 core/identity, motion duel) are kept with their unit tests for
# a possible future return; none of them is compiled into the firmware.
add_library(passport_room_core
    "${CMAKE_CURRENT_LIST_DIR}/../main/hr_core.c"
    "${CMAKE_CURRENT_LIST_DIR}/../main/hr_identity.c"
    "${CMAKE_CURRENT_LIST_DIR}/../main/hr_codec.c")
target_include_directories(passport_room_core PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../main")
target_compile_options(passport_room_core PRIVATE -Wall -Wextra -Werror)
add_executable(test_room "${CMAKE_CURRENT_LIST_DIR}/test_room.c")
target_link_libraries(test_room PRIVATE passport_room_core)
target_compile_options(test_room PRIVATE -Wall -Wextra -Werror)
add_test(NAME room COMMAND test_room)

add_library(passport_duel "${CMAKE_CURRENT_LIST_DIR}/../main/passport_duel.c")
target_include_directories(passport_duel PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../main")
target_compile_options(passport_duel PRIVATE -Wall -Wextra -Werror)
add_executable(test_duel "${CMAKE_CURRENT_LIST_DIR}/test_duel.c")
target_link_libraries(test_duel PRIVATE passport_duel)
target_compile_options(test_duel PRIVATE -Wall -Wextra -Werror)
add_test(NAME motion_duel COMMAND test_duel)
