// OneDrop3D : recopié tel quel dans _server_print_loop() (marlin_server.cpp), État Resuming_ExecutingGCodeInterrupt, juste avant
// unpark_head_XY(), par son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code). Il lit crash_s et server.resume.
#if HAS_PAUSE()
        // OneDrop3D (F30) : reprise sans cicatrice (option) : amorce dans le remplissage de l'objet (petite purge, court
        // cordon), puis le retour de Prusa ; rien si coupée ou sans remplissage connu. Comme unpark_prime : seulement à
        // la reprise d'une pause (pas pendant une reprise après collision)
    #if HAS_CRASH_DETECTION()
        if (crash_s.get_state() == Crash_s::PRINTING)
    #endif
        {
            od3d::clean_resume::before_unpark(server.resume.pos.z, server.resume.pos.e);
        }
#endif

