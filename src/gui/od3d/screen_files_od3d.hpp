/// @file
/// OneDrop3D (F1, interface G) : « Fichiers » (grille 2 × 2 des G-codes de la clé avec leur aperçu, SPEC_G.md §3.9)
/// et « Avant l'impression » (aperçu, bobines du fichier, « Imprimer », §3.10). « Imprimer » passe par le départ
/// d'impression de Prusa (marlin_client::print_start) : ses vérifications et l'association des outils restent.
#pragma once

#include "page_files_od3d.hpp"
#include "page_preview_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "print_info_od3d.hpp"
#include "folder_page_od3d.hpp"
#include "thumb_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <buddy/filename_defs.hpp>
#include <lazyfilelist.hpp>
#include <optional>
#include <span>
#include <utility>

class AnyGcodeFormatReader;

namespace od3d {

/// Ouvre « Avant l'impression » pour un G-code (chemin canonique, comme celui de la liste des fichiers). name : son nom
/// affiché (nom long) et sa date s'ils sont connus : l'écran ne relit pas alors le dossier sur la clé pour les retrouver
void open_preview(const char *path, const char *name = nullptr, FileStamp stamp = {});

/// Ouvre un G-code de la clé, lu par blocs de 4 Ko : newlib lirait la clé secteur par secteur (une commande USB par
/// 512 octets, ~60 pour une vignette)
bool open_gcode(AnyGcodeFormatReader &gcode, const char *path);

/// Métadonnées d'un G-code (temps, filament, matières) : celles gardées en mémoire externe avec son image, sinon lues sur la
/// clé ; vide s'il ne s'ouvre pas
print_info::FileInfo read_file_info(const char *path, FileStamp stamp);

/// Celles gardées en mémoire externe, sans lire la clé
std::optional<print_info::FileInfo> cached_file_info(const char *path, FileStamp stamp);

/// UI-50 : rend au tas la fenêtre du dossier de la grille (~5 Ko). L'écran Impression l'appelle à sa construction : la pile
/// des écrans est vidée d'un coup au départ d'une impression, sans destructeur de la grille
void release_file_caches();

/// Une impression lit la clé, ou un transfert réseau l'écrit : l'interface ne l'ouvre pas (ni vignette, ni métadonnées,
/// ni dossier de l'accueil)
bool print_uses_usb();

class ScreenFiles;

/// Cible d'une carte de la grille (page_files_od3d.hpp) : le bas de la carte (nom, durée, bobines), touchée sur toute
/// la carte. Son focus ne repeint pas la vignette (FileThumb, une autre fenêtre). Elle garde l'entrée qu'elle montre ;
/// la molette y avance d'un fichier.
class FileTile final : public ui::Zone {
public:
    using Kind = FileGridModel::Card::Kind;

    FileTile(ScreenFiles &screen, uint8_t index);

    /// Affiche l'entrée index_in_view de la liste, avec l'image et les métadonnées préparées d'avance (thumb_prep)
    void set(Kind kind, uint8_t index_in_view);

    Kind kind = Kind::none;
    uint8_t view_index = 0; ///< place dans la page de la liste (FolderPage)
    const uint8_t index; ///< place dans la grille (= tag)

protected:
    Rect16 get_rect_for_touch() const override; ///< toute la carte, vignette comprise
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override; ///< la molette : un fichier par cran

private:
    ScreenFiles &screen;
};

/// Grille 2 × 2 des fichiers (page_files_od3d.hpp). La molette avance d'un fichier et la grille d'une rangée ; le doigt
/// tire la grille rangée par rangée, un lancer continue de quelques rangées, un balayage rapide tourne la page. Les noms
/// et leurs images arrivent ensemble, de la mémoire externe (Thumb) ; une image pas encore préparée vient ensuite, avec sa
/// carte entière. Retour (flèche, balayage, appui long) : le dossier parent, l'écran ne se ferme qu'à la racine de la clé.
class ScreenFiles final : public ui::PageScreen {
public:
    ScreenFiles();
    ~ScreenFiles();

    void InitState(screen_init_variant var) override;

    /// Chemin de l'entrée d'une carte (dossier courant + nom canonique) ; false si trop long
    bool entry_path(const FileTile &tile, std::span<char> out) const;
    bool path_at(uint8_t index_in_view, std::span<char> out) const; ///< même chose pour une entrée de la fenêtre du dossier
    const char *display_name(const FileTile &tile) const;

    /// La carte de la page : durée, bobines de l'entrée de tile (métadonnées info) ; son nom : name_cards()
    void show(const FileTile &tile, const print_info::FileInfo &info);

    /// Action d'une carte : ouvre le fichier ou le dossier
    void open(const FileTile &tile);

