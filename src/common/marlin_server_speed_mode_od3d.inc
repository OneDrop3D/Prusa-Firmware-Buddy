// OneDrop3D : recopié tel quel dans _server_print_loop() (marlin_server.cpp), après feedrate_percentage = 100 d'un
// départ de fichier, par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code).
            // Rien de l'impression d'avant (audit du 22/12, n° 70)
            od3d::speed_mode::quiet = false;
            od3d::feature_marks::set_careful(false);
            od3d::feature_marks::current = od3d::feature_marks::other;
            // OneDrop3D (08/12) : le mode de vitesse choisi dans « Avant l'impression », pour cette impression seulement
            if (const auto mode = od3d::speed_mode::take_print_choice()) {
                feedrate_percentage = od3d::speed_mode::start(*mode); // IMP-202 : un mode rapide attend la 2e couche
                od3d::speed_mode::quiet = (*mode == od3d::speed_mode::Mode::quiet);
                od3d::feature_marks::set_careful(*mode == od3d::speed_mode::Mode::careful); // T234
            }
