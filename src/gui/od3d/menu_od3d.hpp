/// @file
/// OneDrop3D (F1, interface G) : tous les menus Prusa dans le style G (SPEC_G.md §1.3, §1.4, §1.7).
/// screen_menu.hpp s'en sert pour chaque ScreenMenu : l'arbre des réglages garde ses éléments MI_* (et leur
/// logique), seuls l'en-tête, le dessin de la liste et la barre d'onglets changent.
#pragma once

#include "layout_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <climits>
#include <utility>
#include <i_window_menu.hpp>
#include <i_window_menu_container.hpp>
#include <type_traits>
#include <window_frame.hpp>
#include <window_menu.hpp>
#include <window_menu_virtual.hpp>

namespace od3d {

/// Titre de section d'une liste G (« Plateau », « Au départ »…, demande du 08/12 au soir) : ni la molette ni le doigt
/// ne s'y arrêtent (MenuWithSections) ; il est dessiné sur le fond de l'écran et sépare deux cartes de lignes.
/// Une note (MI_NOTE) : une phrase d'aide ou un avertissement sur une ou deux lignes (« \n »), pas sélectionnable non plus.
/// Marqués par le schéma de couleurs « titre » de Prusa (son MI_STATS_GROUP est dessiné et sauté de la même façon).
class MI_SECTION_BASE : public IWindowMenuItem {
public:
    enum class Kind : uint8_t {
        title,
        note,
        warning,
    };
    MI_SECTION_BASE(const string_view_utf8 &label, Kind kind = Kind::title);
    MI_SECTION_BASE(const char *msgid, Kind kind = Kind::title);

    static bool is_section(const IWindowMenuItem &item);
};

/// Usage : MI_SECTION<N_("Bed")> dans la liste BasicScreenMenu<…>, avant les lignes qu'il regroupe
template <auto label_>
class MI_SECTION final : public MI_SECTION_BASE {
public:
    MI_SECTION()
        : MI_SECTION_BASE(static_cast<const char *>(label_)) {}
};

template <auto label_, MI_SECTION_BASE::Kind kind_ = MI_SECTION_BASE::Kind::note>
class MI_NOTE final : public MI_SECTION_BASE {
public:
    MI_NOTE()
        : MI_SECTION_BASE(static_cast<const char *>(label_), kind_) {}
};

/// La liste des menus de Prusa (ScreenMenu), avec nos titres de section : ils ne prennent jamais le focus.
/// Une liste qui tient sur l'écran a des lignes plus hautes, pour ne pas laisser de grand vide dessous (même règle
/// pour toutes les listes : row_pitch).
class MenuWithSections final : public WindowMenu {
public:
    using WindowMenu::WindowMenu;

    /// Remplace WindowMenu::BindContainer (ScreenMenu l'appelle sur ce type) : hauteur des lignes, puis focus sur la
    /// première ligne qui n'est pas un titre
    void BindContainer(IWinMenuContainer &cont);

    /// Ni un titre ni une ligne inactive (UI-49 : la molette saute ce qui est éteint, comme une cible de page)
    bool is_item_focusable(int index) const override;
};

/// Liste G (layout::list) : 5 lignes de style::h_row sous l'en-tête, puis le haut de la 6e jusqu'à la ligne des onglets ; le
/// curseur de défilement dans les 6 px de droite. Une liste qui tient entière au pas de 38 px ou plus ne défile pas et
/// remplit sa hauteur (layout::row_pitch). Le menu Prusa compte 5 lignes (229 / 42) : le focus qui arrive sur la ligne
/// coupée fait défiler d'une ligne.
inline constexpr Rect16 list_rect = layout::list;

/// En-tête G d'un menu Prusa : leur titre en capitales prend la casse de la maquette, coupé à la place disponible.
/// Un seul retour (règle du retour, PLAN_2026-12-10_interface.md §3.9) : la flèche de l'en-tête, le balayage et l'appui
/// long font la même chose ; la ligne « Retour » de Prusa est cachée (ScreenMenu, screen_menu.hpp ; dialogue de choix,
/// dialog_menu_virtual.cpp). Dans un dialogue (liste de choix), la flèche ferme le dialogue (menu_back). has_back : false
/// au 1er démarrage seulement (langue, configuration de l'imprimante).
class MenuHeader {
public:
    MenuHeader(window_t *parent, const string_view_utf8 &title, bool has_back = true, bool compact = false);

