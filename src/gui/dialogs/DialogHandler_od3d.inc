// OneDrop3D : recopié tel quel dans DialogHandler.cpp par son #include, à la même place (socle-5, T133 : déplacement
// pur, sans changement de code). Ce texte utilise FSMScreenDef, FSMDialogDef et open_base de DialogHandler.cpp.
#if HAS_OD3D_UI()
/// OneDrop3D (T105) : plus de fenêtre pour une étape (chargement, retrait, changement, MMU) : le bandeau d'état de l'en-tête
/// la montre, d'un écran à l'autre. L'étape demandée ou une question de Prusa : une feuille courte, non bloquante, construite ici dans la
/// place des dialogues (libre : Load_unload est la machine du dessus) ; une erreur qui demande un geste ouvre son écran,
/// fermé dès qu'elle est réglée. Mêmes réponses qu'avant : rien ne change du côté de l'imprimante.
struct FSMLoadUnloadDef : public FSMScreenDef<ClientFSM::Load_unload, od3d::ScreenLoadUnload> {
    using Base = FSMScreenDef<ClientFSM::Load_unload, od3d::ScreenLoadUnload>;

    [[nodiscard]] static bool open([[maybe_unused]] fsm::BaseData data) {
        if (gui_get_nesting()) {
            return false; // comme open_base() : change() suit open() et ne doit pas trouver l'interface imbriquée
        }
        od3d::operation::begin(od3d::atelier::take_request().has_value()); // le nom de l'opération (« Chargement 2 ») pour toute sa durée
        return true;
    }

    static void close() {
        od3d::operation::end();
        if (Screens::Access()->IsScreenOnStack<od3d::ScreenLoadUnload>()) {
            Base::close();
        }
        od3d::atelier::release_request(); // une commande du MMU en plusieurs fois garde son nom quelques secondes
    }

    [[nodiscard]] static bool change(fsm::BaseData data) {
        return follow(data, true);
    }

    static void reopen_if_lost(fsm::BaseData data) {
        (void)follow(data, false); // la feuille suit l'écran courant ; l'écran d'erreur fermé par un onglet revient
    }

    static bool follow(fsm::BaseData data, bool changed) {
        if (gui_get_nesting()) {
            return false; // comme open_base() : rien ne s'ouvre sous une fenêtre bloquante
        }
        const PhasesLoadUnload phase = GetEnumFromPhaseIndex<PhasesLoadUnload>(data.GetPhase());
        if (od3d::op_status::need_of(phase) == od3d::op_status::Need::fix) {
            od3d::operation::after_error();
            const bool opened = Screens::Access()->IsScreenOnStack<od3d::ScreenLoadUnload>();
            if (!opened && !open_base(screen, data)) {
                return false;
            }
            return (opened && !changed) || Base::change(data);
        }
        if (Screens::Access()->IsScreenOnStack<od3d::ScreenLoadUnload>()) {
            // L'erreur est réglée : retour au bandeau. Une question qui suit attend le tour suivant, sur l'écran d'en dessous
            Screens::Access()->close_screen<od3d::ScreenLoadUnload>();
            return true;
        }
        od3d::operation::follow(mem_space, std::to_underlying(phase));
        return true;
    }
};
#endif

#if HAS_OD3D_UI()
/// OneDrop3D : le « Patientez » (origine, palpage) peut être réduit dans l'en-tête (dialog_wait_od3d.hpp) ; pendant nos
/// processus, il y reste d'emblée. Réduit, le dialogue n'existe pas : la machine n'attend jamais l'utilisateur, ses
/// alertes sont d'autres machines, qui s'ouvrent par-dessus. Ouvert ou fermé ici seulement, hors de ses événements.
struct FSMWaitDef : public FSMDialogDef<ClientFSM::Wait, od3d::DialogWait> {
    using Base = FSMDialogDef<ClientFSM::Wait, od3d::DialogWait>;

    [[nodiscard]] static bool open(fsm::BaseData data) {
        if (od3d::island::wait_opens_minimized()) {
            return true;
        }
        Screens::Access()->Draw(); // une liste à moitié couverte par la feuille n'est plus peinte : la peindre avant
        return Base::open(data);
    }

    static void close() {
        od3d::island::wait_end();
        Base::close();
    }

    [[nodiscard]] static bool change(fsm::BaseData data) {
        return !DialogHandler::Access().ptr || Base::change(data);
    }

    /// À chaque tour : réduit depuis son bouton (ou sa flèche), ou rouvert depuis la pastille
    static void reopen_if_lost(fsm::BaseData data) {
        if (gui_get_nesting()) {
            return;
        }
        auto &ptr = DialogHandler::Access().ptr;
        if (od3d::island::wait_minimized() && ptr) {
            Base::close();
        } else if (!od3d::island::wait_minimized() && !ptr) {
            (void)Base::open(data);
        }
    }
};
#endif

#if HAS_OD3D_UI()
/// OneDrop3D : pendant une série de l'assistant de calibration, les assistants de Prusa qu'elle lance sans question
/// (M1959 A, M1977 U A) ne prennent pas l'écran : on garde la main (retour, onglets), l'écran de l'assistant les suit en
/// direct, la pastille de l'en-tête montre l'étape. Son « Annuler » leur envoie « Abandonner ».
template <ClientFSM fsm_, typename Screen_>
struct FSMAssistantDef : public FSMScreenDef<fsm_, Screen_> {
    using Base = FSMScreenDef<fsm_, Screen_>;
    static inline bool hidden = false;

    [[nodiscard]] static bool open(fsm::BaseData data) {
        hidden = od3d::calibration_series_running();
        return hidden || Base::open(data);
    }

    static void close() {
        if (std::exchange(hidden, false)) {
            return;
        }
        Base::close();
    }

    [[nodiscard]] static bool change(fsm::BaseData data) {
        return hidden || Base::change(data);
    }

    static void reopen_if_lost(fsm::BaseData data) {
        if (!hidden) {
            Base::reopen_if_lost(data);
        }
    }
};
#endif

