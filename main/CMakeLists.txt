idf_component_register(SRCS "passport_installer.c" "../shared/installer_handoff.c"
  "main.c" "passport_model.c" "passport_maze.c" "passport_imu_cal.c" "passport_answers.c" "passport_content.c" "passport_ui.c" "passport_art.c" "passport_dodge_art.c" "passport_motion_art.c" "passport_motion.c" "passport_imu.c" "passport_cues_data.c" "passport_theme_art.c"
  "passport_audio.c" "passport_cue.c" "passport_chime.c" "passport_chime_data.c" "passport_storage.c"
  "passport_boot_audio.c" "passport_boot_audio_data.c" "passport_rtttl.c" "passport_pad.c" "passport_pad_zh.c" "passport_pad_ble.c" "tideline/stroke.c" "passport_play_art.c"
  "hr_codec.c"
  "passport_card.c" "passport_card_ble.c" "passport_runtime.c" "passport_card_protocol.c" "passport_card_store.c" "passport_card_images.c"
  "passport_card_avatars.c" "passport_card_receiver.c" "passport_card_identity.c" "passport_minicode.c"
  "passport_power.c" "passport_power_platform.c" "passport_battery.c"
  "p_font_answers_32.c" "p_font_card_20.c" "p_font_16.c" "p_font_20.c" "p_font_24.c" "p_font_40.c" "p_font_64.c"
  INCLUDE_DIRS "." "../shared"
  REQUIRES bootloader_support esp_app_format bsp bt json spi_flash esp_partition esp_new_jpeg nvs_flash esp_timer esp_system esp_hw_support esp_driver_usb_serial_jtag)
target_compile_definitions(${COMPONENT_LIB} PRIVATE P_FIRMWARE_VERSION="${PROJECT_VER}" PASSPORT_INTL=1)
if(DEFINED ENV{PASSPORT_INTL_STANDARD} AND "$ENV{PASSPORT_INTL_STANDARD}" STREQUAL "1")
  target_compile_definitions(${COMPONENT_LIB} PRIVATE PASSPORT_INTL_STANDARD=1)
endif()
