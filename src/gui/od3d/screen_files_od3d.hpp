/// @file
/// OneDrop3D (F1, interface G) : « Fichiers » (grille 2 × 2 des G-codes de la clé avec leur aperçu, SPEC_G.md §3.9)
/// et « Avant l'impression » (aperçu, bobines du fichier, « Imprimer », §3.10). « Imprimer » passe par le départ
/// d'impression de Prusa (marlin_client::print_start) : ses vérifications et l'association des outils restent.
#pragma once

#include "print_info_od3d.hpp"
#include "thumbnail_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <buddy/filename_defs.hpp>
#include <lazyfilelist.hpp>
#include <optional>
#include <span>

class AnyGcodeFormatReader;

namespace od3d {

/// Ouvre « Avant l'impression » pour un G-code (chemin canonique, comme celui de la liste des fichiers). name : son nom
/// affiché (nom long) s'il est connu : l'écran ne relit pas alors le dossier sur la clé pour le retrouver
void open_preview(const char *path, const char *name = nullptr);

/// Ouvre un G-code de la clé, lu par blocs de 4 Ko : newlib lirait la clé secteur par secteur (une commande USB par
/// 512 octets, ~60 pour une vignette)
bool open_gcode(AnyGcodeFormatReader &gcode, const char *path);

/// Lit les métadonnées d'un G-code (temps, filament, matières) ; vide s'il ne s'ouvre pas. Les 16 dernières lues
/// restent en mémoire : la grille, ses pages et « Avant l'impression » ne relisent pas la clé.
print_info::FileInfo read_file_info(const char *path);

/// Les métadonnées déjà lues de ce fichier, sans toucher à la clé
std::optional<print_info::FileInfo> cached_file_info(const char *path);

/// Oublie les métadonnées lues (clé retirée ou changée)
void forget_file_infos();

/// Une impression lit la clé, ou un transfert réseau l'écrit : l'interface ne l'ouvre pas (ni vignette, ni métadonnées,
/// ni dossier de l'accueil)
bool print_uses_usb();

/// Grandes vignettes (accueil, Avant l'impression, Impression) : la 313 × 173 du G-code réduite selon params, lue sur la
/// clé par bandes (une seule à la fois : un seul écran existe) et gardée en flash externe (en RAM pour « Avant
/// l'impression »). Un retour à l'accueil et l'écran Impression la redessinent sans relire la clé.
namespace big_thumb {
    /// L'image est gardée (params.grey_rows n'y change rien)
    bool cached(const char *path, const ScaledQoiReader::Params &params);

    /// Lignes [first, first + rows) de l'image gardée, posée en at (son coin haut gauche), grisées au-dessus de
    /// params.grey_rows ; rows = 0 : toute l'image. false si elle n'est pas gardée.
    bool draw_cached(const char *path, const ScaledQoiReader::Params &params, point_ui16_t at, std::optional<ScaledQoiReader> &scaler, uint16_t first = 0, uint16_t rows = 0);

    /// Ouvre le G-code et commence la lecture, gardée si elle va au bout (params sans gris) ; false sans vignette.
    /// keep = false (accueil) : rien ne reste en RAM, l'image enregistrée pendant la lecture est donnée telle quelle à la
    /// tâche de fond, qui l'écrit en flash externe (sauf si une image gardée en RAM est déjà là : comme keep).
    /// for_print (écran Impression, avec keep = false, T114) : la date du fichier se lit même pendant l'impression (le
    /// G-code vient d'être ouvert), la clé en flash externe est épinglée pour toute l'impression (cached et draw_cached
    /// la retrouvent sans lire la clé USB), et rien n'est gardé en RAM, même si un bloc est déjà là.
    bool start(const char *path, const ScaledQoiReader::Params &params, std::optional<ScaledQoiReader> &scaler, bool keep = true, bool for_print = false);

    /// Bande suivante (8 lignes), dessinée en at si draw ; false quand l'image est finie ou que la source s'arrête
    bool step(std::optional<ScaledQoiReader> &scaler, point_ui16_t at, bool draw = true);

    /// Abandonne la lecture en cours (l'image n'est pas gardée)
    void stop(std::optional<ScaledQoiReader> &scaler);

    /// Assez de tas pour enregistrer une image le temps de la lire (8 Ko au moins), et la tâche de fond libre pour l'écrire
    bool can_record();

    /// Destructeur d'un écran qui s'en sert (accueil, Avant l'impression, Impression) : la mémoire des images est rendue
    /// au tas
    void release();