    /// Un cran de molette sur une carte ; false au bout de la liste (la molette passe à l'en-tête ou aux onglets)
    bool knob(const FileTile &tile, int step);

    /// L'image et les métadonnées de la carte, puis show()
    void show_file(const FileTile &tile);

    int item_count() const; ///< entrées affichables, « .. » compris dans un sous-dossier
    int first_item() const { return first; }

    static constexpr uint8_t cols = FileGridModel::cols, rows = FileGridModel::rows, tiles_count = FileGridModel::places;

    /// Retour (bouton, balayage, appui long) : le dossier parent comme « .. », l'écran ne se ferme qu'à la racine de la clé
    static void back();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void draw() override; ///< PageScreen::draw(), puis la metric « step » d'un cran de molette

private:
    /// Relit le dossier, puis fill() ; reuse (retour d'« Avant l'impression ») : la fenêtre gardée, sans relire la clé, si
    /// la clé et ce que le réseau y a changé sont les mêmes
    void load(bool reuse = false);
    void fill(); ///< cartes à partir de first (la liste ne se relit pas en entier)
    void name_cards(); ///< les noms des cartes : la pièce et sa couche ; deux fichiers de même nom à l'écran : le nom entier
    void scroll_to(int new_first); ///< la carte ciblée garde sa place dans la grille
    /// NAV-8 : en descendant dans un dossier, la place quittée (la rangée du haut, la carte ciblée), rendue en remontant
    struct Place {
        int first = 0;
        uint8_t tile = 0;
    };
    void change_dir(Place at); ///< nouveau dossier, à la place at
    /// En descendant : première page, première carte (pas d'argument par défaut « = {} » : GCC refuse les valeurs d'office de
    /// Place tant que la classe qui la contient n'est pas complète)
    void change_dir() { change_dir(Place {}); }
    void cards_changed(); ///< les cartes d'un autre dossier viennent d'être posées : un second appui ne les ouvre pas
    bool in_subfolder() const;

    int cards_of(int entries) const;
    bool page_at(int new_first); ///< la page qui commence à new_first ; false : le dossier se lit, la page montrée reste
    bool show_aim(); ///< la place voulue (aim) si le dossier est lu ; sinon la page dit ce qu'elle attend
    bool follow_folder(); ///< LOOP : le dossier que la tâche de fond lit ; true : la page n'est pas encore celle voulue
    int aimed() const { return aim.first >= 0 && model.wait == FileGridModel::Wait::none ? aim.first : first; } ///< où en est le geste
    void update_title();
    FileStamp stamp_at(uint8_t index_in_view) const;

    void follow_finger(); ///< LOOP : la grille suit le doigt posé sur elle
    void end_drag(); ///< doigt levé après un glissement : inertie

    void want_images(); ///< à préparer : la carte ciblée, la page, puis la page suivante
    void refresh_images(); ///< LOOP : les cartes dont l'image vient d'être préparée

    /// Au repos : le dossier relu si le réseau y a envoyé ou effacé un fichier (true), sinon les blocs du tas qui manquent
    /// pris s'il y a la place (une grille ouverte pendant un envoi n'en avait pas)
    bool idle_upkeep();

    Header header;
    Thumb thumbs[tiles_count];
    FileTile tiles[tiles_count];
    TabBar tabs;
    FileGridModel model;
    FolderPage folder; ///< les entrées montrées, et d'où elles viennent
    Place aim { -1, 0 }; ///< first : place voulue pendant que le dossier se lit (-1 : aucune) ; tile : carte ciblée ensuite
    uint32_t list_seen = 0; ///< file_list::version() montrée
    bool loaded = false;
    bool images_wanted = false; ///< want_images() faite pour cette page et cette carte
    bool ready_logged = false; ///< metric « ready » envoyée pour cette page
    uint32_t step_ms = 0; ///< cran de molette pas encore à l'écran (metric « step »), 0 sans
    uint32_t last_input_ms = 0; ///< dernière molette, clic ou toucher
    uint32_t changed_ms = 0; ///< dernières cartes d'un autre dossier posées
    uint32_t shown_ms = 0; ///< page affichée (metric « ready »)

    // Doigt posé sur la grille
    bool touching = false;
    bool dragging = false; ///< la grille a suivi le doigt : son lever n'est ni un toucher ni un balayage
    int drag_first = 0; ///< first au moment où le doigt s'est posé
    int16_t last_y = 0;
    uint32_t last_touch_ms = 0;
    int32_t velocity = 0; ///< px/s, moyenne glissante
    int8_t fling = 0; ///< rangées d'inertie restantes (signe : sens du défilement)
    uint32_t fling_ms = 0;

    static ScreenFiles *instance; ///< pour back()

