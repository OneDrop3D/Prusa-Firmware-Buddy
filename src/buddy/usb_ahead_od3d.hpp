/// @file
/// OneDrop3D (22/12, onglet de la clé très lent) : FatFs parcourt un dossier un secteur par demande ; tant qu'un Scope vit,
/// les secteurs qui se suivent sont lus par quatre (40 fichiers : 16 demandes à la clé, puis 5). Seulement pour la tâche qui
/// l'a créé, et seulement pour les lectures de dossier et de FAT (USBHFatFS.win) : jamais le contenu d'un fichier.
#pragma once

#include <cstdint>

namespace od3d::usb_ahead {

/// Le temps d'une ouverture de fichier ou d'une tranche de lecture de dossier, sur n'importe quelle tâche. Un seul à la fois :
/// un second, comme un tas trop plein, une impression ou un envoi, lit comme d'habitude.
struct Scope {
    Scope();
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
};

} // namespace od3d::usb_ahead
