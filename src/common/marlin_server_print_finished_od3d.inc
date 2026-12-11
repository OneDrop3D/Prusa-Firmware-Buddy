// OneDrop3D : recopié tel quel dans _server_print_loop() (marlin_server.cpp), État Finishing_ParkHead, juste après
// finalize_print(true), par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code).
            od3d::ui_sounds::play(od3d::ui_sounds::Cue::print_done); // OneDrop3D (08/12) : impression terminée
            od3d::music::on_print_finished(); // OneDrop3D (F18) : musique en fin d'impression, si demandée
#if HAS_CHAMBER_API()
            od3d::chamber_climate::on_print_finished(); // OneDrop3D (F29) : descente douce du plateau, si demandée
#endif