    // Gardés quand l'écran est recréé (retour d'« Avant l'impression ») ; remis à zéro à chaque ouverture
    static std::array<char, filename_defs::path_buffer_size> dir;
    static int first; ///< rang de la carte en haut à gauche (début de rangée)
    static std::array<Place, 4> parents; ///< NAV-8 : la place dans chaque dossier parent ; plus bas, le haut du dossier
    static uint8_t depth; ///< dossiers sous la racine de la clé
    static std::array<char, 40> folder_name; ///< nom du sous-dossier ouvert, pour le titre
    static std::array<decltype(folder_name), 4> parent_names; ///< ceux des dossiers au-dessus : pas relus sur la clé en remontant
};

/// « Avant l'impression » (page_preview_od3d.hpp) : à gauche la vignette, le nom, la durée, « grammes · mètres », une
/// ligne par emplacement utilisé et les alertes ; à droite les options de cette impression ; en bas « Imprimer »,
/// la mesure du plateau et « Associer les couleurs ». Une cible (ui::Zone) par option et par bouton, dans l'ordre de la molette
class ScreenPreview final : public ui::PageScreen {
public:
    ScreenPreview();
    ~ScreenPreview();

    static std::array<char, filename_defs::path_buffer_size> path; ///< fichier montré (posé par open_preview)

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    ScreenPreview(std::index_sequence<I...>);

    void load_info(); ///< les métadonnées du fichier, et tout ce que la page en montre
    void fill_slots(); ///< une ligne par emplacement utilisé
    void fill_pens(); ///< fichier stylo (T129) : une ligne par stylo, lus dans l'en-tête du fichier
    bool short_of(uint8_t tool) const; ///< la bobine de l'outil et ses relais n'ont pas assez de filament (F13 ; restes connus)
    void fill_alerts(); ///< les alertes qui tiennent en entier sous les emplacements, coupées en lignes, et leurs cibles
    void fix_alert(uint8_t i); ///< ouvre ce qui règle l'alerte i : la fiche de la bobine, ou le choix de la plaque
    void fill_options(); ///< vitesse, plateau, absorption, stabilisation, maillage
    void click(uint8_t tag); ///< une option ou un bouton
    void plate_changed(); ///< un autre plateau a été choisi sur la ligne « Plateau »
    void update_buttons();

    const bool mesh_offered; ///< avant les éléments : « Imprimer » laisse la place à la mesure du plateau
    const bool map_offered; ///< idem : « Imprimer » prend tout le pied sans « Associer les couleurs » (MMU désactivé)
    Header header;
    Thumb thumb;
    ui::Zone zones[PreviewModel::tags]; ///< options de haut en bas, puis les boutons : l'ordre de la molette
    TabBar tabs;
    PreviewModel model;
    print_info::FileInfo info;
    print_info::Slots slots = print_info::own_slots; ///< emplacement de chaque outil du fichier
    std::array<int32_t, print_info::max_tools> left {}; ///< par emplacement du MMU : reste de la bobine et de ses relais [g], -1 inconnu
    uint8_t tools_seen = 0; ///< emplacements actifs quand les bobines ont été lues (MMU qui se connecte)
    bool unread = false; ///< la clé était à un envoi ou à une impression : métadonnées à lire quand elle est libre
    bool unreadable = false; ///< le fichier ne s'ouvre pas (abîmé ou effacé)
    bool usb_removed = false; ///< clé retirée : l'écran se ferme
    uint16_t read_mount = 0; ///< montage de la clé à la lecture : un autre, le fichier est relu
    uint32_t read_changes = 0; ///< envois et effacements du réseau à la lecture : idem
    bool alert_sounded = false; ///< son d'alerte joué une fois par ouverture (ui_sounds_od3d.hpp)
    std::array<char, 52> name {}; ///< 25 caractères (police normale), accents compris (2 octets)
    std::array<char, 8> layer {};
    std::array<char, 16> duration {};
    std::array<char, 16> grams {}; ///< fichier stylo : « Stylos : 2 »
    std::array<char, 12> meters {};
    std::array<std::array<char, 16>, print_info::max_tools> slot_labels {};
    std::array<std::array<char, 8>, print_info::max_tools> slot_grams {};
    static constexpr int8_t fix_plate = -1, fix_none = -2; ///< sinon l'emplacement de la bobine
    std::array<int8_t, PreviewModel::max_alerts> alert_fix {};
    std::array<char, 224> alert_text {}; ///< les alertes, chacune terminée par '\0' ; fichier stylo (sans alerte) : les libellés des stylos, 28 octets chacun
    std::array<char, 24> speed {}, plate {};
    std::array<char, 8> speed_percent {};
};

} // namespace od3d