    void SetText(const string_view_utf8 &title);
    void show_back(bool show);
    bool back_shown() const {
        return back;
    }
    void SetIcon(const img::Resource *) {} ///< pas d'icône dans l'en-tête G
    void set_show_bed_info(bool) {} ///< écrans FSM de Prusa : l'en-tête G a déjà les températures

private:
    std::array<char, 64> title_text {};
    Header header;
    bool back;
};

/// Dessine le menu qu'elle contient en liste G (gabarit « liste », T102), à la place du dessin Prusa : le moteur par
/// bandes pour toute la liste (ui::list : sections, notes, lignes, curseur), ou pour les seules lignes changées, en
/// tranches de haut en bas, chaque ligne suivie de sa valeur peinte à droite par l'élément de Prusa (T135). Sous les lignes entières, la place qui reste
/// (moins d'une ligne) montre le haut de la ligne suivante, coupé net ; rien au bout de la liste. La toucher fait
/// défiler d'une ligne et la cible, sans l'activer : on ne lance pas ce qu'on ne voit qu'à moitié, près des onglets.
class MenuListBase : public window_frame_t {
public:
    /// DESIGN-30 : index (dans le menu) du choix en place d'un dialogue de choix, d'aspect selected ; négatif : aucun
    static constexpr int no_choice = INT_MIN; ///< une liste ordinaire
    int selected = no_choice;

    /// La ligne que le doigt éclaire s'éteint, avant qu'une feuille ne couvre la liste (ui::Uncovered)
    static void release();
    /// w, qui a la molette, est la liste du dessus
    static bool owns(const window_t *w);
    /// Une de ses lignes est ciblée ; ouverte ou défilée au doigt : aucune, le 1er cran en cible une
    static bool aims();
    /// La liste du dessus telle qu'elle est à l'écran, sous une feuille tirée au doigt (les valeurs peintes par Prusa, non)
    static void paint_top(ui::Canvas &c);

protected:
    MenuListBase(window_t *parent, Rect16 rect);
    ~MenuListBase();

    void attach(IWindowMenu &menu);

    void draw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    void moved(Rect16 r); ///< un interrupteur glisse dans r : sa valeur est à redessiner
    void press(int slot); ///< la ligne sous le doigt s'éclaire (-1 : aucune)

    IWindowMenu *list = nullptr;
    uint8_t drawn_rows = 0;
    int8_t pressed = -1; ///< ligne éclairée sous le doigt
    static constexpr int max_rows = 16; ///< lignes entières, au plus
    std::array<int16_t, max_rows> drawn_w {}; ///< la largeur de leurs valeurs au dernier dessin (text_w)
    int8_t finger_slot = -1; ///< ligne sous le doigt au LOOP d'avant
    bool knob_hidden; ///< le repère de la molette au LOOP d'avant (knob_marker_od3d.hpp)
    bool icons = false; ///< la place des icônes est réservée
    bool partial_ = false; ///< liste virtuelle : des lignes hors de l'écran sont inconnues
    int icons_of = -1; ///< pour une liste de tant de lignes
    static inline MenuListBase *top_list = nullptr;
    MenuListBase *below; ///< la liste d'avant, sous elle (un choix ouvert depuis une liste)
};

/// Remplace WindowExtendedMenu<Menu> : même membre « menu », la molette passe à l'en-tête et aux onglets aux bouts de la liste.
template <class Menu>
class MenuList : public MenuListBase {
public:
    template <typename... Args>
    MenuList(window_t *parent, Rect16 rect, Args &&...args)
        : MenuListBase(parent, rect)
        , menu(this, rect, std::forward<Args>(args)...) {
        if constexpr (std::is_base_of_v<WindowMenuVirtualBase, Menu>) {
            menu.set_peek_item(); // la liste virtuelle prépare la demi-ligne
        }
        attach(menu);
    }

    Menu menu;
};

/// Onglet de la section ouverte (SPEC_G.md §1.4) : Réglages si l'écran des réglages est dans la pile, etc.
TabBar::Tab section_tab();

/// Largeur de la valeur text d'un élément WI_LAMBDA_LABEL_t à nous (police des valeurs, marges de Prusa), à poser dans son
/// extension_width : Prusa lui en réserve 22 caractères, qui coupaient la 2e ligne d'explication (audit du 22/12, n° 52)
inline uint16_t value_width(const char *text) {
    return uint16_t(string_view_utf8::MakeRAM(text).computeNumUtf8Chars() * width(GuiDefaults::FontMenuSpecial)
        + GuiDefaults::MenuPaddingItems.left + GuiDefaults::MenuPaddingItems.right);
}

/// Allume ou éteint une ligne ; éteinte, un toucher dit why (ui::why). À la construction de la liste et à chacun de ses LOOP
void enable_or_say(IWindowMenuItem &item, bool enabled, const char *why);

/// Une ligne qui dépend d'un interrupteur placé plus haut dans la même liste, encore coupé
inline constexpr const char *turn_on_above = N_("Turn on the\nsetting above");

/// UI-32 : une ligne d'un élément de Prusa éteinte pendant une impression (Prusa n'ouvre pas ces menus pendant une
/// impression : ses éléments n'ont pas de garde). À la construction de la liste et à chacun de ses LOOP
void lock_while_printing(IWindowMenuItem &item);

} // namespace od3d