    /// La case box (fond des vignettes, coins arrondis selon corners) peinte autour de l'image img, sans passer dessous
    void draw_box(Rect16 box, Rect16 img, uint8_t corners);
} // namespace big_thumb

class ScreenFiles;

/// Carte d'un fichier ou d'un dossier de la grille : nom, « durée · grammes », bobines utilisées. La vignette est une
/// fenêtre à part (FileThumb) : le focus ne la redessine pas.
class FileTile : public window_t {
public:
    enum class Kind : uint8_t {
        none, ///< pas d'entrée : la place est repeinte au fond de l'écran
        file,
        folder,
        up, ///< « .. » : dossier parent
    };

    FileTile(ScreenFiles &screen, uint8_t index);

    /// Affiche l'entrée index_in_view de la liste. Les métadonnées viennent du cache, sinon avec la vignette (la carte
    /// s'affiche sans attendre la clé).
    void set(Kind kind, uint8_t index_in_view);

    /// Métadonnées lues avec la vignette : la ligne « durée · grammes » se redessine
    void set_info(const print_info::FileInfo &set);

    /// Les métadonnées restent à lire sur la clé
    bool needs_info() const { return info_pending; }
    const print_info::FileInfo &file_info() const { return info; }

    Kind kind = Kind::none;
    uint8_t view_index = 0; ///< place dans la fenêtre de la liste (LazyDirView)
    const uint8_t index; ///< place dans la grille

protected:
    void unconditionalDraw() override;
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    ScreenFiles &screen;
    print_info::FileInfo info;
    bool info_pending = false;
    bool body_shown = false; ///< corps peint (pas le fond d'une place vide) : sa marge et ses coins restent à l'écran
};

/// Haut d'une carte : la case de la vignette et son icône. L'image y est dessinée tout de suite si elle est en RAM ;
/// sinon ScreenFiles la pose ensuite, une carte par tour de boucle : depuis la flash externe, puis par bandes depuis la
/// clé quand la molette et le doigt sont au repos
class FileThumb : public window_t {
public:
    /// index : celui de la carte, construite après la vignette (son anneau passe sur les coins de la case)
    FileThumb(ScreenFiles &screen, const FileTile &tile, uint8_t index);

    /// Vignette encore à lire
    bool missing() const { return tile.kind == FileTile::Kind::file && !image_drawn; }
    void set_drawn() { image_drawn = true; }

    /// La flash externe a été regardée depuis que la case est peinte : ce qui manque encore se lit sur la clé
    bool checked() const { return store_checked; }
    void set_checked() { store_checked = true; }

protected:
    void unconditionalDraw() override;

private:
    ScreenFiles &screen;
    const FileTile &tile;
    bool image_drawn = false;
    bool box_shown = false; ///< case peinte (pas le fond d'une place vide) : seule la place de l'image change ensuite
    bool store_checked = false;
};

/// Indicateur de position de la grille (piste de 4 px et curseur clair, comme les listes), dans la marge droite
class GridScroll : public window_t {
public:
    GridScroll(ScreenFiles &screen, Rect16 rect);

protected:
    void unconditionalDraw() override;

private:
    ScreenFiles &screen;
};

/// Grille 2 × 2 des fichiers. La molette avance d'un fichier et la grille d'une rangée ; le doigt tire la grille rangée
/// par rangée, un lancer continue de quelques rangées, un balayage rapide tourne la page. Les noms s'affichent tout de
/// suite ; vignettes et « durée · grammes » se lisent ensuite, carte ciblée d'abord, une bande par LOOP.
class ScreenFiles final : public Screen {
public:
    ScreenFiles();
    ~ScreenFiles();

    void InitState(screen_init_variant var) override;

    /// Chemin de l'entrée d'une carte (dossier courant + nom canonique) ; false si trop long
    bool entry_path(const FileTile &tile, std::span<char> out) const;
    bool path_at(uint8_t index_in_view, std::span<char> out) const; ///< même chose pour une entrée de la fenêtre du dossier
    const char *display_name(const FileTile &tile) const;

    /// Action d'une carte : ouvre le fichier ou le dossier
    void open(const FileTile &tile);

    /// Un cran de molette sur une carte ; false au bout de la liste (la molette passe à l'en-tête ou aux onglets)
    bool knob(const FileTile &tile, int step);

    /// La case d'une vignette vient d'être repeinte : sa lecture en cours est abandonnée (elle reprendra)
    void thumb_cleared(const FileTile &tile);

    /// Dessine la case et la vignette de la carte si elle est en RAM (QoiCache), d'une passe ; inner : la case est déjà à
    /// l'écran, l'image seule. false si elle n'y est pas : la flash externe et la clé sont lues ensuite (load_next), jamais
    /// pendant le dessin
    bool draw_cached(const FileTile &tile, Rect16 box, bool inner) const;

