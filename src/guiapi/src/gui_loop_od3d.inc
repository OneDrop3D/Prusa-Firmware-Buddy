// OneDrop3D : recopié tel quel dans gui_loop() (gui.cpp), juste avant gui_redraw(), par son #include, à la même place
// (socle-5, T133 : déplacement pur, sans changement de code).
#if OD3D_SLEEP()
    od3d::sleep::gui_step(); // OneDrop3D (F39) : mode veille
    od3d::knob_marker::gui_step(); // OneDrop3D (19/12) : le repère de la molette s'éteint
#endif
#if HAS_OD3D_UI()
    od3d::op_status::gui_step(); // OneDrop3D (T113) : action en cours et dernière action échouée
#endif
#if HAS_OD3D_UI() && HAS_TOUCH()
    // OneDrop3D : la cible sous le doigt s'éclaire (od3d::finger_on, lue au LOOP) : tout de suite à la pose et au lever, sans
    // attendre les 40 ms d'une animation. Un 2e LOOP 30 ms après la pose : une ligne de liste s'éclaire si le doigt n'a pas glissé
    static bool finger = false, second = false;
    static uint32_t finger_ms = 0;
    if (touchscreen.held_point().has_value() != finger) {
        finger = second = !finger;
        finger_ms = ticks_ms();
        gui_reset_loop_timer();
        gui_redraw_timer.reset();
        if (finger) {
            od3d::knob_marker::touch(); // le repère de la molette s'éteint
            od3d::motion::finish(); // un nouveau contact : tout à sa place finale
        }
    } else if (second && ticks_ms() - finger_ms >= 30) {
        second = false;
        gui_reset_loop_timer();
        gui_redraw_timer.reset();
    }
#endif
#if HAS_OD3D_UI()
    od3d::thumb_prep::gui_step(); // OneDrop3D (22/12) : liste de la clé et images des fichiers, préparées d'avance
    od3d::accelerometer_step(); // OneDrop3D (audit du 22/12, n° 3) : une demande du réseau refusée à cause de l'accéléromètre
#endif
    od3d::stylo_gui::step(); // OneDrop3D : mode stylo, l'écran du guide s'ouvre et se ferme seul
#if HAS_OD3D_UI()
    if (od3d::motion::gui_step()) { // OneDrop3D (25/12) : l'horloge des animations, en dernier avant le dessin
        gui_redraw_timer.reset(); // son image part tout de suite, sans attendre les 40 ms
    }
#endif
