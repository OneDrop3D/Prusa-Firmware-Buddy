/// @file
#include "spool_sheet_od3d.hpp"

#include "atelier_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "page_spool_sheet_od3d.hpp"
#include "frost_od3d.hpp"
#include "gesture_od3d.hpp"
#include "op_status_gui_od3d.hpp"
#include "screen_pa_od3d.hpp"
#include "screen_spool_od3d.hpp"

#include <option/has_loadcell.h>
#include <option/has_mmu2.h>
#include <option/has_toolchanger.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <display.hpp>
#if HAS_MMU2()
    #include <feature/od3d/filament_memory_od3d.hpp>
    #include <feature/od3d/spool_usage_od3d.hpp>
    #include <feature/od3d/tip_od3d.hpp>
#endif
#include <i18n.h>
#include <IDialog.hpp>
#include <img_resources.hpp>
#include <knob_event.hpp>
#include <optional>
#include <option/has_touch.h>
#include <ScreenHandler.hpp>
#include <utility>
#if HAS_TOUCH()
    #include <gui.hpp>
    #include <hw/touchscreen/touchscreen.hpp>
    #include <timing.h>
#endif

namespace od3d {

namespace {

    using atelier::Op;

    using Tag = SpoolSheetModel::Tag;

    // La fiche (feuille haute, page_spool_sheet_od3d.hpp) commence sous la bande des bobines de l'accueil
    constexpr Rect16 band = ui::sheet_rect(spool_sheet::size);
    constexpr int16_t top = band.Top();
    static_assert(top == 114, "sous les bobines de l'accueil (jusqu'à y 111 avec leur marge)");
    /// Où un doigt saisit la fiche pour la tirer vers le bas : la poignée et le haut, sauf « Fermer »
    constexpr Rect16 grab_rect = layout::top(band, spool_sheet::head.Bottom() + 1 - top);
    /// Tirée au plus jusque-là : son bord arrondi reste sur l'écran
    constexpr int16_t max_pull = band.Height() - style::radius;

    enum class Choice : uint8_t {
        none,
        load,
        unload,
        insert,
        change,
        material,
        usage,
        preload,
        eject,
        cut,
        pa,
        calibrate,
    };

    class SpoolSheet : public ui::Sheet {
    public:
        SpoolSheet(uint8_t index, ui::Paint under, const void *under_model)
            : SpoolSheet(index, under, under_model, std::make_index_sequence<SpoolSheetModel::tag_count>()) {}

        Choice choice = Choice::none;

    protected:
        void draw() override;
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

    private:
        template <size_t... I>
        SpoolSheet(uint8_t index, ui::Paint under, const void *under_model, std::index_sequence<I...>);

        void fill_head();
        bool in_nozzle() const;
        void enable_actions();

        const uint8_t index;
        const FilamentType type; ///< à l'ouverture, comme loaded : changées depuis, la fiche se ferme
        const bool loaded;

#if HAS_TOUCH()
        /// Fiche tirée vers le bas par sa poignée, toucher au-dessus : suivis à chaque tour de l'interface
        void follow_finger();
        /// Fiche peinte à offset sous sa place : voile au-dessus, bord arrondi et poignée ; ce que le bord a effacé
        /// dans la fiche se recompose quand elle est revenue (restore)
        void paint(int16_t offset);
        void restore();

        enum class Contact : uint8_t {
            none,
            veil, ///< posé au-dessus de la fiche (ou sur l'en-tête) : ferme la fiche au lever
            grab, ///< posé sur la poignée ou le haut de la fiche
            other,
        };
        Contact contact = Contact::none;
        bool pulling = false; ///< la fiche suit le doigt : aucun toucher ni balayage n'agit dedans
        bool springing = false; ///< lâchée avant le tiers : elle remonte
        int16_t offset = 0; ///< décalage voulu
        int16_t drawn = 0; ///< décalage peint
        int16_t wiped = top; ///< bas de ce que le bord a effacé dans la fiche
        uint32_t painted_ms = 0;
#endif
        SpoolSheetModel model;
        std::array<char, 32> pa_text {}; ///< « Avance PA 0.0350 » (F4), le libellé du bouton du PA
        std::array<char, 56> locked_text {}; ///< « Décharger · après l'impression »
        const char *main_label = nullptr; ///< l'action principale quand rien ne s'imprime (msgid), et son icône
        const img::Resource *main_icon = nullptr;
        ui::Zone zones[SpoolSheetModel::tag_count];
        Choice main_choice = Choice::load;
        Choice pa_choice = Choice::calibrate;
    };