    /// Clé de l'entrée index_in_view (chemin path) dans la flash externe (thumb_store)
    uint32_t store_key(uint8_t index_in_view, const char *path) const;

    int item_count() const; ///< entrées affichables, « .. » compris dans un sous-dossier
    int first_item() const { return first; }

    static constexpr uint8_t cols = 2, rows = 2, tiles_count = cols * rows;

    /// Retour (bouton, balayage) : le dossier parent comme « .. », l'écran ne se ferme qu'à la racine de la clé
    static void back();

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    void draw() override; ///< Screen::draw(), puis la metric « step » d'un cran de molette
    void unconditionalDraw() override;

private:
    /// Relit le dossier, puis fill() ; reuse (retour d'« Avant l'impression ») : la fenêtre gardée, sans relire la clé, si
    /// la clé et ce que le réseau y a changé sont les mêmes
    void load(bool reuse = false);
    void fill(); ///< cartes à partir de first (la liste ne se relit pas en entier)
    void scroll_to(int new_first); ///< la carte ciblée garde sa place dans la grille
    void change_dir(); ///< nouveau dossier : première page, focus sur la première carte
    bool in_subfolder() const;
    void update_title();

    void follow_finger(); ///< LOOP : la grille suit le doigt posé sur elle
    void end_drag(); ///< doigt levé après un glissement : inertie

    /// Une seule chose par LOOP, la plus urgente (grid::next_work) : une carte de la page depuis la flash externe, puis une
    /// tranche de lecture de la clé (ouverture d'un fichier, ses métadonnées, la recherche de sa vignette, une bande de
    /// l'image) quand la molette et le doigt sont au repos, puis, page complète, un travail de fond. Le LOOP suivant est
    /// avancé tant qu'il reste à faire pour la page.
    void load_next();
    void stored_slice(FileTile &tile); ///< métadonnées et image de la carte depuis la flash externe, si elle y est
    void usb_slice(uint8_t to_read, int focus);
    void open_slice(FileTile &tile);
    void meta_slice();
    void find_slice();
    void stop_load(); ///< arrête aussi la lecture d'avance (pas une écriture en cours, sur la tâche de fond)

    /// Lecture d'avance (page complète, après une seconde de repos) : les vignettes des autres entrées de la fenêtre du
    /// dossier, lues sur la clé sans les dessiner, une tranche par LOOP, puis gardées en flash externe par la tâche de
    /// fond de Prusa, pour que la rangée suivante s'affiche aussitôt. false s'il n'y a rien à faire.
    bool prefetch_next();

    /// Au repos : le dossier relu si le réseau y a envoyé ou effacé un fichier (true), sinon les blocs du tas qui manquent
    /// pris s'il y a la place (une grille ouverte pendant un envoi n'en avait pas)
    bool idle_upkeep();

    /// Tranche suivante de la carte en cours de lecture
    enum class Stage : uint8_t {
        meta, ///< début des métadonnées (durée, grammes)
        meta_lines, ///< suite des métadonnées : un .gcode texte en a jusqu'à ~250 Ko (P-14), lues par tranches
        find, ///< recherche de la vignette 313 × 173
        bands, ///< bandes de l'image
    };

    Header header;
    FileThumb thumbs[tiles_count];
    FileTile tiles[tiles_count];
    GridScroll scroll;
    TabBar tabs;
    LazyDirView<tiles_count> page_view; ///< sans place dans le tas : la page seule, le dossier relu à chaque rangée
    LazyDirViewBase *view = &page_view; ///< entrées du dossier en mémoire : la fenêtre du tas (24), sinon page_view
    std::optional<ScaledQoiReader> scaler; ///< une vignette à la fois ; dans l'écran plutôt que sur la pile (6 Ko)
    bool loaded = false;
    bool ready_logged = false; ///< metric « ready » envoyée pour cette page
    int8_t loading = -1; ///< carte dont le fichier est ouvert (métadonnées, vignette), -1 sans
    Stage stage = Stage::meta; ///< tranche suivante de la carte loading
    uint32_t step_ms = 0; ///< cran de molette pas encore à l'écran (metric « step »), 0 sans
    uint32_t load_start_ms = 0;
    uint32_t longest_band_ms = 0; ///< metric « band » : le plus long moment sans réponse de l'écran
    uint32_t last_input_ms = 0; ///< dernière molette, clic ou toucher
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
};

/// Aperçu d'« Avant l'impression » : la vignette gardée d'une passe, sinon la case et son icône, puis la vignette lue
/// sur la clé par bandes aux LOOP suivants
class PreviewThumb : public window_t {
public:
    PreviewThumb(window_t *parent, Rect16 rect, const char *path);
    ~PreviewThumb();

