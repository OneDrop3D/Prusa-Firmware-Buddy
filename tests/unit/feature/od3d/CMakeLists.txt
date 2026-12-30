add_executable(pairing_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/pairing_od3d_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/pairing_od3d.cpp)
target_include_directories(
  pairing_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
                            ${CMAKE_SOURCE_DIR}/src/module/random/random/include
  )
add_catch_test(pairing_od3d_tests)

add_executable(
  spool_draw_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/spool_draw_test.cpp
                        ${CMAKE_SOURCE_DIR}/src/gui/od3d/spool_draw.cpp
  )
target_include_directories(spool_draw_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(spool_draw_od3d_tests buddy_utils)
add_catch_test(spool_draw_od3d_tests)

add_executable(
  print_info_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/print_info_test.cpp
                        ${CMAKE_SOURCE_DIR}/src/gui/od3d/print_info_od3d.cpp
                        ${CMAKE_SOURCE_DIR}/src/feature/od3d/spool_assign_math_od3d.cpp
                        ${CMAKE_SOURCE_DIR}/src/common/utils/color.cpp ${CMAKE_SOURCE_DIR}/src/common/str_utils.cpp
  )
target_include_directories(
  print_info_od3d_tests
  PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/lang
         ${CMAKE_CURRENT_SOURCE_DIR}/indx_option
  )
target_link_libraries(print_info_od3d_tests buddy_utils)
add_catch_test(print_info_od3d_tests)

add_executable(printf_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/printf_test.cpp ${CMAKE_SOURCE_DIR}/lib/printf/printf.c)
add_catch_test(printf_od3d_tests)

add_executable(fast_float_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/fast_float_test.cpp)
target_include_directories(fast_float_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/lib/Marlin/Marlin/src)
add_catch_test(fast_float_od3d_tests)

add_executable(object_map_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/object_map_test.cpp)
target_include_directories(object_map_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(object_map_od3d_tests)

add_executable(wiper_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/wiper_test.cpp)
target_include_directories(wiper_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(wiper_od3d_tests)

add_executable(config_clone_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/config_clone_test.cpp)
target_include_directories(config_clone_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(config_clone_od3d_tests)

add_executable(purge_bin_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/purge_bin_test.cpp)
target_include_directories(purge_bin_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(purge_bin_od3d_tests)

add_executable(wiper_guide_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/wiper_guide_test.cpp)
target_include_directories(wiper_guide_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(wiper_guide_od3d_tests)

add_executable(load_cancel_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/load_cancel_test.cpp)
target_include_directories(load_cancel_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(load_cancel_od3d_tests)

add_executable(knob_marker_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/knob_marker_test.cpp)
target_include_directories(knob_marker_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(knob_marker_od3d_tests)

add_executable(notice_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/notice_test.cpp)
target_include_directories(notice_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(notice_od3d_tests)

add_executable(text_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/text_od3d_test.cpp)
target_include_directories(text_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(text_od3d_tests)

add_executable(assistant_flow_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/assistant_flow_test.cpp)
target_include_directories(assistant_flow_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(assistant_flow_od3d_tests)

add_executable(
  draw_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/draw_od3d_test.cpp ${CMAKE_SOURCE_DIR}/src/gui/od3d/thumbnail_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/theme_od3d.cpp ${CMAKE_SOURCE_DIR}/src/gui/qoi_decoder.cpp ${CMAKE_SOURCE_DIR}/src/common/utils/color.cpp
  ${CMAKE_SOURCE_DIR}/src/common/str_utils.cpp ${CMAKE_SOURCE_DIR}/src/guiapi/src/Rect16.cpp
  )
target_include_directories(
  draw_od3d_tests
  PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/guiapi/include
         ${CMAKE_SOURCE_DIR}/src/lang ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(draw_od3d_tests buddy_utils byte_utils)
add_catch_test(draw_od3d_tests)

add_executable(
  skew_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/skew_od3d_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/skew_od3d.cpp
  )
target_include_directories(skew_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(skew_od3d_tests)

# Nos fonctions à la place de celles de newlib, sous un autre nom pour les comparer à celles du PC
add_executable(
  newlib_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/newlib_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/newlib_od3d.c
  )
target_compile_options(
  newlib_od3d_tests
  PRIVATE $<$<COMPILE_LANGUAGE:C>:-fno-builtin -ffp-contract=off -include
          ${CMAKE_CURRENT_SOURCE_DIR}/newlib_names.h>
  )
add_catch_test(newlib_od3d_tests)
add_executable(
  music_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/music_od3d_test.cpp
                   ${CMAKE_SOURCE_DIR}/src/feature/od3d/music_od3d.cpp
  )
target_include_directories(music_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(music_od3d_tests)
add_executable(
  spool_usage_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/spool_usage_test.cpp
                         ${CMAKE_SOURCE_DIR}/src/feature/od3d/spool_usage_math_od3d.cpp
  )
target_include_directories(spool_usage_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(spool_usage_od3d_tests)
add_executable(
  spool_assign_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/spool_assign_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/spool_assign_math_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/common/utils/color.cpp
  )
target_include_directories(spool_assign_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(spool_assign_od3d_tests buddy_utils)
add_catch_test(spool_assign_od3d_tests)
add_executable(spool_remap_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/spool_remap_test.cpp)
target_include_directories(spool_remap_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(spool_remap_od3d_tests buddy_utils)
add_catch_test(spool_remap_od3d_tests)
add_executable(spool_join_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/spool_join_test.cpp)
target_include_directories(spool_join_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(spool_join_od3d_tests)
add_executable(
  speed_map_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/speed_map_test.cpp
                       ${CMAKE_SOURCE_DIR}/src/feature/od3d/speed_map_math_od3d.cpp
  )
target_include_directories(speed_map_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(speed_map_od3d_tests)
add_executable(
  damping_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/damping_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/damping_math_od3d.cpp
  )
target_include_directories(damping_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(damping_od3d_tests)
add_executable(
  pa_math_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/pa_math_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/pa_math_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/feature/od3d/force_trace_od3d.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/pattern_math_od3d.cpp
  )
target_include_directories(pa_math_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(pa_math_od3d_tests)
add_executable(
  mesh_memory_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/mesh_memory_test.cpp
                         ${CMAKE_SOURCE_DIR}/src/feature/od3d/mesh_memory_math_od3d.cpp
  )
target_include_directories(mesh_memory_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(mesh_memory_od3d_tests)
add_executable(
  mpc_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/mpc_od3d_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/mpc_od3d.cpp
  )
target_include_directories(mpc_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(mpc_od3d_tests)
add_executable(
  chamber_climate_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/chamber_climate_test.cpp
                             ${CMAKE_SOURCE_DIR}/src/feature/od3d/chamber_climate_math_od3d.cpp
  )
target_include_directories(chamber_climate_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(chamber_climate_od3d_tests)
add_executable(
  clean_resume_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/clean_resume_test.cpp
                          ${CMAKE_SOURCE_DIR}/src/feature/od3d/clean_resume_math_od3d.cpp
  )
target_include_directories(clean_resume_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(clean_resume_od3d_tests)
add_executable(
  spool_calib_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/spool_calib_math_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/spool_calib_math_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/feature/od3d/pa_math_od3d.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/force_trace_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/feature/od3d/pattern_math_od3d.cpp
  )
target_include_directories(spool_calib_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(spool_calib_od3d_tests)
add_executable(
  lookahead_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/lookahead_od3d_test.cpp
                       ${CMAKE_SOURCE_DIR}/src/feature/od3d/lookahead_math_od3d.cpp
  )
target_include_directories(lookahead_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(lookahead_od3d_tests)

add_executable(island_face_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/island_face_test.cpp)
target_include_directories(island_face_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(island_face_od3d_tests)

add_executable(gesture_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/gesture_od3d_test.cpp)
target_include_directories(
  gesture_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/guiapi/include
  )
add_catch_test(gesture_od3d_tests)

add_executable(
  spinner_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/spinner_od3d_test.cpp ${CMAKE_SOURCE_DIR}/src/gui/od3d/spinner_od3d.cpp
                     ${CMAKE_SOURCE_DIR}/src/common/utils/color.cpp ${CMAKE_SOURCE_DIR}/src/common/str_utils.cpp
  )
target_include_directories(
  spinner_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/guiapi/include
                            ${CMAKE_SOURCE_DIR}/src/lang ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(spinner_od3d_tests buddy_utils byte_utils)
add_catch_test(spinner_od3d_tests)

add_executable(
  collision_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/collision_test.cpp
                       ${CMAKE_SOURCE_DIR}/src/feature/od3d/collision_math_od3d.cpp
  )
target_include_directories(collision_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(collision_od3d_tests)

add_executable(led_bar_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/led_bar_test.cpp)
target_include_directories(led_bar_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common)
target_link_libraries(led_bar_od3d_tests buddy_utils)
add_catch_test(led_bar_od3d_tests)

add_executable(
  sleep_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/sleep_od3d_test.cpp
                   ${CMAKE_SOURCE_DIR}/src/feature/od3d/sleep_math_od3d.cpp
  )
target_include_directories(sleep_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(sleep_od3d_tests)

add_executable(layout_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/layout_od3d_test.cpp)
target_include_directories(
  layout_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/guiapi/include
                           ${CMAKE_SOURCE_DIR}/src/lang ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(layout_od3d_tests buddy_utils byte_utils)
add_catch_test(layout_od3d_tests)

# Images des G-code : la case qui attend la sienne (22/12)
add_executable(thumb_look_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/thumb_look_test.cpp)
target_include_directories(thumb_look_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(thumb_look_od3d_tests)

add_executable(thumb_tint_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/thumb_tint_test.cpp)
target_include_directories(
  thumb_tint_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
                               ${CMAKE_SOURCE_DIR}/src/guiapi/include ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(thumb_tint_od3d_tests buddy_utils byte_utils)
add_catch_test(thumb_tint_od3d_tests)

add_executable(ptfe_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/ptfe_math_test.cpp)
target_include_directories(ptfe_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(ptfe_od3d_tests)

add_executable(mmu_speed_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/mmu_speed_test.cpp)
target_include_directories(mmu_speed_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(mmu_speed_od3d_tests)

add_executable(mmu_rub_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/mmu_rub_test.cpp)
target_include_directories(mmu_rub_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(mmu_rub_od3d_tests)

add_executable(speed_mode_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/speed_mode_test.cpp)
target_include_directories(speed_mode_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(speed_mode_od3d_tests)

add_executable(origin_check_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/origin_check_test.cpp)
target_include_directories(origin_check_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(origin_check_od3d_tests)

add_executable(tip_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/tip_test.cpp)
target_include_directories(tip_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(tip_od3d_tests)

add_executable(quick_start_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/quick_start_test.cpp)
target_include_directories(quick_start_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR}/include)
add_catch_test(quick_start_od3d_tests)

add_executable(print_start_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/print_start_test.cpp)
target_include_directories(
  print_start_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
  )
target_link_libraries(print_start_od3d_tests buddy_utils)
add_catch_test(print_start_od3d_tests)

add_executable(filament_memory_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/filament_memory_test.cpp)
target_include_directories(filament_memory_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(filament_memory_od3d_tests)

add_executable(
  calib_registry_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/calib_registry_test.cpp
                            ${CMAKE_SOURCE_DIR}/src/feature/od3d/calib_registry_od3d.cpp
  )
target_include_directories(calib_registry_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(calib_registry_od3d_tests)

add_executable(heatbreak_start_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/heatbreak_start_test.cpp)
target_include_directories(heatbreak_start_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(heatbreak_start_od3d_tests)

add_executable(
  heatbreak_regulator_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/heatbreak_regulator_test.cpp
                                 ${CMAKE_SOURCE_DIR}/lib/Marlin/Marlin/src/module/temperature/heatbreak_regulator.cpp
  )
target_include_directories(
  heatbreak_regulator_od3d_tests
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/heatbreak_stubs ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/lib/Marlin/Marlin/src/module/temperature
  )
add_catch_test(heatbreak_regulator_od3d_tests)

add_executable(update_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/update_test.cpp)
target_include_directories(update_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(update_od3d_tests)

add_executable(
  update_signature_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/update_signature_test.cpp
                              ${CMAKE_SOURCE_DIR}/src/feature/od3d/update_signature_od3d.cpp
                              ${CMAKE_SOURCE_DIR}/tests/unit/lib/mbedtls/missing_functions.c
  )
target_include_directories(update_signature_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(update_signature_od3d_tests mbedTLS)
add_catch_test(update_signature_od3d_tests)

add_executable(filament_presets_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/filament_presets_test.cpp)
target_include_directories(filament_presets_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(filament_presets_od3d_tests)

add_executable(preset_priority_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/preset_priority_test.cpp)
target_include_directories(preset_priority_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(preset_priority_od3d_tests)

add_executable(hand_temps_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/hand_temps_test.cpp)
target_include_directories(hand_temps_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(hand_temps_od3d_tests)

# La vraie file de Marlin : queue.cpp copié à côté de faux en-têtes (il inclut les siens par chemin relatif)
set(file_queue_dir ${CMAKE_CURRENT_BINARY_DIR}/file_queue)
foreach(source queue.cpp queue.h)
  configure_file(${CMAKE_SOURCE_DIR}/lib/Marlin/Marlin/src/gcode/${source} ${file_queue_dir}/gcode/${source} COPYONLY)
endforeach()
foreach(
  header
  gcode/gcode.h
  lcd/ultralcd.h
  module/planner.h
  module/temperature.h
  Marlin.h
  inc/MarlinConfig.h
  marlin_server.hpp
  feature/cork/tracker.hpp
  option/has_serial_print.h
  )
  configure_file(${CMAKE_CURRENT_SOURCE_DIR}/file_queue/stubs.hpp ${file_queue_dir}/${header} COPYONLY)
endforeach()
add_executable(
  file_queue_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/file_queue/file_queue_test.cpp ${file_queue_dir}/gcode/queue.cpp
  )
target_include_directories(
  file_queue_od3d_tests BEFORE PUBLIC ${file_queue_dir} ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src
                                      ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(file_queue_od3d_tests buddy_utils)
add_catch_test(file_queue_od3d_tests)

add_executable(
  avr109_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/avr109_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/avr109_od3d.cpp
  )
target_include_directories(avr109_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(avr109_od3d_tests)

add_executable(
  shaper_fit_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/shaper_fit_test.cpp
                        ${CMAKE_SOURCE_DIR}/src/feature/od3d/shaper_fit_math_od3d.cpp
  )
target_include_directories(
  shaper_fit_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/lib/Marlin ${CMAKE_SOURCE_DIR}/include
                               ${CMAKE_SOURCE_DIR}/src/common/utils
  )
target_link_libraries(shaper_fit_od3d_tests buddy_utils)
add_catch_test(shaper_fit_od3d_tests)

add_executable(pen_holder_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/pen_holder_test.cpp)
target_include_directories(
  pen_holder_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/lib/Marlin ${CMAKE_SOURCE_DIR}/lib/Marlin/Marlin/src
                               ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/src/common/utils ${CMAKE_SOURCE_DIR}/src/common
  )
target_link_libraries(pen_holder_od3d_tests buddy_utils)
add_catch_test(pen_holder_od3d_tests)

add_executable(
  nozzle_expansion_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/nozzle_expansion_test.cpp
                              ${CMAKE_SOURCE_DIR}/src/feature/od3d/nozzle_expansion_math_od3d.cpp
  )
target_include_directories(
  nozzle_expansion_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src
                                     ${CMAKE_SOURCE_DIR}/tests/unit/feature/nozzle_thermal_compensation/stub_include
  )
add_catch_test(nozzle_expansion_od3d_tests)

add_executable(
  e_jump_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/e_jump_math_test.cpp
                    ${CMAKE_SOURCE_DIR}/src/feature/od3d/e_jump_math_od3d.cpp
  )
target_include_directories(e_jump_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(e_jump_od3d_tests)

add_executable(perf_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/perf_od3d_test.cpp)
target_include_directories(perf_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(perf_od3d_tests)

add_executable(
  vibration_math_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/vibration_math_test.cpp ${CMAKE_SOURCE_DIR}/src/feature/od3d/vibration_math_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/feature/od3d/speed_map_math_od3d.cpp
  )
target_include_directories(vibration_math_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(vibration_math_od3d_tests)

add_executable(heat_soak_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/heat_soak_test.cpp)
target_include_directories(heat_soak_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(heat_soak_od3d_tests)

# T228 : niveaux des limites de vitesse
add_executable(speed_limits_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/speed_limits_test.cpp)
target_include_directories(speed_limits_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(speed_limits_od3d_tests)

add_executable(plate_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/plate_test.cpp)
target_include_directories(plate_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(plate_od3d_tests)

add_executable(
  theme_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/theme_od3d_test.cpp ${CMAKE_SOURCE_DIR}/src/gui/od3d/theme_od3d.cpp
                   ${CMAKE_SOURCE_DIR}/src/guiapi/src/Rect16.cpp
  )
target_include_directories(
  theme_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/guiapi/include
                          ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(theme_od3d_tests buddy_utils byte_utils)
add_catch_test(theme_od3d_tests)

# Thèmes personnels : les exemples fabriqués par utils/od3d/theme_perso.py sont relus par le lecteur C++
add_executable(
  theme_perso_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/theme_perso_test.cpp ${CMAKE_SOURCE_DIR}/src/gui/od3d/theme_perso_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/theme_od3d.cpp ${CMAKE_SOURCE_DIR}/src/guiapi/src/Rect16.cpp
  )
target_include_directories(
  theme_perso_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/guiapi/include
                                ${CMAKE_SOURCE_DIR}/include
  )
target_compile_definitions(
  theme_perso_od3d_tests PRIVATE OD3D_THEMES_PERSO_DIR="${CMAKE_SOURCE_DIR}/utils/od3d/themes_perso"
  )
target_link_libraries(theme_perso_od3d_tests buddy_utils byte_utils)
add_catch_test(theme_perso_od3d_tests)

add_executable(
  thumb_reduce_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/thumb_reduce_test.cpp ${CMAKE_SOURCE_DIR}/src/gui/od3d/thumb_reduce_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/qoi_decoder.cpp
  )
target_include_directories(
  thumb_reduce_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
                                 ${CMAKE_SOURCE_DIR}/src/guiapi/include ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(thumb_reduce_od3d_tests buddy_utils byte_utils)
add_catch_test(thumb_reduce_od3d_tests)

add_executable(
  littlefs_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/littlefs_od3d_test.cpp ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs/lfs.c
  ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs/lfs_util.c
  )
target_include_directories(littlefs_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs)
target_compile_definitions(littlefs_od3d_tests PUBLIC LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR)
add_catch_test(littlefs_od3d_tests)

add_executable(thumb_store_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/thumb_store_test.cpp)
target_include_directories(
  thumb_store_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
                                ${CMAKE_SOURCE_DIR}/src/guiapi/include ${CMAKE_CURRENT_SOURCE_DIR}/indx_option
  )
target_link_libraries(thumb_store_od3d_tests buddy_utils)
add_catch_test(thumb_store_od3d_tests)

add_executable(
  thumb_store_lfs_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/thumb_store_lfs_test.cpp ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs/lfs.c
  ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs/lfs_util.c
  )
target_include_directories(
  thumb_store_lfs_od3d_tests
  PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/gui
         ${CMAKE_SOURCE_DIR}/src/guiapi/include ${CMAKE_SOURCE_DIR}/include
         ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/littlefs
         ${CMAKE_CURRENT_SOURCE_DIR}/indx_option
  )
target_compile_definitions(thumb_store_lfs_od3d_tests PUBLIC LFS_NO_DEBUG LFS_NO_WARN LFS_NO_ERROR)
target_link_libraries(thumb_store_lfs_od3d_tests buddy_utils)
add_catch_test(thumb_store_lfs_od3d_tests)

add_executable(
  ui_sounds_boot_image_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/ui_sounds_boot_image_test.cpp
                                  ${CMAKE_SOURCE_DIR}/src/gui/qoi_decoder.cpp ${CMAKE_SOURCE_DIR}/src/common/utils/color.cpp
  )
target_include_directories(
  ui_sounds_boot_image_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common
                                         ${CMAKE_SOURCE_DIR}/src/guiapi/include ${CMAKE_SOURCE_DIR}/include
  )
target_link_libraries(ui_sounds_boot_image_od3d_tests buddy_utils byte_utils)
add_catch_test(ui_sounds_boot_image_od3d_tests)

# OneDrop3D : les textes de l'interface dans les fichiers de langue (src/lang/texts_od3d.hpp), avec le fournisseur de
# Prusa : les vrais fichiers de compile_mo.py contre ceux de msgfmt (en-têtes option/ de tests/unit/lang/translator)
set(OD3D_MO_DIR ${CMAKE_CURRENT_BINARY_DIR}/texts_mo)
set(OD3D_PO_DIR ${CMAKE_SOURCE_DIR}/src/lang/po)
set(OD3D_MO_PY ${CMAKE_SOURCE_DIR}/utils/od3d/mo_rapide.py)
set(OD3D_COMPILE_MO_PY ${CMAKE_SOURCE_DIR}/utils/translations_and_fonts/compile_mo.py)
add_custom_command(
  OUTPUT ${OD3D_MO_DIR}/firmware.bin ${OD3D_MO_DIR}/en.mo
  COMMAND ${CMAKE_COMMAND} -E make_directory ${OD3D_MO_DIR}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/texts_section.py ${OD3D_PO_DIR}/fr/Prusa-Firmware-Buddy_fr.po
          ${OD3D_MO_DIR}/firmware.bin
  COMMAND ${Python3_EXECUTABLE} ${OD3D_MO_PY} ${OD3D_MO_DIR}/en.mo --binary ${OD3D_MO_DIR}/firmware.bin
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/texts_section.py ${OD3D_PO_DIR}/fr/Prusa-Firmware-Buddy_fr.po ${OD3D_MO_PY}
  VERBATIM
  )
foreach(lang fr de)
  set(po ${OD3D_PO_DIR}/${lang}/Prusa-Firmware-Buddy_${lang}.po)
  add_custom_command(
    OUTPUT ${OD3D_MO_DIR}/${lang}.mo
    COMMAND msgfmt ${po} -o ${OD3D_MO_DIR}/${lang}.msgfmt.mo
    COMMAND ${Python3_EXECUTABLE} ${OD3D_COMPILE_MO_PY} --input ${po} --output ${OD3D_MO_DIR}/${lang}.mo --binary
            ${OD3D_MO_DIR}/firmware.bin
    DEPENDS ${po} ${OD3D_COMPILE_MO_PY} ${OD3D_MO_PY} ${OD3D_MO_DIR}/firmware.bin
    VERBATIM
    )
endforeach()
add_executable(
  texts_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/texts_test.cpp ${CMAKE_SOURCE_DIR}/src/lang/translation_provider_FILE.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/translator.cpp ${CMAKE_SOURCE_DIR}/src/lang/gettext_string_hash.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/string_view_utf8.cpp ${OD3D_MO_DIR}/fr.mo ${OD3D_MO_DIR}/de.mo ${OD3D_MO_DIR}/en.mo
  )
target_include_directories(texts_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src/lang ${CMAKE_SOURCE_DIR}/tests/unit/lang/translator)
target_compile_definitions(texts_od3d_tests PRIVATE OD3D_MO_DIR="${OD3D_MO_DIR}")
add_catch_test(texts_od3d_tests)
add_executable(op_status_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/op_status_test.cpp)
target_include_directories(op_status_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(op_status_od3d_tests)
add_executable(pause_reason_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/pause_reason_test.cpp)
target_include_directories(pause_reason_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(pause_reason_od3d_tests)
add_subdirectory(banc) # banc d'images du moteur par bandes (PLAN_2026-12-10_interface.md §5)
# Mode stylo (doc/od3d/STYLO.md) : calculs purs
add_executable(
  stylo_math_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/stylo_math_test.cpp
                        ${CMAKE_SOURCE_DIR}/src/feature/od3d/stylo_math_od3d.cpp
  )
target_include_directories(stylo_math_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(stylo_math_od3d_tests)
# Plantages et écrans d'erreur (doc/od3d/ERREURS.md) : logique pure, contre la liste des erreurs de la CORE One (celle
# de la cible error_codes est la liste de la MINI)
set(OD3D_ERRORS_DIR ${CMAKE_CURRENT_BINARY_DIR}/coreone_errors)
set(buddy_errors_py ${PROJECT_ROOT_DIR}/lib/Prusa-Error-Codes/generate_buddy_headers.py)
set(buddy_errors_yaml ${PROJECT_ROOT_DIR}/lib/Prusa-Error-Codes/yaml/buddy-error-codes.yaml)
set(mmu_errors_yaml ${PROJECT_ROOT_DIR}/lib/Prusa-Error-Codes/yaml/mmu-error-codes.yaml)
add_custom_command(
  OUTPUT ${OD3D_ERRORS_DIR}/error_codes.hpp ${OD3D_ERRORS_DIR}/error_list.hpp ${OD3D_ERRORS_DIR}/error_list_mmu.hpp
  COMMAND ${CMAKE_COMMAND} -E make_directory ${OD3D_ERRORS_DIR}
  COMMAND ${Python3_EXECUTABLE} ${buddy_errors_py} ${buddy_errors_yaml} ${OD3D_ERRORS_DIR}/error_codes.hpp COREONE 31
  COMMAND ${Python3_EXECUTABLE} ${buddy_errors_py} ${buddy_errors_yaml} ${OD3D_ERRORS_DIR}/error_list.hpp COREONE 31 --list
          --include error_codes.hpp
  COMMAND ${Python3_EXECUTABLE} ${buddy_errors_py} ${mmu_errors_yaml} ${OD3D_ERRORS_DIR}/error_list_mmu.hpp MMU 04 --mmu --list
  DEPENDS ${buddy_errors_py} ${buddy_errors_yaml} ${mmu_errors_yaml}
  VERBATIM
  )
add_executable(
  crash_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/crash_od3d_test.cpp ${OD3D_ERRORS_DIR}/error_codes.hpp
                   ${OD3D_ERRORS_DIR}/error_list.hpp
  )
target_include_directories(
  crash_od3d_tests PUBLIC ${OD3D_ERRORS_DIR} ${PROJECT_ROOT_DIR}/lib/Prusa-Error-Codes/include ${CMAKE_SOURCE_DIR}/src
                          ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/common/utils ${CMAKE_SOURCE_DIR}/src/lang
                          ${CMAKE_SOURCE_DIR}/lib/CrashCatcher/include
  )
add_catch_test(crash_od3d_tests)
add_test(NAME fatal_texts_od3d_test COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/fatal_texts_test.py
                                           ${OD3D_ERRORS_DIR}/error_list.hpp ${OD3D_ERRORS_DIR}/error_list_mmu.hpp)

# Écran d'erreur : tous les textes tiennent, dans nos 7 langues. Les .mo et les textes du fichier YAML viennent du test de
# Prusa (tests/unit/lang/text_fit)
add_executable(
  error_layout_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/error_layout_test.cpp
  ${CMAKE_SOURCE_DIR}/src/common/str_utils.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/string_view_utf8.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/fonts.cpp
  ${CMAKE_SOURCE_DIR}/src/guiapi/src/Rect16.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/translator.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/translation_provider_FILE.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/gettext_string_hash.cpp
  )
target_include_directories(
  error_layout_od3d_tests
  PRIVATE ${CMAKE_SOURCE_DIR}/src
          ${CMAKE_SOURCE_DIR}/src/common
          ${CMAKE_SOURCE_DIR}/src/common/utils
          ${CMAKE_SOURCE_DIR}/src/lang
          ${CMAKE_SOURCE_DIR}/src/gui
          ${CMAKE_SOURCE_DIR}/src/guiapi/include
          ${PROJECT_ROOT_DIR}/tests/unit/lang/translator
          ${PROJECT_ROOT_DIR}/tests/unit/lang/text_fit
          ${CMAKE_BINARY_DIR}/tests/unit/lang/text_fit
          ${CMAKE_SOURCE_DIR}/include
          ${CMAKE_BINARY_DIR}/include
          ${CMAKE_SOURCE_DIR}/lib/CrashCatcher/include
  )
target_compile_definitions(
  error_layout_od3d_tests PRIVATE BOARD=BOARD_XBUDDY OD3D_MO_DIR="${CMAKE_BINARY_DIR}/tests/unit/lang/text_fit/MO"
  )
target_link_libraries(error_layout_od3d_tests SG14 buddy_utils font_data)
add_dependencies(error_layout_od3d_tests text_fit_mo_files error_texts_extraction)
add_catch_test(error_layout_od3d_tests)
add_executable(
  crash_report_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/crash_report_test.cpp ${CMAKE_SOURCE_DIR}/src/common/json_encode.cpp
                          ${CMAKE_SOURCE_DIR}/src/common/segmented_json.cpp ${CMAKE_SOURCE_DIR}/src/common/utils/string_builder.cpp
                          ${CMAKE_SOURCE_DIR}/src/lang/string_view_utf8.cpp
  )
target_include_directories(
  crash_report_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/common ${CMAKE_SOURCE_DIR}/src/common/utils
                                 ${CMAKE_SOURCE_DIR}/src/lang ${CMAKE_SOURCE_DIR}/lib/WUI ${CMAKE_SOURCE_DIR}/lib/CrashCatcher/include
  )
target_link_libraries(crash_report_od3d_tests buddy_utils)
add_catch_test(crash_report_od3d_tests)

add_executable(
  usb_ahead_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/usb_ahead_test.cpp ${CMAKE_SOURCE_DIR}/src/buddy/usb_ahead_od3d.cpp
  ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/FatFs/src/ff.c ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/FatFs/src/ffunicode.c
  )
target_include_directories(
  usb_ahead_od3d_tests PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/usb_ahead_stubs ${CMAKE_SOURCE_DIR}/src/buddy
                              ${CMAKE_SOURCE_DIR}/lib/Middlewares/Third_Party/FatFs/src ${CMAKE_SOURCE_DIR}/include ${CMAKE_BINARY_DIR}/include
  )
add_catch_test(usb_ahead_od3d_tests)

add_executable(
  file_list_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/file_list_test.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/file_list_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/folder_page_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/lazyfilelist.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/file_sort.cpp
  ${CMAKE_SOURCE_DIR}/src/common/directory.cpp
  ${CMAKE_SOURCE_DIR}/src/common/filename_type.cpp
  ${CMAKE_SOURCE_DIR}/tests/stubs/strlcpy.c
  ${CMAKE_SOURCE_DIR}/tests/stubs/posix/ourPosix.cpp
  ${CMAKE_SOURCE_DIR}/tests/unit/gui/mock/missing_functions.cpp
  )
target_include_directories(
  file_list_od3d_tests
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/file_list_stubs
         ${CMAKE_SOURCE_DIR}/tests/unit/gui/mock
         ${CMAKE_SOURCE_DIR}/tests/stubs/posix
         ${CMAKE_SOURCE_DIR}/src/gui/od3d
         ${CMAKE_SOURCE_DIR}/src/gui
         ${CMAKE_SOURCE_DIR}/src/guiapi/include
         ${CMAKE_SOURCE_DIR}/lib/SG14
         ${CMAKE_SOURCE_DIR}/src/lang
         ${CMAKE_SOURCE_DIR}/src/common
         ${CMAKE_SOURCE_DIR}/src
         ${CMAKE_SOURCE_DIR}/include
  )
target_compile_definitions(file_list_od3d_tests PUBLIC LAZYFILELIST_UNITTEST)
target_link_libraries(file_list_od3d_tests buddy_utils byte_utils)
add_catch_test(file_list_od3d_tests)

add_executable(home_od3d_tests ${CMAKE_CURRENT_SOURCE_DIR}/home_test.cpp)
target_include_directories(home_od3d_tests PUBLIC ${CMAKE_SOURCE_DIR}/src)
add_catch_test(home_od3d_tests)
