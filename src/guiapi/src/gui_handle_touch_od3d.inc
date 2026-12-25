// OneDrop3D : recopié tel quel dans gui_handle_touch() (gui.cpp), après ResetTimeout(), par son #include, à la même
// place (socle-5, T133 : déplacement pur, sans changement de code). Corps de fonction : son return sort de la fonction.
#if OD3D_SLEEP()
    od3d::knob_marker::touch(); // OneDrop3D (25/12) : posé et levé pendant un dessin, gui_loop_od3d.inc ne l'a pas vu
    if (od3d::sleep::swallow_touch()) {
        return; // OneDrop3D (F39) : le toucher qui réveille l'écran n'agit pas
    }
#endif
    od3d::perf::input(od3d::perf::Cause::touch);
    gui_redraw_timer.reset(); // OneDrop3D (lot UI-0) : dessin tout de suite, comme la molette

