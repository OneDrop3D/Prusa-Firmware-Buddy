/// @file
/// OneDrop3D (F18) : Contrôle › « Musique des moteurs ». Fichier .mid de la clé (racine), voix, vitesse et hauteur
/// (retenues par morceau, réglables pendant l'écoute), Lire / Arrêter, et « jouer après chaque impression ». La
/// lecture est faite par M1991 (feature/od3d/music_player_od3d.hpp) ; l'écran la lance, l'arrête et montre son état.
#pragma once

#include "page_panels_od3d.hpp"
#include "page_screen_od3d.hpp"
#include "widgets_od3d.hpp"

#include <array>
#include <utility>
#include <feature/od3d/music_player_od3d.hpp>

namespace od3d {

/// Au gabarit « trois panneaux » (page_panels_od3d.hpp, T106) : fichier, réglages du son, lecture
class ScreenMusic final : public ui::PageScreen {
public:
    ScreenMusic();

    static constexpr uint8_t targets = 8; ///< précédent, suivant, voix, vitesse, hauteur, lire, arrêter, après l'impression

protected:
    void windowEvent(window_t *sender, GUI_event_t event, void *param) override;

private:
    template <size_t... I>
    explicit ScreenMusic(std::index_sequence<I...>);

    void scan(); ///< relit la liste des .mid de la clé et retrouve le fichier choisi
    void select(int index); ///< montre et retient le fichier n° index
    void update(); ///< état de la lecture, boutons actifs
    void show_status();
    void show_tuning(); ///< voix, vitesse et hauteur sur leurs boutons
    void edit_tuning(bool pitch); ///< vitesse (ou hauteur) dans l'éditeur, appliquée en direct et retenue sur la clé
    void show_after_print();
    void play();
    void enable(uint8_t k, bool on, const char *reason); ///< la cible k (0 à targets - 1) et son bouton ; reason : pourquoi il est éteint

    // Ordre de construction = ordre de la molette
    Header header;
    PanelsModel model;
    ui::Zone zones[targets];
    TabBar tabs;

    std::array<char, 40> name {}; ///< nom long affiché
    std::array<char, 13> short_name {}; ///< nom court 8.3, retenu dans le config_store
    std::array<char, 12> count_text {};
    std::array<char, 24> tempo_text {};
    std::array<char, 24> pitch_text {};
    music::Tuning tuning {}; ///< réglages du morceau montré
    int16_t index = -1; ///< fichier montré, -1 aucun
    int16_t count = 0; ///< fichiers .mid à la racine de la clé
    bool media = false; ///< clé présente au dernier passage
    bool pending = false; ///< M1991 envoyé, pas encore commencé
    uint16_t runs_at_request = 0;
    uint32_t request_ms = 0; ///< quand M1991 a été envoyé (H04-6 : « Démarrage... » ne reste pas si M1991 a disparu de la file)
    bool shown_playing = false;
    music::Status shown_status = music::Status::idle;
    bool shown_pending = false;
};

} // namespace od3d
