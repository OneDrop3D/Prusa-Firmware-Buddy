// OneDrop3D : recopié tel quel dans le switch de GcodeSuite::process_parsed_command_custom() (gcode.cpp), après le
// case 1987 de Prusa, par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code).
// Chaque code ajouté ici se déclare aussi dans PrusaGcodeSuite.hpp.
        case 1990: // OneDrop3D
            PrusaGcodeSuite::M1990();
            break;
#if ENABLED(OD3D_SKEW_CORRECTION_XY)
        case 852: // OneDrop3D : équerrage XY (retiré de Marlin par Prusa)
            PrusaGcodeSuite::M852();
            break;
#endif
        case 1991: // OneDrop3D
            PrusaGcodeSuite::M1991();
            break;
#if HAS_MANUAL_BELT_TUNING() && HAS_INPUT_SHAPER_CALIBRATION()
        case 1993: // OneDrop3D (F22)
            PrusaGcodeSuite::M1993();
            break;
        case 1997: // OneDrop3D (F33)
            PrusaGcodeSuite::M1997();
            break;
        case 2004: // OneDrop3D : accélération max utile
            PrusaGcodeSuite::M2004();
            break;
        case 2005: // OneDrop3D : pose de l'accéléromètre
            PrusaGcodeSuite::M2005();
            break;
        case 2006: // OneDrop3D : vérification de l'input shaper
            PrusaGcodeSuite::M2006();
            break;
        case 1989: // OneDrop3D : assistant de calibration (INDX : série « Accéléromètre »)
            PrusaGcodeSuite::M1989();
            break;
#endif
#if HAS_LOADCELL() && HAS_MMU2() // OneDrop3D : mesures par emplacement du MMU (pas sur l'INDX)
        case 1994: // OneDrop3D (F4)
            PrusaGcodeSuite::M1994();
            break;
#endif
#if HAS_CHAMBER_API()
        case 1998: // OneDrop3D (F29)
            PrusaGcodeSuite::M1998();
            break;
#endif
#if HAS_MMU2()
        case 1999: // OneDrop3D (F41)
            PrusaGcodeSuite::M1999();
            break;
        case 2002: // OneDrop3D (N4)
            PrusaGcodeSuite::M2002();
            break;
        case 2007: // OneDrop3D (T188) : test de frottement du MMU
            PrusaGcodeSuite::M2007();
            break;
#endif
#if HAS_LOADCELL() && HAS_MMU2()
        case 1996: // OneDrop3D (F6)
            PrusaGcodeSuite::M1996();
            break;
#endif
        case 2001: // OneDrop3D (N3)
            PrusaGcodeSuite::M2001();
            break;
#if HAS_LOADCELL() && HAS_MMU2() && HAS_NOZZLE_THERMAL_COMPENSATION()
        case 2003: // OneDrop3D : dilatation de la buse
            PrusaGcodeSuite::M2003();
            break;
#endif
#if HAS_LOADCELL() && HAS_MMU2()
        case 2000: // OneDrop3D : accélération du filament
            PrusaGcodeSuite::M2000();
            break;
#endif
        case 2010: // OneDrop3D (lot UI-0) : mesure de l'écran
            PrusaGcodeSuite::M2010();
            break;
#if HAS_PAUSE()
        case 2011: // OneDrop3D (F30) : type de tracé, rendu par la lecture du fichier
            PrusaGcodeSuite::M2011();
            break;
#endif
        case 2020: // OneDrop3D : mode stylo (doc/od3d/STYLO.md) ; refusé hors de la CORE One
            PrusaGcodeSuite::M2020();
            break;
        case 2021:
            PrusaGcodeSuite::M2021();
            break;
        case 2022:
            PrusaGcodeSuite::M2022();
            break;
#if HAS_OD3D_QUICK_START()
        case 2030: // OneDrop3D (T213) : départ rapide
            PrusaGcodeSuite::M2030();
            break;
#endif
#if HAS_NOZZLE_CLEANER_LITE()
        case 2031: // OneDrop3D (T226) : essuyeur de buse
            PrusaGcodeSuite::M2031();
            break;
        case 2032: // OneDrop3D (T234) : origine X/Y vérifiée, mode Soigné
            PrusaGcodeSuite::M2032();
            break;
#endif
#if ENABLED(OD3D_MPCTEMP)
        case 306: // OneDrop3D (F7) : régulation MPC de la buse (absente du Marlin de Prusa)
            PrusaGcodeSuite::M306();
            break;
#endif
