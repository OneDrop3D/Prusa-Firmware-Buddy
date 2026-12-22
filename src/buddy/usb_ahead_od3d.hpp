/// @file
/// OneDrop3D (22/12, onglet de la clé très lent) : FatFs parcourt un dossier un secteur par demande ; tant qu'un Scope vit,
/// les secteurs qui se suivent sont lus par quatre (40 fichiers : 16 demandes à la clé, puis 5). Seulement pour la tâche qui
/// l'a créé, et seulement pour les lectures de dossier et de FAT (USBHFatFS.win) : jamais le contenu d'un fichier.
#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace od3d::usb_ahead {

/// Le temps d'une ouverture de fichier ou d'une tranche de lecture de dossier, sur n'importe quelle tâche. Un seul à la fois :
/// un second, comme un tas trop plein, une impression ou un envoi, lit comme d'habitude.
/// buffer : prêté par l'appelant (1 Ko au moins, hors CCM, aligné sur 4 octets), à la place des 2 Ko pris au tas ; 4 Ko : huit
/// secteurs par demande.
class Scope {
public:
    explicit Scope(std::span<uint8_t> buffer = {});
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    bool active = false;
    bool own = false; ///< pris au tas
};

/// Tant qu'il vit, readdir() s'arrête après us (errno EAGAIN) au milieu d'une suite de fichiers effacés ; l'appel suivant
/// continue. Sans lui, un seul readdir() traverse tout : 0,25 s pour 300 fichiers effacés (banc). Pour la tâche qui l'a créé,
/// une seule (l'interface).
class Slice {
public:
    explicit Slice(uint32_t us);
    ~Slice();
    Slice(const Slice &) = delete;
    Slice &operator=(const Slice &) = delete;
};

// ---- Pour le pilote de la clé (usbh_diskio.cpp, usb_host.cpp) ----

using Fetch = int (*)(uint8_t *data, uint32_t sector, uint32_t count); ///< rend un DRESULT

/// Une demande de FatFs, et son DRESULT ; nullopt : pas pour nous, la lire comme d'habitude
std::optional<int> read(uint8_t *buff, uint32_t sector, uint32_t count, Fetch fetch);

/// La clé a changé (écriture finie ou mise en file, clé retirée) : ce qui a été lu avant ne sert plus
void forget();

} // namespace od3d::usb_ahead
