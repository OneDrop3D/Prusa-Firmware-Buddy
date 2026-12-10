/// @file
#include "screen_stylo_od3d.hpp"

#include <common/marlin_vars.hpp>
#include <algorithm>
#include <gui.hpp>
#include <i18n.h>
#include <marlin_client.hpp>
#include <ScreenHandler.hpp>
#include <window_msgbox.hpp>

namespace od3d {

namespace {

    using stylo::Demande;
    using stylo::Etape;

    // Texte sur 4 lignes ; dessous, la croix X/Y (Y+ au-dessus de Y−), Z et le pas ; en bas, les boutons
    constexpr Rect16 info_rect { style::margin, style::top + 6, style::screen_w - 2 * style::margin, 4 * height(Font::normal) };
    constexpr Rect16 touche(int colonne, int ligne) {
        return Rect16(int16_t(8 + 68 * colonne), int16_t(ligne == 0 ? 136 : 182), 60, 36);
    }
    constexpr Rect16 arret_body { 8, 228, 140, 44 };
    constexpr Rect16 second_body { 164, 228, 148, 44 };
    constexpr Rect16 principal_body { 328, 228, 144, 44 };
    static_assert(info_rect.Bottom() < style::with_ring(touche(0, 0)).Top());
    static_assert(style::with_ring(touche(0, 0)).Bottom() < style::with_ring(touche(0, 1)).Top());
    static_assert(style::with_ring(touche(0, 1)).Bottom() < style::with_ring(arret_body).Top());
    static_assert(style::inside(style::content, style::with_ring(principal_body)) && style::inside(style::content, style::with_ring(touche(6, 0))));

    enum Tag : uint8_t {
        tag_principal,
        tag_second,
        tag_arret,
        tag_x_moins,
        tag_x_plus,
        tag_y_moins,
        tag_y_plus,
        tag_z_moins,
        tag_z_plus,
        tag_pas,
    };

    constexpr int16_t pas_centiemes[] = { 500, 100, 10 };
    constexpr const char *pas_textes[] = { "5 mm", "1 mm", "0.1 mm" };
    uint8_t pas_index = 1; ///< 1 mm, gardé d'une ouverture à l'autre

    void setup_text(window_text_t &text) {
        text.set_font(Font::normal);
        text.SetAlignment(Align_t::LeftTop());
        text.SetTextColor(style::text_strong);
        text.SetBackColor(style::screen);
        text.SetPadding({ 0, 0, 0, 0 });
    }

    /// Ce que montre une étape : texte (msgid), boutons (msgid, nullptr : caché), pas
    struct Contenu {
        const char *texte;
        const char *principal;
        const char *second = nullptr;
        bool pas_xy = false;
        bool pas_z = false;
        bool arret = true;
    };

    Contenu contenu(const stylo::Vue &v) {
        switch (v.etape) {
        case Etape::aucune:
            break;
        case Etape::retirer:
            return { N_("Remove the pen.\nThe printer is about to home."), N_("Pen removed") };
        case Etape::refroidir:
            return { N_("Cooling down.\nNozzle: %d °C (needs %d).\nBed: %d °C (needs %d)."), nullptr };
        case Etape::vider:
            return { N_("Clear the bed.\nNo base, no sheet."), N_("Bed clear") };
        case Etape::mesure:
            return { N_("Homing and measuring the bed..."), nullptr };
        case Etape::base:
            return { N_("Put the base and the sheet.\nBase on the two rear pins.\nA5 sheet against the top bar."), N_("Done") };
        case Etape::monter: {
            constexpr const char *texte = N_("Pen %d of %d: %s\nTip 15 to 25 mm below the nozzle.\nTighten the screw.");
            if (v.blanc) {
                return { texte, N_("Continue") }; // essai à blanc : rien à monter
            }
            return { texte, N_("Pen in place"), N_("Test without pen") };
        }
        case Etape::calage_xy:
            return { N_("Bring the tip to the centre of the disc."), N_("Confirm"), nullptr, true, true };
        case Etape::garder_xy:
            return { N_("Keep the X/Y setting?\nYes if the pen is the same model."), N_("Keep"), N_("Redo") };
        case Etape::calage_z:
            return { N_("Lower the tip to the plate.\nStop as soon as it touches."), N_("It touches"), nullptr, false, true };
        case Etape::retirer_n:
            return { N_("Remove pen %d.\nPut its cap back on."), N_("Done") };
        case Etape::fin:
            return { N_("Drawing finished.\nRemove the pen.\nPut its cap back on."), N_("Pen removed"), nullptr, false, false, false };
        case Etape::monte:
            return { N_("A pen may still be mounted.\nRemove it before doing anything else."), N_("Pen removed"), nullptr, false, false, false };
        case Etape::refus_haut:
            return { N_("The drawing is %d mm too high. The pen cannot reach it."), N_("Ok") };
        case Etape::refus_atteinte:
            return { N_("The drawing is %d mm out of the pen's reach."), N_("Ok") };
        case Etape::refus_rond:
            return { N_("The disc is not where expected. Check the base, then try again."), N_("Ok") };
        case Etape::refus_court:
            return { N_("The pen does not stick out enough. Pull it out 10 mm, then try again."), N_("Ok") };
        case Etape::refus_degagement:
            return { N_("The pen sticks out %d mm. This drawing needs %d. Pull the pen out."), N_("Ok") };
        case Etape::refus_long:
            return { N_("The pen sticks out too far. Push it back up."), N_("Ok") };
        }
        return { "", nullptr };
    }

