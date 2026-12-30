target_sources(
  firmware
  PRIVATE accelerometer_guide_od3d.cpp
          atelier_od3d.cpp
          dialog_wait_od3d.cpp
          file_list_od3d.cpp
          folder_page_od3d.cpp
          island_od3d.cpp
          menu_od3d.cpp
          motion_od3d.cpp
          perf_od3d.cpp
          print_info_od3d.cpp
          prusa_text_od3d.cpp
          screen_climate_od3d.cpp
          screen_damping_od3d.cpp
          screen_fan_response_od3d.cpp
          screen_files_od3d.cpp
          screen_filament_presets_od3d.cpp
          screen_home_od3d.cpp
          screen_menu_od3d.cpp
          screen_mmu_od3d.cpp
          screen_move_od3d.cpp
          screen_music_od3d.cpp
          screen_printing_od3d.cpp
          screen_resume_od3d.cpp
          screen_settings_od3d.cpp
          screen_boot_sounds_od3d.cpp
          screen_plate_od3d.cpp
          screen_progress_od3d.cpp
          screen_sleep_od3d.cpp
          screen_update_od3d.cpp
          screen_speed_map_od3d.cpp
          screen_temperatures_od3d.cpp
          led_bar_od3d.cpp
          sleep_gui_od3d.cpp
          spinner_od3d.cpp
          frost_od3d.cpp
          spool_draw.cpp
          spool_sheet_od3d.cpp
          theme_od3d.cpp
          theme_perso_od3d.cpp
          screen_themes_od3d.cpp
          thumb_od3d.cpp
          thumbnail_od3d.cpp
          thumb_draw_od3d.cpp
          thumb_reduce_od3d.cpp
          thumb_source_od3d.cpp
          thumb_prep_od3d.cpp
          thumb_store_od3d.cpp
          value_editor_od3d.cpp
          widgets_od3d.cpp
  )
if(HAS_NOZZLE_CLEANER_LITE)
  # T226 : essuyeur de buse (feature/od3d/wiper_od3d.hpp)
  target_sources(firmware PRIVATE screen_wiper_od3d.cpp screen_wiper_guide_od3d.cpp page_wiper_guide_od3d.cpp)
endif()
# 30/12 : réglages exportés et repris
target_sources(firmware PRIVATE config_clone_menu_od3d.cpp)
if(HAS_CHAMBER_VENTS)
  # 30/12 : aérations du haut, place du levier
  target_sources(firmware PRIVATE screen_vents_od3d.cpp)
endif()
if(PRINTER STREQUAL "COREONE" AND NOT HAS_INDX)
  # 27/12 : bac de purge (feature/od3d/purge_bin_od3d.hpp)
  target_sources(firmware PRIVATE screen_purge_bin_od3d.cpp)
endif()
if(HAS_CANCEL_OBJECT)
  # Annuler des objets sur le plan du plateau (retour du 26/11), à la place de la liste de Prusa
  target_sources(firmware PRIVATE screen_objects_od3d.cpp)
endif()
if(NOT HAS_INDX)
  # Régulation MPC (F7, OD3D_MPCTEMP) et équerrage XY (F15, OD3D_SKEW_CORRECTION_XY) : pas avec l'INDX
  target_sources(firmware PRIVATE screen_mpc_od3d.cpp screen_skew_od3d.cpp)
endif()
if(HAS_MMU2)
  # Écrans du MMU : changement de bobine (M704/M705), tube PTFE, vitesse de la poulie, test de frottement, mise à jour
  # USB (l'étagère de l'Atelier, screen_mmu_od3d.cpp, sert aussi à l'INDX : ses parties MMU y sont sous HAS_MMU2)
  target_sources(
    firmware PRIVATE screen_mmu_rub_od3d.cpp screen_mmu_speed_od3d.cpp screen_mmu_usb_od3d.cpp screen_ptfe_od3d.cpp
                     screen_spool_od3d.cpp
    )
endif()
if(HAS_MANUAL_BELT_TUNING AND HAS_INPUT_SHAPER_CALIBRATION)
  # Assistant de calibration (feature/od3d/CMakeLists.txt) ; INDX : série « Accéléromètre » seulement
  target_sources(firmware PRIVATE screen_calib_assistant_od3d.cpp screen_shaper_od3d.cpp)
endif()
if(HAS_LOADCELL AND HAS_MMU2)
  # Mesures à la cellule de charge par emplacement du MMU (feature/od3d/CMakeLists.txt)
  target_sources(
    firmware
    PRIVATE screen_collision_od3d.cpp
            screen_e_jump_od3d.cpp
            screen_nozzle_expansion_od3d.cpp
            screen_pa_od3d.cpp
            screen_spool_calib_od3d.cpp
    )
