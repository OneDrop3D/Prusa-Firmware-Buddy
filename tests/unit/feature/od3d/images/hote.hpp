/// @file
/// Banc de la clé USB : ce qui remplace la carte sous le vrai code (voir banc_cle.cpp). Une horloge simulée, avancée par
/// un modèle de coût ; une clé et une mémoire externe en RAM, qui comptent ce qu'on leur demande.
#pragma once

#include <cstddef>
#include <cstdint>

namespace banc {

/// Modèle de coût. AUCUNE de ces valeurs n'est mesurée sur la machine : ce sont des ordres de grandeur, lus dans les
/// commentaires du dépôt ou dans les fiches des composants. Les comptes (demandes, secteurs, octets) ne dépendent pas
/// d'elles. OD3D_UI.CSV (M2010) donnera les vraies : attente ÷ demandes.
struct Modele {
    // Clé : 1 à 3 ms pour 512 o, 5 à 8 ms pour 4 Ko (CADRE_IMAGES.md) -> a + b × secteurs. 12 Mbit/s : 0,43 ms par secteur au mieux
    double usb_demande_us = 1200;
    double usb_secteur_us = 650;
    // Mémoire externe W25Q64 : SPI à 21 Mbit/s (APB1 42 MHz ÷ 2, peripherals.cpp) ; page de 256 o et bloc de 4 Ko : fiche, valeurs typiques
    double flash_demande_us = 15;
    double flash_octet_us = 0.38;
    double flash_page_us = 700;
    double flash_efface_us = 50000;
    // Calcul : 24 lignes de 313 px en ~10 ms (screen_files_od3d.cpp, band_rows)
    double pixel_source_us = 1.33; ///< un pixel de l'image du fichier, décodé et moyenné
    double pixel_ecran_us = 1.0; ///< un pixel d'une image gardée, décodé et envoyé (3 o à 42 Mbit/s = 0,57, plus le décodage)
    double octet_qoi_us = 0.6; ///< un octet d'une image lue par séries (ThumbReducer) : ~10 à 12 ms [E, I3] pour 35 Ko, ×1,8 comme pixel_source_us (72 ms contre ~40)
    double octet_fgetc_us = 1.5; ///< un caractère de métadonnées (stream_getc, ftell, fgetc, analyse)
    // Écran
    double page_us = 60000; ///< dessin complet d'une page (grille, accueil, Avant l'impression)
    double carte_us = 6000; ///< bas d'une carte redessiné (durée, grammes, bobines)
    double tour_us = 2000; ///< un tour de la boucle de l'interface, sans dessin
};
extern Modele modele;

struct Comptes {
    uint32_t demandes = 0; ///< demandes à la clé (USBH_MSC_Read)
    uint32_t secteurs = 0; ///< secteurs lus
    uint32_t seules = 0; ///< demandes d'un seul secteur
    uint32_t ecrits = 0; ///< secteurs écrits sur la clé
    uint32_t flash_lectures = 0, flash_octets = 0; ///< mémoire externe
    uint32_t flash_ecrits = 0; ///< octets
    uint32_t effaces = 0; ///< blocs de 4 Ko effacés

    Comptes operator-(const Comptes &o) const {
        return { demandes - o.demandes, secteurs - o.secteurs, seules - o.seules, ecrits - o.ecrits, flash_lectures - o.flash_lectures,
            flash_octets - o.flash_octets, flash_ecrits - o.flash_ecrits, effaces - o.effaces };
    }
    Comptes &operator+=(const Comptes &o) {
        demandes += o.demandes, secteurs += o.secteurs, seules += o.seules, ecrits += o.ecrits;
        flash_lectures += o.flash_lectures, flash_octets += o.flash_octets, flash_ecrits += o.flash_ecrits, effaces += o.effaces;
        return *this;
    }
};
extern Comptes comptes;

extern double horloge_us; ///< temps simulé
inline void passe(double us) { horloge_us += us; }

/// Tas simulé : ce qui était libre au départ (0 : sans limite), ce que le code du dépôt en a pris, et le plus haut atteint. Tailles
/// du Mac (64 bits) : un peu au-dessus de celles de la carte
extern size_t tas_total, tas_pris, tas_pris_max;

/// Tâche de fond simulée (banc_apres.cpp) : jusqu'à quand elle tient la clé ; l'interface attend alors le verrou de FatFs
extern bool en_fond_maintenant;
extern double fond_cle_us;

extern bool cle_interdite; ///< une lecture de la clé par l'interface arrête le banc (essai strict)

void cle_neuve(); ///< une clé FAT32 vide de 8 Go, blocs de 32 Ko
void flash_neuve(); ///< mémoire externe effacée, LittleFS montée sur /system
void remonte_cle(); ///< comme une clé rebranchée : FatFs repart sans rien savoir

} // namespace banc
