target_sources(
  firmware
  PRIVATE G123.cpp
          G26.cpp
          gcode.cpp
          M104_1.cpp
          M123.cpp
          M1702.cpp
          M300.cpp
          M330.cpp
          M340.cpp
          M591.cpp
          M862_1.cpp
          M862_4.cpp
          M865.cpp
          M876.cpp
          M1990_od3d.cpp
          M852_od3d.cpp
          M1991_od3d.cpp
          M1998_od3d.cpp
          M1999_od3d.cpp
          M2002_od3d.cpp
          M2007_od3d.cpp
          M2001_od3d.cpp
          M2010_od3d.cpp
          M306_od3d.cpp
          M9140_M9150.cpp
          M9200.cpp
          M9201.cpp
          M9933.cpp
          M997.cpp
          M999.cpp
          skippable_gcode.cpp
  )

# OneDrop3D : mesures par emplacement du MMU à la cellule de charge (F4 PA, F6 température, M2000
# accélération du filament) ; M2003 (dilatation de la buse) aussi avec la compensation F2. Pas sur l'INDX (pas de MMU).
if(HAS_LOADCELL AND HAS_MMU2)
  target_sources(firmware PRIVATE M1994_od3d.cpp M1996_od3d.cpp M2000_od3d.cpp)
  if(HAS_NOZZLE_THERMAL_COMPENSATION)
    target_sources(firmware PRIVATE M2003_od3d.cpp)
  endif()
endif()

if(NOT BOARD STREQUAL "XL_DEV_KIT_XLB")
  target_sources(firmware PRIVATE G26.cpp M862_2_3.cpp M862_5.cpp M862_6.cpp)
endif()

if(HAS_TRINAMIC)
  target_sources(firmware PRIVATE M919-M920.cpp)
endif()

if(HAS_CANCEL_OBJECT)
  target_sources(firmware PRIVATE M486.cpp)
endif()

if(HAS_PAUSE)
  # OneDrop3D (F30) : type de tracé rendu par la lecture du fichier
  target_sources(firmware PRIVATE M2011_od3d.cpp)
endif()

if(HAS_I2C_EXPANDER)
  target_sources(firmware PRIVATE M262-M268.cpp)
endif()

add_subdirectory(pause)
add_subdirectory(sdcard)
add_subdirectory(host)
add_subdirectory(feature)
add_subdirectory(${PRINTER})

if(HAS_NOZZLE_CLEANER OR HAS_NOZZLE_CLEANER_LITE)
  target_sources(firmware PRIVATE G12.cpp)
endif()

if(HAS_SELFTEST)
  target_sources(firmware PRIVATE G162.cpp G163.cpp M1978.cpp M1981.cpp)
endif()

if(HAS_HEATERS_SELFTEST_GCODE)
  target_sources(firmware PRIVATE M1987.cpp)
endif()

if(HAS_LEDS)
  target_sources(firmware PRIVATE M150.cpp)
endif()

if(HAS_SPOOL_JOIN)
  target_sources(firmware PRIVATE M864.cpp)
endif()

if(HAS_TOOLCHANGER)
  target_sources(firmware PRIVATE P.cpp)
endif()

if(HAS_TOOL_MAPPING)
  target_sources(firmware PRIVATE M863.cpp)
endif()

if(HAS_TOOL_OFFSET_PIN_CALIBRATION)
  target_sources(firmware PRIVATE G425.cpp)
endif()

if(HAS_GUI)
  target_sources(firmware PRIVATE M0.cpp)
endif()

if(HAS_PHASE_STEPPING_CALIBRATION)
  target_sources(firmware PRIVATE M1977.cpp)
endif()

if(HAS_INPUT_SHAPER_CALIBRATION)
  target_sources(firmware PRIVATE M1959.cpp)
endif()

if(HAS_MANUAL_BELT_TUNING)
  target_sources(firmware PRIVATE M961.cpp)
  if(HAS_INPUT_SHAPER_CALIBRATION)
    target_sources(firmware PRIVATE M1993_od3d.cpp M1997_od3d.cpp M2004_od3d.cpp M2005_od3d.cpp M2006_od3d.cpp) # OneDrop3D (F22, F33, M2004, M2005, M2006)
    target_sources(firmware PRIVATE M1989_od3d.cpp) # OneDrop3D : assistant de calibration (INDX : série « Accéléromètre »)
  endif()
endif()

if(CONNECT)
  target_sources(firmware PRIVATE M1200.cpp)
endif()

if(HAS_CHAMBER_FILTRATION_API)
  target_sources(firmware PRIVATE M147_148.cpp)
endif()

if(HAS_DOOR_SENSOR_CALIBRATION)
  target_sources(firmware PRIVATE M1980.cpp)
endif()

if(HAS_INDX)
  target_sources(firmware PRIVATE M1982.cpp M1983.cpp M1984.cpp)
endif()

if(HAS_GANTRY_SQUARENESS_CHECK)
  target_sources(firmware PRIVATE M1988.cpp)
endif()

if(HAS_HTCONTROLLER AND HAS_SELFTEST)
  target_sources(firmware PRIVATE M1989.cpp)
endif()

if(HAS_WASTEBIN_COUNTER)
  target_sources(firmware PRIVATE M1986.cpp)
endif()

if(HAS_TOOL_OFFSET_SENSOR)
  target_sources(firmware PRIVATE G427.cpp M1985.cpp)
endif()

if(HAS_PRECISE_HOMING_COREXY)
  target_sources(firmware PRIVATE M9202.cpp)
endif()

if(HAS_ESP)
  target_sources(firmware PRIVATE M1703.cpp)
endif()

if(HAS_AUTO_RETRACT)
  target_sources(firmware PRIVATE M1705.cpp)
endif()

if(HAS_CHAMBER_VENTS)
  target_sources(firmware PRIVATE M870.cpp)
endif()

if(HAS_NOZZLE_CLEANER)
  target_sources(firmware PRIVATE G750.cpp)
endif()

if(HAS_TOOLCHANGER OR HAS_MMU2)
  target_sources(firmware PRIVATE M9934.cpp)
endif()

if(HAS_CRASH_DETECTION)
  target_sources(firmware PRIVATE M9944.cpp)
endif()

if(HAS_NOZZLE_CLEANER_LITE)
  # OneDrop3D (T226) : essuyeur de buse ; T234 : origine X/Y vérifiée
  target_sources(firmware PRIVATE M2031_od3d.cpp M2032_od3d.cpp)
endif()
# OneDrop3D : mode stylo (M2020 à M2022) ; hors de la CORE One, M2020 refuse le fichier
target_sources(firmware PRIVATE M2020_od3d.cpp)
if(HAS_OD3D_QUICK_START)
  # T213 : départ rapide
  target_sources(firmware PRIVATE M2030_od3d.cpp)
endif()
