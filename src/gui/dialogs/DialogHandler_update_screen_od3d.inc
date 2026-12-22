// OneDrop3D : recopié tel quel au début de DialogHandler::update_screen() (DialogHandler.cpp) par son #include, à la
// même place (socle-5, T133 : déplacement pur, sans changement de code). Corps de fonction : il lit new_top et
// current_fsm_top, et FSMPrintDef, visit_display_config de DialogHandler.cpp.
#if HAS_OD3D_UI()
    // OneDrop3D : impression finie pendant qu'une autre machine la recouvrait (son close() n'a pas été appelé) : la
    // suivante doit rouvrir l'écran Impression
    if (FSMPrintDef<ClientFSM::Printing>::shown && !marlin_vars().peek_fsm_states([](const auto &states) { return states.is_active(ClientFSM::Printing); })) {
        FSMPrintDef<ClientFSM::Printing>::shown = false;
    }

    // OneDrop3D : impression terminée ou arrêtée dont l'écran n'est plus sur la pile (onglet, retour, fin pendant qu'on
    // était ailleurs) : fermée comme par son « Accueil », plus de pastille ni d'écran de fin qui revient (retour du
    // 24/11 : « aprés un aret ou la fin d'une impression si on a pas cliquer sur accueil on a toujour le pop up »)
    // I-04 : un bandeau le dit, une fois (sinon elle disparaissait sans trace). Pas en Exit : on a déjà quitté l'écran de
    // fin par son « Accueil ».
    static bool end_noticed = false;
    if (FSMPrintDef<ClientFSM::Printing>::shown && od3d::print_ended() && !Screens::Access()->IsScreenOnStack<od3d::ScreenPrinting>()) {
        const marlin_server::State state = marlin_vars().print_state;
        if (!end_noticed && state != marlin_server::State::Exit) {
            od3d::show_print_end(state == marlin_server::State::Finished);
        }
        end_noticed = true;
        marlin_client::print_exit(); // sans effet hors de Finished / Aborted
    } else if (!od3d::print_ended()) {
        end_noticed = false;
        if (marlin_client::is_printing()) {
            // Audit du 22/12, n° 59 : une clé remise pendant une impression, d'un autre écran que l'accueil : sans cela, il
            // ouvrait « Avant l'impression » tout seul une fois l'impression finie
            GuiMediaEventsHandler::ConsumeOneClickPrinting();
        }
    } else if (FSMPrintDef<ClientFSM::Printing>::shown && !end_noticed && !Screens::Access()->IsScreenOpened<od3d::ScreenPrinting>()) {
        // PAGES-14 : l'écran Impression est sous Paramètres ou Vitesse : le bandeau le dit aussi, sans fermer l'impression
        // (son écran de fin attend au retour)
        if (marlin_vars().print_state != marlin_server::State::Exit) {
            od3d::show_print_end(marlin_vars().print_state == marlin_server::State::Finished);
        }
        end_noticed = true;
    }

    // OneDrop3D : écran de la machine à états fermé par nos onglets alors qu'elle continue (voir reopen_if_lost)
    if (new_top && current_fsm_top && new_top->fsm_type == current_fsm_top->fsm_type) {
        visit_display_config(new_top->fsm_type, [&]<typename Config>(Config) {
            if constexpr (requires { Config::reopen_if_lost(new_top->data); }) {
                Config::reopen_if_lost(new_top->data);
            }
        });
    }
#endif

