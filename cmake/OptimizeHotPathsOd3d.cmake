# OneDrop3D: the firmware is built with -Os. There, even std::atomic<bool>::load() stays a function call, 25 of them per phase stepping
# interrupt. These files hold what runs all the time (step generation, G-code reading): -O2 for them only.
# Not the planner: 0.7 % of the CPU, and -O2 took 600 more bytes of the Marlin task stack. Not the drawing: 6 % on images, the display bus is the limit.
if(NOT BOARD STREQUAL "XBUDDY" OR CMAKE_BUILD_TYPE STREQUAL "Debug")
  return()
endif()

# The final link ran with -O3: with -Os, the same code, function by function, and 4 KB less (the texts are merged better)
target_link_options(firmware PRIVATE -Os)

function(od3d_optimize_speed target prefix)
  list(TRANSFORM ARGN PREPEND "${CMAKE_SOURCE_DIR}/${prefix}/" OUTPUT_VARIABLE files)
  foreach(file IN LISTS files)
    if(NOT EXISTS "${file}")
      message(FATAL_ERROR "od3d_optimize_speed: ${file} is gone, update cmake/OptimizeHotPathsOd3d.cmake")
    endif()
  endforeach()
  set_property(
    SOURCE ${files}
    TARGET_DIRECTORY ${target}
    APPEND
    PROPERTY COMPILE_OPTIONS -O2 -DOD3D_HOT_FILE
    )
endfunction()

od3d_optimize_speed(
  Marlin
  lib/Marlin/Marlin/src
  feature/input_shaper/input_shaper.cpp
  feature/phase_stepping/phase_stepping.cpp
  feature/precise_stepping/precise_stepping.cpp
  feature/pressure_advance/pressure_advance.cpp
  )
od3d_optimize_speed(heatshrink_decoder lib/heatshrink heatshrink_decoder.c)
od3d_optimize_speed(
  firmware
  src
  common/gcode/gcode_reader_any.cpp
  common/gcode/gcode_reader_binary.cpp
  common/gcode/gcode_reader_plaintext.cpp
  common/gcode/meatpack.cpp
  common/media_prefetch/media_prefetch.cpp
  common/media_prefetch/prefetch_compression.cpp
  )