    bool meme(const stylo::Vue &a, const stylo::Vue &b) {
        return a.etape == b.etape && a.stylo == b.stylo && a.stylos == b.stylos && a.blanc == b.blanc
            && std::equal(std::begin(a.valeurs), std::end(a.valeurs), std::begin(b.valeurs));
    }

    void montrer(Button &b, bool visible) {
        visible ? b.Show() : b.Hide();
    }

} // namespace

ScreenStylo::ScreenStylo()
    : Screen(false)
    , header(this, _("Pen mode"), false)
    , info(this, info_rect, is_multiline::yes)
    , x_moins(this, touche(0, 1), tag_x_moins, Button::Look::secondary, string_view_utf8::MakeCPUFLASH("X-"), nullptr, style::screen)
    , y_plus(this, touche(1, 0), tag_y_plus, Button::Look::secondary, string_view_utf8::MakeCPUFLASH("Y+"), nullptr, style::screen)
    , y_moins(this, touche(1, 1), tag_y_moins, Button::Look::secondary, string_view_utf8::MakeCPUFLASH("Y-"), nullptr, style::screen)
    , x_plus(this, touche(2, 1), tag_x_plus, Button::Look::secondary, string_view_utf8::MakeCPUFLASH("X+"), nullptr, style::screen)
    , z_plus(this, touche(4, 0), tag_z_plus, Button::Look::secondary, string_view_utf8::MakeCPUFLASH("Z+"), nullptr, style::screen)
    , z_moins(this, touche(4, 1), tag_z_moins, Button::Look::secondary, string_view_utf8::MakeCPUFLASH("Z-"), nullptr, style::screen)
    , pas(this, touche(6, 0), tag_pas, Button::Look::outline, string_view_utf8::MakeCPUFLASH(pas_textes[pas_index]), nullptr, style::screen)
    , arret(this, arret_body, tag_arret, Button::Look::outline, _("Stop print"), nullptr, style::screen)
    , second(this, second_body, tag_second, Button::Look::secondary, string_view_utf8::MakeNULLSTR(), nullptr, style::screen)
    , principal(this, principal_body, tag_principal, Button::Look::primary, string_view_utf8::MakeNULLSTR(), nullptr, style::screen) {
    ClrMenuTimeoutClose(); // l'écran attend l'utilisateur aussi longtemps qu'il faut
    setup_text(info);
    update();
}

void ScreenStylo::update() {
    const stylo::Vue v = stylo::vue();
    if (!premiere && meme(v, montree)) {
        return;
    }
    const bool nouvelle = premiere || v.etape != montree.etape || v.blanc != montree.blanc;
    premiere = false;
    montree = v;
    const Contenu c = contenu(v);

    // Texte traduit avec les nombres de l'étape (formatted() les lit dans l'ordre des % du texte traduit)
    StringViewUtf8Parameters<48> params;
    const string_view_utf8 t = *c.texte ? _(c.texte) : string_view_utf8::MakeNULLSTR(); // gettext("") : l'en-tête du .mo
    const int16_t *n = v.valeurs;
    switch (v.etape) {
    case Etape::refroidir:
        t.formatted(params, int(n[0]), int(n[1]), int(n[2]), int(n[3])).copyToRAM(texte.data(), texte.size());
        break;
    case Etape::monter:
        t.formatted(params, int(v.stylo), int(v.stylos), stylo::nom()).copyToRAM(texte.data(), texte.size());
        break;
    case Etape::retirer_n:
        t.formatted(params, int(v.stylo) - 1).copyToRAM(texte.data(), texte.size());
        break;
    case Etape::refus_haut:
    case Etape::refus_atteinte:
    case Etape::refus_degagement:
        t.formatted(params, int(n[0]), int(n[1])).copyToRAM(texte.data(), texte.size());
        break;
    default:
        t.copyToRAM(texte.data(), texte.size());
        break;
    }
    info.SetText(string_view_utf8::MakeRAM(texte.data()));

    if (!nouvelle) {
        return; // seules les valeurs ont changé (températures)
    }
    for (Button *b : { &x_moins, &x_plus, &y_moins, &y_plus }) {
        montrer(*b, c.pas_xy);
    }
    for (Button *b : { &z_moins, &z_plus, &pas }) {
        montrer(*b, c.pas_xy || c.pas_z);
    }
    montrer(arret, c.arret);
    montrer(second, c.second);
    if (c.second) {
        second.set(Button::Look::secondary, _(c.second));
    }
    montrer(principal, c.principal);
    if (c.principal) {
        principal.set(Button::Look::primary, _(c.principal));
        principal.SetFocus();
    }
}

void ScreenStylo::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::LOOP:
        update();
        break;