    template <size_t... I>
    SpoolSheet::SpoolSheet(uint8_t index, ui::Paint under, const void *under_model, std::index_sequence<I...>)
        : ui::Sheet(spool_sheet::size, ui::paint<SpoolSheetModel, draw_spool_sheet>, &model, under, under_model)
        , index(index)
        , type(FilamentType::for_tool(VirtualToolIndex::from_raw(index)))
        , loaded(in_nozzle())
        , zones { ui::Zone(this, spool_sheet::action(I), I)... } {
        fill_head();
        auto &a = model.actions;
        a[Tag::tag_calibrate] = { .label = ui::tr(N_("Calibrate PA")) };
        a[Tag::tag_change] = { .label = ui::tr(N_("Change spool")), .icon = &img::spool_16x16 };
        a[Tag::tag_material] = { .label = ui::tr(N_("Material and color")), .icon = &img::user_filament_16x16 };
        a[Tag::tag_usage] = { .label = ui::tr(N_("Spool usage")), .icon = &img::info_16x16 };
        a[Tag::tag_preload] = { .label = ui::tr(N_("Preload")), .look = ui::Look::outline };
        a[Tag::tag_eject] = { .label = ui::tr(N_("Eject")), .look = ui::Look::outline };
        a[Tag::tag_cut] = { .label = ui::tr(N_("Cut")), .look = ui::Look::outline };
        a[Tag::tag_close] = { .label = ui::tr(N_("Close")), .look = ui::Look::outline };

        SpoolSheetModel::Action &main = a[Tag::tag_main];
        if (!type && atelier::mmu_enabled()) {
            main_choice = Choice::insert;
            main = { .label = ui::tr(N_("Insert a spool")), .icon = &img::spool_16x16, .look = ui::Look::primary };
        } else if (loaded && type) {
            // Sans MMU, l'outil 0 est toujours choisi : sans matière, c'est un chargement (Prusa demande la matière)
            main_choice = Choice::unload;
            main = { .label = ui::tr(N_("Unload")), .icon = &img::nozzle_16x16, .look = ui::Look::primary };
        } else {
            main_choice = Choice::load;
            main = { .label = ui::tr(N_("Load to nozzle")), .icon = &img::nozzle_16x16, .look = ui::Look::primary };
        }
#if HAS_LOADCELL() && HAS_MMU2()
        // F4 : K mesuré de l'emplacement : « Avance PA 0.0350 », qui ouvre l'écran du PA, toujours (on y regarde la valeur et la
        // courbe même pendant une impression). Sans mesure : « Calibrer l'avance PA » (à faire si le PA de l'imprimante prime),
        // la mesure en un clic, qui charge elle-même la bobine (MMU actif) ; pas pendant une autre mesure
        // K valable pour la buse et la matière (pa::measured), même peu sûr : l'écran du PA dit s'il sert
        const pa::Record rec = pa::record(index);
        a[Tag::tag_calibrate].look = pa::needs_measure(index) ? ui::Look::warning : ui::Look::raised;
        if (rec.has_k()) {
            _("Press. adv.").copyToRAM(pa_text);
            const size_t len = strlen(pa_text.data());
            snprintf(pa_text.data() + len, pa_text.size() - len, " %.4f", double(pa::k_from_e4(rec.k_e4))); // DESIGN-36 : la précision de l'écran du PA
            pa_choice = Choice::pa;
            a[Tag::tag_calibrate].label = ui::raw(pa_text.data());
        } else {
            const bool can_measure = atelier::can_run() && (loaded || atelier::mmu_active()) && !pa::is_running();
            pa_choice = can_measure ? Choice::calibrate : Choice::pa;
            // M-02 : un K mesuré avec une autre buse ou une autre matière ne sert pas
            a[Tag::tag_calibrate].label = pa::stale(index) ? ui::tr(N_("Remeasure PA")) : ui::tr(N_("Calibrate PA"));
        }

        // Le reste est déjà écrit en haut de la fiche (« ~119 g ») : le bouton garde « Utilisation » (retour du 24/11,
        // « Reste 119 g » le répétait), « à faire » quand la bobine passe sous son seuil d'alerte
        if (const auto report = spool_usage::report(index); report && report->low()) {
            a[Tag::tag_usage].look = ui::Look::warning;
            a[Tag::tag_usage].icon = &img::warning_16x16; // pas la couleur seule
        }
#endif

        main_label = main.label.chars;
        main_icon = main.icon;
        {
            StringViewUtf8Parameters<40> params;
            std::array<char, 40> action;
            _(main_label).copyToRAM(action);
            _("%s · after the print").formatted(params, action.data()).copyToRAM(locked_text);
        }

        // INDX : ni PA mesuré ni MMU (changement de bobine, utilisation, préchargement...) : chargement et déchargement
        const bool main_alone = !type || !(HAS_LOADCELL() && HAS_MMU2());
        if (main_alone) {
            // Seul dans la fiche (retour du 16/12, « il est petit ») : sur toute la largeur et la hauteur de deux rangées
            model.main_alone = true;
            zones[Tag::tag_main].move(spool_sheet::main_alone);
        }
        for (uint8_t i = 0; i < SpoolSheetModel::tag_count; ++i) {
            if (i != Tag::tag_main && i != Tag::tag_close && main_alone) {
                a[i].shown = false; // emplacement vide : seul le bouton principal (SPEC_G.md §3.3)
                zones[i].enable(false); // cachée seulement, elle garderait la molette et le toucher
                zones[i].Hide();
            }
        }
        enable_actions();

        // Il faut toujours un élément ciblé (sinon le cadre ignore les touchers) : « Fermer » à défaut
        zones[a[Tag::tag_main].enabled ? Tag::tag_main : Tag::tag_close].SetFocus();
    }