    /// LOOP : une bande de la vignette, une fois la case affichée ; rien d'ouvert pendant une impression, un envoi ou la
    /// veille (la lecture reprend ensuite du début)
    void load_step();

protected:
    void unconditionalDraw() override;

private:
    const char *path;
    std::optional<ScaledQoiReader> scaler;
    uint32_t load_start_ms = 0; ///< début de la lecture de l'image (mesure M2010)
    bool image_drawn = false;
    bool loading = false;
};

/// « Avant l'impression » : à gauche la vignette, le nom, la durée, « grammes · mètres », une ligne par emplacement
/// utilisé et les alertes ; à droite les options de cette impression ; en bas « Imprimer », « Maillage » et « Associer
/// les couleurs »
class ScreenPreview final : public Screen {
public:
    ScreenPreview();
    ~ScreenPreview();

    static std::array<char, filename_defs::path_buffer_size> path; ///< fichier montré (posé par open_preview)

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    /// Nom, résumé (à droite de la vignette), ou liste des emplacements et alertes : chacun peint son rect d'une passe,
    /// fond compris. Avant, le fond de l'écran était peint dessous, puis les textes par-dessus (deux fois les mêmes pixels,
    /// jusqu'à 126 Ko de plus à chaque ouverture)
    class InfoPanel : public window_t {
    public:
        enum class Part : uint8_t {
            name,
            summary,
            list,
        };
        InfoPanel(ScreenPreview &screen, Rect16 rect, Part part);

    protected:
        void unconditionalDraw() override;

    private:
        ScreenPreview &screen;
        Part part;
    };

    void draw_summary(Rect16 area); ///< durée, « grammes · mètres », et le fond entre eux
    void draw_list(Rect16 area); ///< une ligne par emplacement utilisé, puis les alertes dessous
    void draw_alerts(Rect16 area); ///< les alertes qui tiennent en entier (§3.10), ou le fond
    void plate_changed(); ///< un autre plateau a été choisi sur la ligne « Plateau »
    bool alert_sounded = false; ///< son d'alerte joué une fois par ouverture (ui_sounds_od3d.hpp)

    /// Bouton du bas : « Imprimer » (principal, accent, à gauche) ou « Associer les couleurs » (secondaire, à droite)
    class Button : public Card {
    public:
        Button(window_t *parent, Rect16 body, Action action, bool primary);

        /// Inactif (pas de clé, impression en cours) : grisé ; l'action vérifie aussi
        void set_active(bool set);

    protected:
        void draw_content(Rect16 body) override;

    private:
        bool primary;
        bool active = true;
    };

    /// « Maillage : repris / nouveau » (F44), entre « Imprimer » et « Associer les couleurs » : reprise du maillage gardé
    /// ou palpage complet, pour cette impression seulement. Montré si un maillage gardé peut servir (mesh_memory::offered).
    class MeshChoice : public Card {
    public:
        MeshChoice(window_t *parent, Rect16 body, bool shown);

    protected:
        void draw_content(Rect16 body) override;
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override;
    };

    /// Une option de cette impression, dans la colonne de droite (08/12 la nuit) : libellé, puis la valeur. Vitesse : le
    /// mode de cette impression (un toucher passe au suivant). Plateau : le plateau posé (un toucher ouvre la liste).
    /// Absorption du plateau, stabilisation de la buse : les réglages de Réglages › Impression (heat_soak), lus et écrits
    /// tels quels
    class Option : public Card {
    public:
        enum class Kind : uint8_t {
            speed,
            plate,
            bed_soak,
            nozzle_soak,
        };
        Option(ScreenPreview &screen, Rect16 body, Kind kind);

    protected:
        void draw_content(Rect16 body) override;
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

    private:
        static Action action_of(Kind kind);
        ScreenPreview &screen;
        Kind kind;
    };

    void update_buttons();

    const bool mesh_offered; ///< avant les éléments : « Imprimer » se rétrécit pour « Maillage »
    Header header;
    PreviewThumb thumb;
    Option speed_row; ///< avant « Imprimer » : la molette parcourt les options de haut en bas, puis les boutons
    Option plate_row;
    Option bed_row;
    Option nozzle_row;
    Button print;
    MeshChoice mesh;
    Button map;
    TabBar tabs;
    print_info::FileInfo info;
    std::array<char, 48> name {}; ///< 20 caractères, accents compris (2 octets), et « ... »
    InfoPanel name_panel;
    InfoPanel summary;
    InfoPanel list;
};

} // namespace od3d