    case GUI_event_t::HELD_RELEASED:
        return; // pas de retour : le guide décide quand l'écran se ferme

    case GUI_event_t::CHILD_CLICK: {
        const auto tag = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(param));
        const int16_t p = pas_centiemes[pas_index];
        switch (tag) {
        case tag_principal:
            stylo::demander(Demande::valider);
            break;
        case tag_second:
            stylo::demander(Demande::second);
            break;
        case tag_arret:
            if (MsgBoxWarning(_("Are you sure to stop this printing?"), Responses_YesNo, 1) == Response::Yes) {
                marlin_client::print_abort();
            }
            break;
        case tag_x_moins:
        case tag_x_plus:
            stylo::demander(Demande::pas_x, tag == tag_x_plus ? p : int16_t(-p));
            break;
        case tag_y_moins:
        case tag_y_plus:
            stylo::demander(Demande::pas_y, tag == tag_y_plus ? p : int16_t(-p));
            break;
        case tag_z_moins:
        case tag_z_plus:
            stylo::demander(Demande::pas_z, tag == tag_z_plus ? p : int16_t(-p));
            break;
        case tag_pas:
            pas_index = (pas_index + 1) % std::size(pas_centiemes);
            pas.set(Button::Look::outline, string_view_utf8::MakeCPUFLASH(pas_textes[pas_index]));
            break;
        }
        return;
    }

    default:
        break;
    }
    Screen::windowEvent(sender, event, param);
}

} // namespace od3d

namespace od3d::stylo_gui {

void step() {
    if (gui_get_nesting() != 1) {
        return; // sous une boîte de message : plus tard
    }
    Screens &screens = *Screens::Access();
    const bool ouvert = screens.IsScreenOpened<ScreenStylo>();
    if (screens.is_change_pending()) {
        return;
    }
    if (stylo::vue().etape == stylo::Etape::aucune) {
        if (ouvert) {
            screens.close_screen();
        }
        return;
    }
    if (ouvert) {
        return;
    }
    // Un écran de Prusa (aperçu, chargement...) passe d'abord ; l'impression et le « Patientez » de l'origine restent dessous
    const auto top = marlin_vars().peek_fsm_states([](const fsm::States &states) { return states.get_top(); });
    if (top && top->fsm_type != ClientFSM::Printing && top->fsm_type != ClientFSM::Wait) {
        return;
    }
    open_screen<ScreenStylo>();
}

} // namespace od3d::stylo_gui