    /// Le filament de cette bobine est dans la buse
    bool SpoolSheet::in_nozzle() const {
#if HAS_MMU2()
        return filament_memory::loaded_slot() == index; // F43 : seulement s'il est sûr (« Décharger »)
#else
        return bool(FilamentType::for_tool(VirtualToolIndex::from_raw(index))); // INDX : chaque tête a son filament (matière connue : chargée), M701 T (atelier::run)
#endif
    }

    /// Les boutons éteints, et pourquoi : à l'ouverture, puis à chaque tour, car la fiche reste ouverte pendant une origine ou une
    /// étape du filament (audit du 22/12, n° 56)
    void SpoolSheet::enable_actions() {
        auto &a = model.actions;
        const bool mmu = atelier::mmu_active();
        const bool idle = atelier::can_run();
        const bool free_now = atelier::machine_free(); // MMU-1 : ni l'assistant de calibration, ni un G-code en cours
        // « Insérer » et « Changer » passent par l'assistant, qui décharge d'abord la buse (retour du 16/12)
        const bool mmu_ready = mmu && free_now;
        a[Tag::tag_main].enabled = main_choice == Choice::insert ? mmu_ready : free_now && spool_reachable(index);
        // Pendant une impression, le grand bouton dit lui-même quand il servira (sans attendre qu'on le touche)
        if (const ui::Text label = idle ? ui::tr(main_label) : ui::raw(locked_text.data()); !(label == a[Tag::tag_main].label)) {
            a[Tag::tag_main].label = label;
            a[Tag::tag_main].icon = idle ? main_icon : nullptr;
            a[Tag::tag_main].look = idle ? ui::Look::primary : ui::Look::well;
            mark(style::with_ring(model.main_alone ? spool_sheet::main_alone : spool_sheet::action(Tag::tag_main)));
        }
        a[Tag::tag_change].enabled = mmu_ready;
        // Le MMU ne peut ni précharger, ni éjecter, ni couper si un filament va jusqu'à la tête (comme le menu Prusa)
        const bool nozzle_used = atelier::filament_in_nozzle();
        for (const Tag t : { Tag::tag_preload, Tag::tag_eject, Tag::tag_cut }) {
            a[t].enabled = mmu_ready && !nozzle_used;
        }
        // UI-33 : changer la matière efface le PA, le débit et le saut de la bobine, et change sa matière en pleine pièce ;
        // ni pendant une opération : la fin d'un chargement réécrit l'ancienne matière (audit du 22/12, n° 22)
        a[Tag::tag_material].enabled = idle && !op_status::now().active;
        for (uint8_t i = 0; i < SpoolSheetModel::tag_count; ++i) {
            if (a[i].shown) {
                const bool in_mmu = i == Tag::tag_preload || i == Tag::tag_eject || i == Tag::tag_cut;
                zones[i].enable(a[i].enabled, !idle                                   ? ui::why::printing // un toucher dit pourquoi
                        : i == Tag::tag_material                                      ? ui::why::busy
                        : atelier::mmu_enabled() && !mmu                              ? ui::why::mmu
                        : (in_mmu || i == Tag::tag_change) && !atelier::mmu_enabled() ? ui::why::other
                        : in_mmu && nozzle_used                                       ? ui::why::in_nozzle
                                                                                      : ui::why::busy);
            }
        }
    }

