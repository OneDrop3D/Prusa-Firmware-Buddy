target_sources(
  firmware PRIVATE calib_registry_od3d.cpp crash_od3d.cpp store_od3d.cpp fan_response_od3d.cpp live_od3d.cpp lookahead_math_od3d.cpp lookahead_od3d.cpp mpc_control_od3d.cpp mpc_od3d.cpp music_od3d.cpp
                   music_player_od3d.cpp pairing_od3d.cpp pause_reason_od3d.cpp planner_stats_od3d.cpp plate_od3d.cpp preset_priority_od3d.cpp skew_od3d.cpp sleep_math_od3d.cpp sleep_od3d.cpp
                   ui_sounds_od3d.cpp boot_image_od3d.cpp config_clone_od3d.cpp heat_soak_od3d.cpp no_exit_od3d.cpp
  )
# Des fonctions de newlib en plus petit ; sans LTO, pour que l'éditeur de liens les prenne avant libc.a et libm.a
add_library(od3d_newlib OBJECT newlib_od3d.c)
target_compile_options(od3d_newlib PRIVATE -fno-builtin -ffp-contract=off)
set_target_properties(od3d_newlib PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
target_link_libraries(firmware PRIVATE od3d_newlib)
if(BUDDY_ENABLE_CONNECT)
  # Mise à jour automatique, dans le fil réseau de Connect
  target_sources(firmware PRIVATE update_od3d.cpp update_signature_od3d.cpp)
endif()
# F44 : maillage du plateau gardé et repris (G29 P1)
target_sources(firmware PRIVATE mesh_memory_math_od3d.cpp mesh_memory_od3d.cpp)
if(HAS_CHAMBER_API)
  # F29 : climat de la chambre (recettes par matière) et descente douce du plateau
  target_sources(firmware PRIVATE chamber_climate_math_od3d.cpp chamber_climate_od3d.cpp)
endif()
if(HAS_PAUSE)
  # F30 : reprise sans cicatrice (amorce dans le remplissage de l'objet : petite purge, court cordon)
  target_sources(firmware PRIVATE clean_resume_math_od3d.cpp clean_resume_od3d.cpp)
endif()
if(HAS_NOZZLE_CLEANER_LITE)
  # T226 : essuyeur de buse, nettoyage toutes les N couches (M2031) ; T234 : origine X/Y vérifiée (M2032)
  target_sources(firmware PRIVATE wiper_od3d.cpp origin_check_od3d.cpp)
endif()
if(PRINTER STREQUAL "COREONE" AND NOT HAS_INDX)
  # 27/12 : bac de purge devant le plateau
  target_sources(firmware PRIVATE purge_bin_od3d.cpp)
endif()
if(HAS_CANCEL_OBJECT)
  # Place des objets sur le plateau, pour le plan de « Annuler des objets » (retour du 26/11)
  target_sources(firmware PRIVATE object_map_od3d.cpp)
endif()
if(HAS_SPOOL_JOIN AND HAS_MMU2)
  # F3 : relais de bobine permanents, entre emplacements du MMU (INDX : les relais de Prusa seulement) ; la bobine de
  # chaque outil du fichier, choisie au départ, changée avant le premier T
  target_sources(firmware PRIVATE spool_join_od3d.cpp spool_assign_od3d.cpp spool_remap_od3d.cpp)
endif()
# Bobine de chaque outil du fichier ; partout : les métadonnées d'un fichier (print_info_od3d) en lisent les couleurs
target_sources(firmware PRIVATE spool_assign_math_od3d.cpp)
if(HAS_MMU2)
  # Températures d'impression et de ramming de chaque bobine, choisies pendant l'impression
  target_sources(firmware PRIVATE hand_temps_od3d.cpp)
  # Mise à jour du firmware du MMU par son USB : M709 S2 coupe la communication
  target_sources(firmware PRIVATE mmu_usb_od3d.cpp)
  # Firmware du MMU écrit par l'imprimante, le MMU branché sur le port USB avant (classe de l'hôte USB, AVR109)
  target_sources(firmware PRIVATE avr109_od3d.cpp mmu_flash_od3d.cpp)
  # F41 : tube PTFE avant du MMU mesuré (M1999)
  target_sources(firmware PRIVATE ptfe_od3d.cpp)
  # F43 : filament chargé retenu après un redémarrage, ni rechargement ni purge s'il est déjà dans la buse
  target_sources(firmware PRIVATE filament_memory_od3d.cpp)
  # N4 : vitesse de la poulie du MMU mesurée (M2002) ; F10 : pointe du filament suivie par emplacement
  target_sources(firmware PRIVATE mmu_speed_od3d.cpp tip_od3d.cpp)
  # T188 : test de frottement du MMU (M2007)
  target_sources(firmware PRIVATE mmu_rub_od3d.cpp)
endif()
if(HAS_MMU2 AND HAS_FILAMENT_TRACKER)
  # F13 : suivi du poids des bobines du MMU
  target_sources(firmware PRIVATE spool_usage_math_od3d.cpp spool_usage_od3d.cpp)
endif()
if(HAS_INPUT_SHAPER_CALIBRATION)
  # Choix du filtre de M1959 accéléré, même résultat que Prusa
  target_sources(firmware PRIVATE shaper_fit_math_od3d.cpp)
endif()
if(HAS_MANUAL_BELT_TUNING AND HAS_INPUT_SHAPER_CALIBRATION)
  # F22 : vitesses critiques (M1993) ; F33 :
  # amortissement des axes (M1997) ; ACC-1 : vérification commune de l'accéléromètre ; accélération max utile (M2004)
  # et vibrations des ventilateurs (M2001 V) ; assistant de calibration (M1989) : ces tests, puis cellule de charge et MPC
  # (INDX : la série « Accéléromètre » seulement)
  target_sources(
    firmware
    PRIVATE accelerometer_od3d.cpp
            calib_assistant_od3d.cpp
            damping_math_od3d.cpp
            damping_od3d.cpp
            speed_map_math_od3d.cpp
            speed_map_od3d.cpp
            vibration_math_od3d.cpp
            vibration_od3d.cpp
    )
endif()
if(HAS_LOADCELL AND HAS_MMU2)
  # F4 : outil de mesure par la cellule de charge et pressure advance par emplacement ; F6 :
  # température minimale par emplacement ; F38 : sécurité collision / warping ; M2003 : dilatation de la buse mesurée ;
  # M2000 : accélération du filament
  target_sources(
    firmware
    PRIVATE collision_math_od3d.cpp
            collision_od3d.cpp
            force_probe_od3d.cpp
            force_trace_od3d.cpp
            measure_session_od3d.cpp
            nozzle_expansion_math_od3d.cpp
            nozzle_expansion_od3d.cpp
            pa_math_od3d.cpp
            pa_od3d.cpp
            pattern_math_od3d.cpp
            spool_calib_math_od3d.cpp
            spool_calib_od3d.cpp
            e_jump_math_od3d.cpp
            e_jump_od3d.cpp
    )
endif()
if(HAS_OD3D_STYLO)
  # Mode stylo (doc/od3d/STYLO.md) : guide, calages, sûreté ; calculs purs testés
  target_sources(firmware PRIVATE stylo_math_od3d.cpp stylo_od3d.cpp)
  # T228 : limites de vitesse, 3 niveaux (CORE One seulement, comme les plafonds de Configuration_COREONE.h)
  target_sources(firmware PRIVATE speed_limits_od3d.cpp)
endif()
