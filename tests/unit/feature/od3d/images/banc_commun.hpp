/// @file
/// Banc de la clé USB : la clé fabriquée, les gestes mesurés (banc_cle.cpp : avant le 22/12 ; banc_apres.cpp : après)
#pragma once

#include "hote.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define DIR FATFS_DIR
#include "ff.h"
#undef DIR

using banc::comptes;
using banc::Comptes;
using banc::modele;
using banc::passe;

inline int gardees = 0; ///< images écrites en mémoire externe
inline double ecriture_max = 0; ///< la plus longue écriture [ms]

namespace {

double ms() { return banc::horloge_us / 1000; }

[[noreturn]] void rate(const char *quoi) {
    printf("ECHEC %s\n", quoi);
    exit(1);
}

// ---- La clé : des fichiers au nom long, avec les « ._nom » que macOS ajoute ----

std::vector<std::string> modeles; ///< contenu de chaque fichier modèle
std::vector<std::string> suffixes; ///< son extension

void ecrit(const std::string &nom, const char *data, size_t len, size_t taille) {
    FIL f;
    UINT n = 0;
    if (f_open(&f, nom.c_str(), FA_WRITE | FA_CREATE_NEW) != FR_OK || f_write(&f, data, UINT(len), &n) != FR_OK || n != len
        || f_lseek(&f, std::max(taille, len)) != FR_OK || f_close(&f) != FR_OK) {
        rate(nom.c_str());
    }
}

std::string nom_long(int i) {
    static constexpr const char *objets[] = { "Support casque mural", "Boite rangement vis M3", "Engrenage planetaire", "Vase spirale fin", "Coque telecommande salon" };
    char s[120];
    snprintf(s, sizeof(s), "%s v%d_0.4n_0.2mm_PLA_COREONE_%dh%02dm%s", objets[i % 5], i, i % 9, i * 7 % 60, suffixes[i % suffixes.size()].c_str());
    return s;
}

void copie(int i) {
    static const std::string appledouble(4096, 'x');
    const std::string nom = nom_long(i), &corps = modeles[i % modeles.size()];
    if (!getenv("BANC_SANS_POINT")) { // clé recopiée sans les « ._nom » (cp -X)
        ecrit("/._" + nom, appledouble.data(), appledouble.size(), 0);
    }
    ecrit("/" + nom, corps.data(), corps.size(), corps.size());
}

/// n fichiers ; effacee : 300 autres copiés avant, puis effacés (leurs entrées restent en tête du dossier)
void fabrique(int n, bool effacee) {
    banc::cle_neuve();
    for (const char *d : { "/.Spotlight-V100", "/.fseventsd", "/.Trashes" }) {
        f_mkdir(d);
    }
    constexpr int avant = 300;
    if (effacee) {
        for (int i = 0; i < avant; ++i) {
            ecrit("/._" + nom_long(1000 + i), "x", 1, 0);
            ecrit("/" + nom_long(1000 + i), "x", 1, 0);
        }
    }
    for (int i = 0; i < n; ++i) {
        copie(i);
    }
    if (effacee) {
        for (int i = 0; i < avant; ++i) {
            f_unlink(("/._" + nom_long(1000 + i)).c_str());
            f_unlink(("/" + nom_long(1000 + i)).c_str());
        }
    }
    banc::remonte_cle();
}

// ---- Les gestes ----

struct Geste {
    const char *nom;
    double debut = ms(), noms = 0, fige = 0;
    Comptes avant = comptes;
    int gardees_avant = gardees;

    void fin(bool images = true) {
        const Comptes c = comptes - avant;
        printf("%s|%.0f|%.0f|%.0f|%u|%u|%u|%u|%u|%u|%d|%.0f\n", nom, noms, images ? ms() - debut : 0, fige, c.demandes, c.secteurs, c.seules, c.flash_octets, c.flash_ecrits, c.effaces, gardees - gardees_avant, ecriture_max);
    }
};

void lit_modeles(const char *dossier) {
    std::vector<std::filesystem::path> chemins;
    for (const auto &e : std::filesystem::directory_iterator(dossier)) {
        if (e.path().extension() == ".bgcode" || e.path().extension() == ".gcode") {
            chemins.push_back(e.path());
        }
    }
    std::ranges::sort(chemins);
    for (const auto &p : chemins) {
        std::ifstream f(p, std::ios::binary);
        modeles.emplace_back(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        suffixes.push_back(p.extension());
    }
    if (modeles.empty()) {
        rate("aucun G-code modèle");
    }
}

} // namespace