    void SpoolSheet::fill_head() {
        const Slot slot = Slot::read(index);
        model.look = slot.look;
        model.loaded = slot.loaded;

        char name[24];
        atelier::spool_name(name, type);
        StringViewUtf8Parameters<32> params;
        // INDX (IF-05) : des têtes, pas des emplacements du MMU
        if (!type && !HAS_TOOLCHANGER()) {
            _("Slot %i").formatted(params, index + 1).copyToRAM(model.name); // « Emplacement 1 », et « Vide » dessous ; « Slot %d » : « Bobine 1 »
        } else {
            (HAS_TOOLCHANGER() ? _("Head %d · %s") : _("Slot %d · %s")).formatted(params, index + 1, name).copyToRAM(model.name);
        }

        // État, l'alerte de la pointe (F10, à faire ; détail dans Atelier › Infos du MMU), le reste (F13 ou étiquette
        // OpenPrintTag), puis « bientôt vide » ou la température de la matière
        std::array<char, 72> &status = model.status;
        // MMU-14 : rien d'enregistré ne dit si une bobine pas chargée est encore dans le MMU (éjectée, tirée à la main)
        const char *state = slot.loaded ? N_("In the nozzle") : (type ? N_("Not loaded") : N_("Empty"));
        _(state).copyToRAM(status);
#if HAS_MMU2()
        const bool tip_drift = index < tip::slots && tip::drifting(tip::stats(index));
#else
        constexpr bool tip_drift = false; // F10 : pointes des emplacements du MMU
#endif
        /// Ajoute sep, puis rend la place qui reste
        const auto after = [&status](const char *sep) {
            strlcat(status.data(), sep, status.size());
            return std::span<char>(status).subspan(strlen(status.data()));
        };
        bool low = false;
        if (tip_drift) { // une alerte prend la place des températures, celle de la pointe aussi celle du reste (33 caractères)
            _("tip drift").copyToRAM(after(" · "));
        } else if (type) {
#if HAS_MMU2()
            if (const auto usage = spool_usage::report(index)) {
                atelier::remaining_text(after(" · "), usage->remaining_g);
                low = usage->low();
            }
#endif
            if (low) {
                _("running low").copyToRAM(after(", "));
            } else {
                const FilamentTypeParameters p = type.parameters();
                const std::span<char> out = after(" · ");
                snprintf(out.data(), out.size(), "%d/%d\xC2\xB0", p.nozzle_temperature, p.heatbed_temperature);
            }
        }
        model.warning = tip_drift || low;
    }