endif()
# État des opérations sur le filament (T113) : lu dans gui_loop, source du bandeau d'état
target_sources(firmware PRIVATE op_status_gui_od3d.cpp)
# Moteur par bandes (PLAN_2026-12-10_interface.md §3.1)
target_sources(firmware PRIVATE canvas_od3d.cpp canvas_fw_od3d.cpp)
# Le calcul des points d'une page dure autant que leur envoi : ce fichier seul est optimisé pour la vitesse
set_source_files_properties(canvas_od3d.cpp TARGET_DIRECTORY firmware PROPERTIES COMPILE_OPTIONS -O2)
if(HAS_OD3D_STYLO)
  # Mode stylo : le guide (E1 à E12, refus, calages), en page (T129)
  target_sources(firmware PRIVATE screen_stylo_od3d.cpp)
endif()
# Composants et pages de référence (PLAN_2026-12-10_interface.md §3.5, §7.2) : rien ne les appelle encore, l'édition des
# liens les retire
target_sources(firmware PRIVATE ui_od3d.cpp page_demo_od3d.cpp)
# Sortie à l'écran du moteur par bandes (PageScreen, Zone, Sheet) et page d'essai de Diagnostic (PLAN_2026-12-10_interface.md
# §7.5, T101) : B7 retire la page d'essai
target_sources(firmware PRIVATE page_screen_od3d.cpp screen_demo_od3d.cpp)
# Réglages et sous-menus au gabarit du moteur par bandes (PLAN_2026-12-10_interface.md §7.6, T102) : l'onglet Réglages
# et la feuille de l'éditeur de valeur en pages
target_sources(firmware PRIVATE page_settings_od3d.cpp page_value_editor_od3d.cpp)
# Accueil au gabarit du moteur par bandes (PLAN_2026-12-10_interface.md §7.7, T103)
target_sources(firmware PRIVATE page_home_od3d.cpp)
# Atelier et MMU au gabarit du moteur par bandes (PLAN_2026-12-10_interface.md §7.10, T106) : étagère et choix d'une
# bobine, trois panneaux (moteurs du MMU, musique), fiche d'une bobine
target_sources(firmware PRIVATE page_shelf_od3d.cpp page_panels_od3d.cpp page_spool_sheet_od3d.cpp)
# Atelier et MMU (T106, suite) : assistant et utilisation d'une bobine, vitesse de la poulie, débit et température, MMU
# par l'USB, déplacer les axes, températures. Pages pures : sans condition (l'édition des liens retire celles qu'un
# firmware n'appelle pas)
target_sources(
  firmware PRIVATE page_spool_od3d.cpp page_mmu_speed_od3d.cpp page_mmu_rub_od3d.cpp page_spool_calib_od3d.cpp
                   page_mmu_usb_od3d.cpp page_move_od3d.cpp page_temperatures_od3d.cpp
  )
# Le modèle de l'imprimante et ses pièces, la mise à jour en page (essai du 26/12)
target_sources(firmware PRIVATE page_printer_model_od3d.cpp screen_printer_model_od3d.cpp page_update_od3d.cpp)
# Imprimer au gabarit du moteur par bandes (PLAN_2026-12-10_interface.md §7.8, T104) : la grille des fichiers, « Avant
# l'impression » et les objets à annuler en pages
target_sources(firmware PRIVATE page_files_od3d.cpp page_preview_od3d.cpp)
if(HAS_CANCEL_OBJECT)
  target_sources(firmware PRIVATE page_objects_od3d.cpp)
endif()
# Impression, bandeau d'état, en-tête (PLAN_2026-12-10_interface.md §7.9, T105) : l'écran Impression en page, les
# feuilles de la question et de l'échec, l'écran d'une erreur qui demande un geste
target_sources(firmware PRIVATE confirm_od3d.cpp page_printing_od3d.cpp page_status_od3d.cpp status_sheet_od3d.cpp)
# Calibrations et assistant au gabarit « écran de mesure » (PLAN_2026-12-10_interface.md §7.11, T107)
target_sources(firmware PRIVATE page_calibrations_od3d.cpp)
# Page du mode stylo (T129) : pure, sans condition (son pictogramme sert à l'Impression et à « Avant l'impression » ;
# l'édition des liens retire le guide des firmwares sans mode stylo)
target_sources(firmware PRIVATE page_stylo_od3d.cpp)
# Choix du thème en page (PLAN_2026-12-10_interface.md §7.13, T109)
target_sources(firmware PRIVATE page_themes_od3d.cpp)
