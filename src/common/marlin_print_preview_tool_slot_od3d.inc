// OneDrop3D : recopié tel quel dans PrintPreview::stateFromPrinterCheck() (marlin_print_preview.cpp), avant le rapport
// de compatibilité, par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code). Il lit tool_mapper et od3d_auto_unload.
#if HAS_MMU2()
    // OneDrop3D : « Imprimer maintenant » d'un G-code mono-outil (préréglage d'imprimante sans MMU3 dans PrusaSlicer) :
    // son T0 sur l'emplacement que montre « Avant l'impression » (filament chargé ou bobine de la même matière), pas
    // l'emplacement 1 de Prusa quelle que soit sa bobine. Échangé avec l'outil du G-code de cet emplacement : chaque
    // emplacement garde un outil, le M702 de mmu_filament_inserted_wait_user retrouve celui du filament à décharger
    if (od3d_auto_unload && !tool_mapper.is_enabled() && GCodeInfo::getInstance().is_singletool_gcode()) {
        const uint8_t slot = od3d::filament_memory::single_tool_slot(GCodeInfo::getInstance().get_extruder_info(GcodeToolIndex::from_raw(0)).filament_name.data());
        if (slot != 0) {
            tool_mapper.reset();
            tool_mapper.set_mapping(GcodeToolIndex::from_raw(0), VirtualToolIndex::from_raw(slot));
            tool_mapper.set_mapping(GcodeToolIndex::from_raw(slot), VirtualToolIndex::from_raw(0));
            tool_mapper.set_enable(true);
        }
    }
#endif