    void SpoolSheet::draw() {
#if HAS_TOUCH()
        if (IsInvalid()) {
            drawn = 0; // recomposée à sa place : si elle est tirée, le voile se repeint au-dessus d'elle
        }
#endif
        model.focus = focus();
        ui::Sheet::draw();
    }

#if HAS_TOUCH()
    void SpoolSheet::follow_finger() {
        if (const auto at = touchscreen.held_point()) {
            const point_ui16_t from = touchscreen.held_start();
            if (contact == Contact::none) {
                const Rect16 close = spool_sheet::action(Tag::tag_close);
                contact = from.y < top ? Contact::veil : (grab_rect.Contain(from) && !style::with_ring(close).Contain(from) ? Contact::grab : Contact::other);
            }
            if (contact == Contact::grab) {
                const int16_t dy = int16_t(at->y - from.y);
                pulling = pulling || gesture::pull::grabs(int16_t(at->x - from.x), dy);
                if (pulling) {
                    offset = gesture::pull::offset(dy, max_pull);
                    springing = false;
                }
                gui_reset_loop_timer(); // le doigt est suivi à chaque tour de l'interface, pas toutes les 100 ms
            }
        } else if (contact != Contact::none) {
            // Doigt levé : au-dessus, ou la fiche tirée jusqu'au tiers, c'est « Fermer » ; sinon elle remonte
            const bool closing = contact == Contact::veil || (pulling && gesture::pull::closes(offset, band.Height()));
            springing = pulling && !closing;
            contact = Contact::none;
            pulling = false;
            if (closing) {
                close_dialog();
                return;
            }
        }

        if (drawn == offset && !springing) {
            return;
        }
        if (const uint32_t now = ticks_ms(); ticks_diff(now, painted_ms) >= int32_t(gesture::pull::frame_ms)) {
            painted_ms = now;
            if (springing) {
                offset = gesture::pull::spring(drawn);
            }
            paint(offset);
            if (springing && drawn == 0) {
                springing = false;
                restore();
                return;
            }
        }
        gui_reset_loop_timer();
    }

    void SpoolSheet::paint(int16_t to) {
        // style-debut: la fiche tirée au doigt, image par image (~60 ms pour la fiche entière) : rien que son bord. Le
        // voile couvre ce que la fiche découvre ; en remontant, le fond de la fiche recouvre le voile
        const int16_t was = top + drawn, now = top + to;
        if (now > was) {
            display::fill_rect(Rect16::fromLTRB(0, was, style::screen_w, now), style::veil);
        }
        display::draw_rounded_rect(Rect16(0, now, style::screen_w, style::radius), style::veil, style::surface, style::radius, MIC_TOP_LEFT | MIC_TOP_RIGHT);
        if (now < was) {
            display::fill_rect(Rect16::fromLTRB(0, now + style::radius, style::screen_w, was + style::radius), style::surface);
        }
        display::draw_rounded_rect(Rect16(222, now + 5, 36, 4), style::surface, style::handle, 2, MIC_ALL_CORNERS);
        // style-fin
        drawn = to;
        wiped = std::max<int16_t>(wiped, now + style::radius);
    }

    void SpoolSheet::restore() {
        // Revenue à sa place : ce que le bord a effacé, recomposé d'un flux
        mark(Rect16::fromLTRB(0, top, style::screen_w, wiped));
        wiped = top;
    }
#endif

