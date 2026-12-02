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

# Actual ESP-NOW adapter test-first: empty adapter compiled, then all18 initial
# lifecycle/receive cases failed at successful-start assertions. Implemented
# rollback + transport and observed18/18 pass; added actual voice/generation
# coverage (TX, RX and game exclusion), final19/19 pass under strict C11 UBSan.
# Tests use real APW2 core/identity/codec/RPS and fake only SDK transport/queues
# and the sole audio-owner boundary. They assert restored live model behavior,
# not callback registration alone. esp_netif global foundation is retained once
# per boot because ESP-IDF5.5.3 explicitly does not support netif deinit.
add_executable(test_radio
    "${CMAKE_CURRENT_LIST_DIR}/test_radio.c"
    "${CMAKE_CURRENT_LIST_DIR}/../main/passport_radio.c")
target_include_directories(test_radio PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/radio_stubs"
    "${CMAKE_CURRENT_LIST_DIR}/../main")
target_link_libraries(test_radio PRIVATE passport_room_core passport_duel)
target_compile_options(test_radio PRIVATE -Wall -Wextra -Werror)
add_test(NAME radio_adapter COMMAND test_radio)
