# Banc d'images du moteur par bandes (PLAN_2026-12-10_interface.md §5, banc.hpp) : les vraies fonctions de dessin
# rendues sur l'hôte, en PPM dans ${CMAKE_BINARY_DIR}/banc-od3d ; utils/od3d/banc_images.py en fait des PNG.
#
# Tout ce qui s'y ajoute est pris tel qu'il existe, sans toucher à ce fichier : les planches et pages du banc
# (*_test.cpp, pages_*.cpp de ce dossier), les composants (src/gui/od3d/ui_od3d.cpp) et les pages
# (src/gui/od3d/page_*_od3d.cpp, sauf page_screen_od3d.cpp, qui vit dans le firmware).

set(banc_gen "${CMAKE_CURRENT_BINARY_DIR}/gen")

# Illustrations des thèmes (comme src/resources/CMakeLists.txt), et icônes de la CORE One avec leur qoi.data (comme
# src/resources/QoiGenerator.cmake) : les vraies img::…
add_custom_command(
  OUTPUT "${banc_gen}/art/legend.art" "${banc_gen}/art/ferrari.art"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/utils/od3d/themes_od3d.py" --art "${banc_gen}/art"
  DEPENDS "${CMAKE_SOURCE_DIR}/utils/od3d/themes_od3d.py"
  COMMENT "Banc d'images : illustrations des thèmes"
  VERBATIM
  )
add_custom_command(
  OUTPUT "${banc_gen}/res/qoi_resources.gen" "${banc_gen}/res/qoi.data"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${banc_gen}/res"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/utils/qoi_packer.py" "${CMAKE_SOURCE_DIR}/src/gui/res/png"
          "${banc_gen}/res/qoi_resources.gen" "${banc_gen}/res/qoi.data" "${CMAKE_SOURCE_DIR}/src/gui/res/COREONE_used_imgs.txt"
  DEPENDS "${CMAKE_SOURCE_DIR}/utils/qoi_packer.py" "${CMAKE_SOURCE_DIR}/src/gui/res/COREONE_used_imgs.txt"
  COMMENT "Banc d'images : icônes"
  VERBATIM
  )

file(GLOB banc_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*_test.cpp ${CMAKE_CURRENT_SOURCE_DIR}/pages_*.cpp)
file(GLOB banc_od3d_sources CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/gui/od3d/ui_od3d.cpp
     ${CMAKE_SOURCE_DIR}/src/gui/od3d/page_*_od3d.cpp
     )
list(FILTER banc_od3d_sources EXCLUDE REGEX "page_screen_od3d\\.cpp$")

add_executable(
  banc_od3d_tests
  ${CMAKE_CURRENT_SOURCE_DIR}/banc.cpp
  ${banc_sources}
  ${banc_od3d_sources}
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/canvas_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/theme_od3d.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/od3d/spool_draw.cpp
  ${CMAKE_SOURCE_DIR}/src/gui/qoi_decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/common/utils/color.cpp
  ${CMAKE_SOURCE_DIR}/src/common/str_utils.cpp
  ${CMAKE_SOURCE_DIR}/src/guiapi/src/Rect16.cpp
  ${CMAKE_SOURCE_DIR}/src/lang/string_view_utf8.cpp
  "${banc_gen}/res/qoi_resources.gen"
  "${banc_gen}/art/legend.art"
  )
target_include_directories(
  banc_od3d_tests BEFORE PUBLIC "${banc_gen}/res" ${CMAKE_CURRENT_SOURCE_DIR}
  )
target_include_directories(
  banc_od3d_tests
  PUBLIC ${CMAKE_SOURCE_DIR}/src
         ${CMAKE_SOURCE_DIR}/src/common
         ${CMAKE_SOURCE_DIR}/src/gui
         ${CMAKE_SOURCE_DIR}/src/guiapi/include
         ${CMAKE_SOURCE_DIR}/src/lang
         ${CMAKE_SOURCE_DIR}/include
  )
target_compile_definitions(
  banc_od3d_tests PRIVATE OD3D_BANC_DIR="${CMAKE_BINARY_DIR}/banc-od3d" OD3D_BANC_ART="${banc_gen}/art"
                          OD3D_BANC_QOI="${banc_gen}/res/qoi.data"
                          OD3D_BANC_PO="${CMAKE_SOURCE_DIR}/src/lang/po/fr/Prusa-Firmware-Buddy_fr.po"
  )
target_link_libraries(banc_od3d_tests font_data buddy_utils byte_utils)
add_catch_test(banc_od3d_tests)
# Le vrai pilote de l'écran, sur un faux écran (carreaux_test.cpp) : lui seul voit les faux en-têtes du matériel
set_source_files_properties(
  ${CMAKE_CURRENT_SOURCE_DIR}/carreaux_test.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/pilote;${CMAKE_SOURCE_DIR}/src/guiapi/src"
  )