    void SpoolSheet::windowEvent(window_t *sender, GUI_event_t event, void *param) {
#if HAS_TOUCH()
        if (pulling && GUI_event_is_touch_event(event)) {
            return; // le geste qui lâche la fiche ne touche rien dedans : le lever décide (follow_finger)
        }
#endif
        switch (event) {
        case GUI_event_t::LOOP:
            if (in_nozzle() != loaded || FilamentType::for_tool(VirtualToolIndex::from_raw(index)) != type) {
                close_dialog(); // chargée, déchargée ou d'une autre matière depuis : la fiche et son bouton ne disent plus vrai
                return;
            }
            enable_actions();
#if HAS_TOUCH()
            follow_finger();
#endif
            break;

        case GUI_event_t::CHILD_CLICK:
            switch (static_cast<Tag>(reinterpret_cast<uintptr_t>(param))) {
            case Tag::tag_main:
                choice = main_choice;
                break;
            case Tag::tag_calibrate:
                choice = pa_choice;
                break;
            case Tag::tag_change:
                choice = Choice::change;
                break;
            case Tag::tag_material:
                choice = Choice::material;
                break;
            case Tag::tag_usage:
                choice = Choice::usage;
                break;
            case Tag::tag_preload:
                choice = Choice::preload;
                break;
            case Tag::tag_eject:
                choice = Choice::eject;
                break;
            case Tag::tag_cut:
                choice = Choice::cut;
                break;
            case Tag::tag_close:
            case Tag::tag_count:
                break;
            }
            close_dialog();
            return;

        default:
            break;
        }
        ui::Sheet::windowEvent(sender, event, param); // appui long, balayage, toucher au-dessus : fermer
    }

    /// Sous la fiche ouverte sur un écran non migré (l'accueil) : son fond illustré dans les coins arrondis
    void illustrated(ui::Canvas &c, const void *) {
        c.background(ui::Ground::illustration);
    }

} // namespace

bool spool_reachable(uint8_t index) {
    // Sans MMU actif, seul le premier emplacement existe : chargement et déchargement de Prusa sans MMU
    // BOB-6 : MMU activé mais pas prêt (mise à jour USB du MMU, démarrage) : le chemin sans MMU échouerait
    return atelier::mmu_active() || (!atelier::mmu_enabled() && (HAS_TOOLCHANGER() || index == 0) && VirtualToolIndex::from_raw(index).is_enabled());
}

void open_sheet(uint8_t index, ui::Paint under, const void *under_model) {
    Choice choice;
    {
        // L'appui long de l'accueil (« Déplacer Z ») fermerait l'accueil au lieu de la fiche : il ferme la fiche
        const auto old_long_press = gui::knob::GetLongPressScreenAction();
        gui::knob::RegisterLongPressScreenAction([] { Screens::Access()->close_dialog(); });
        SpoolSheet sheet(index, under ? under : illustrated, under_model);
        loop_until_closed_or_fsm(); // I-01 : fermée si une machine à états de Prusa passe au-dessus
        gui::knob::RegisterLongPressScreenAction(old_long_press);
        choice = sheet.choice;
    } // la fiche disparaît avant l'action

    std::optional<Op> op;
    switch (choice) {
    case Choice::none:
        break;
    case Choice::load:
        op = Op::load;
        break;
    case Choice::unload:
        op = Op::unload;
        break;
    case Choice::preload:
        op = Op::preload;
        break;
    case Choice::eject:
        op = Op::eject;
        break;
    case Choice::cut:
        op = Op::cut;
        break;
#if HAS_LOADCELL() && HAS_MMU2()
    case Choice::insert:
        open_change_spool(index, SpoolChange::insert);
        break;
    case Choice::change:
        open_change_spool(index, SpoolChange::change);
        break;
    case Choice::material:
        open_change_spool(index, SpoolChange::material);
        break;
    case Choice::usage:
        open_spool_usage(index);
        break;
    case Choice::pa:
        open_pa(index);
        break;
    case Choice::calibrate:
        open_pa(index, true); // l'écran du PA propose la mesure, puis montre ses étapes et « Annuler »
        break;
#else
    default: // INDX : boutons masqués (pas de MMU)
        break;
#endif
    }
    // Après un écran ouvert : rien n'est repeint dessous, il se dessine à sa place. Avant l'opération : un message de
    // Prusa (imprimante occupée) se pose sur l'écran repeint, et le chargement s'ouvre depuis la bobine. Un écran migré
    // (l'étagère) recompose lui-même la place de la fiche : frost::close() n'y fait rien
    frost::close();
    if (op) {
        atelier::run(*op, index);
    }
}

} // namespace od3d
