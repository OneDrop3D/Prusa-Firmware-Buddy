/// @file
/// Banc des images de la clé (22/12) : le vrai code (FatFs, filesystem_fatfs, usbh_diskio, LazyDirView, lecteurs de
/// G-code, ScaledQoiReader, QoiCache, thumb_store sur LittleFS) sur une clé en RAM, demandes comptées, temps simulé
/// (hote.hpp : modèle estimé). L'enchaînement des écrans, lui, est RECOPIÉ de screen_files_od3d.cpp et
/// screen_home_od3d.cpp (qui ne se compilent pas sans toute l'interface) : mêmes étapes, mêmes conditions, mêmes seuils de
/// tas. Ces recopies citent leur modèle : les suivre quand il change.
///
///     banc_cle <dossier des G-codes modèles> <fichiers> <0 neuve | 1 effacée> <Ko de tas libres>
///
/// Une ligne par geste : geste|noms ms|images ms|figé ms|demandes|secteurs|seules|flash lue o|flash écrite o|effacements|gardées|écriture la plus longue ms
#include "hote.hpp"

#include <algorithm>
#include <common/directory.hpp>
#include <common/lfn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <gcode/gcode_reader_any.hpp>
#include <gui/lazyfilelist.hpp>
#include <gui/od3d/layout_od3d.hpp>
#include <gui/od3d/print_info_od3d.hpp>
#include <gui/od3d/thumb_store_od3d.hpp>
#include <gui/od3d/thumbnail_od3d.hpp>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#define DIR FATFS_DIR
#include "ff.h"
#undef DIR
extern "C" FATFS USBHFatFS;

using namespace od3d;
using banc::comptes;
using banc::Comptes;
using banc::modele;
using banc::passe;
using print_info::FileInfo;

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

// ---- Le tas : tailles lues dans l'ELF de la carte (32 bits), pas celles du Mac ----

struct Tas {
    static constexpr size_t dossier = ARM_DIRCACHE, infos = ARM_INFOCACHE, images = 568, recording = ARM_RECORDING, background = ARM_BACKGROUND;
    static constexpr size_t fichier = 572 + 112; ///< poignée FatFs et FILE d'un fichier ouvert
    size_t libre;
    bool permet(size_t octets, size_t reserve) const { return libre >= octets + reserve; } // heap_allows, transient_allows
};
constexpr size_t heap_reserve = 32 * 1024, transient_reserve = 16 * 1024;
Tas tas;

struct Cache {
    std::vector<std::byte> place;
    QoiCache qoi;
    explicit Cache(size_t octets)
        : place(octets)
        , qoi(place) {}
};

struct InfoCache { // comme screen_files_od3d.cpp
    static constexpr size_t size = 16;
    std::array<std::string, size> keys;
    std::array<FileInfo, size> infos;
    uint8_t next = 0;
    const FileInfo *find(const std::string &path) const {
        const auto it = std::ranges::find(keys, path);
        return it == keys.end() ? nullptr : &infos[it - keys.begin()];
    }
    void put(const std::string &path, const FileInfo &info) {
        keys[next] = path;
        infos[next] = info;
        next = (next + 1) % size;
    }
};

std::unique_ptr<LazyDirView<24>> dir_cache;
LazyDirView<4> page_view;
std::unique_ptr<InfoCache> info_cache;
std::unique_ptr<Cache> thumb_cache;
uint32_t cle(const std::string &path) { return thumb_store::key(path.c_str(), 0, 0); } ///< clé en RAM

void open_caches() { // open_caches()
    const print_info::CachePlan plan = print_info::plan_caches(tas.libre, heap_reserve, dir_cache ? 0 : Tas::dossier, info_cache ? 0 : Tas::infos, thumb_cache ? 0 : Tas::images);
    if (plan.folder) {
        dir_cache = std::make_unique<LazyDirView<24>>();
        tas.libre -= Tas::dossier;
    }
    if (plan.infos) {
        info_cache = std::make_unique<InfoCache>();
        tas.libre -= Tas::infos;
    }
    if (plan.thumbs) {
        thumb_cache = std::make_unique<Cache>(plan.thumbs);
        tas.libre -= Tas::images + plan.thumbs;
    }
}

void close_caches() {
    tas.libre += (dir_cache ? Tas::dossier : 0) + (info_cache ? Tas::infos : 0) + (thumb_cache ? Tas::images + thumb_cache->place.size() : 0);
    dir_cache.reset();
    info_cache.reset();
    thumb_cache.reset();
}

// ---- Le travail de fond : une écriture à la fois en mémoire externe, sans arrêter l'interface ----

double fond_fini = 0; ///< fin de l'écriture en cours [ms]
int gardees = 0; ///< images écrites en mémoire externe
double ecriture_max = 0; ///< la plus longue écriture [ms]

bool background_busy() { return ms() < fond_fini; }

void en_fond(const std::function<void()> &travail) {
    const double debut = banc::horloge_us;
    travail();
    fond_fini = ms();
    ecriture_max = std::max(ecriture_max, fond_fini - debut / 1000);
    banc::horloge_us = debut; // l'interface n'attend pas
    ++gardees;
}

void store_later(uint32_t key, const FileInfo &info, std::optional<QoiCache::Reader> image) { // store_later()
    const size_t len = image ? image->size() : 0;
    if (background_busy() || !tas.permet(Tas::background + len + 1024, transient_reserve)) {
        return;
    }
    en_fond([&] { thumb_store::save(key, info, image ? &*image : nullptr); });
}

// ---- Un fichier ouvert, lu par tranches ----

std::optional<AnyGcodeFormatReader> gcode;
std::optional<ScaledQoiReader> scaler;
size_t gcode_tas = 0;

void ferme() {
    scaler.reset();
    gcode.reset();
    tas.libre += std::exchange(gcode_tas, 0);
}

void prend(size_t octets) {
    tas.libre -= octets;
    gcode_tas += octets;
}

bool open_gcode(const std::string &path) { // open_gcode()
    ferme();
    gcode.emplace();
    if (!gcode->open(path.c_str())) {
        ferme();
        return false;
    }
    const size_t tampon = filename_is_bgcode(path.c_str()) ? 64 : 4096;
    static_cast<GcodeReaderCommon *>(gcode->get())->set_read_buffer(tampon);
    prend(Tas::fichier + tampon);
    return true;
}

bool metadata_slice(bool start, FileInfo &info) { // metadata_slice(), read_metadata_lines() ; true : finies
    if (start) {
        info = {};
        if (!(*gcode)->stream_metadata_start()) {
            return true;
        }
    }
    const double from = banc::horloge_us;
    GcodeBuffer buffer;
    while (banc::horloge_us - from < 8000) {
        if ((*gcode)->stream_get_line(buffer, IGcodeReader::Continuations::Discard) != IGcodeReader::Result_t::RESULT_OK) {
            return true;
        }
        const auto [name, value] = buffer.line.parse_metadata();
        if (name.begin != nullptr && value.begin != nullptr) {
            print_info::parse_metadata(info, std::string_view(&*name.begin, name.len()), std::string_view(&*value.begin, value.len()));
        }
    }
    return false;
}

bool find_image(const std::string &path, const ScaledQoiReader::Params &params) { // find_slice(), big_thumb::start()
    AbstractByteReader *qoi = (*gcode)->stream_thumbnail_start(313, 173, IGcodeReader::ImgType::QOI);
    if (!qoi) {
        return false;
    }
    if (filename_is_bgcode(path.c_str()) && static_cast<GcodeReaderCommon *>(gcode->get())->set_stream_buffer(4096)) {
        prend(4096 - 64);
    }
    scaler.emplace(*qoi, params);
    return scaler->open();
}

size_t vide(AbstractByteReader &source) { ///< display::draw_img
    std::array<std::byte, 256> bloc;
    size_t n = 0;
    for (auto got = source.read(bloc); !got.empty(); got = source.read(bloc)) {
        n += got.size();
    }
    return n;
}

bool bande(const ScaledQoiReader::Params &p, bool a_l_ecran) { ///< 8 lignes ; false : finie
    const uint16_t row = scaler->row();
    if (scaler->band(8)) {
        vide(*scaler);
    }
    const uint16_t lignes = scaler->row() - row;
    passe(lignes * (313.0 * p.factor / p.num * modele.pixel_source_us + (a_l_ecran ? scaler->width() * modele.pixel_ecran_us : 0)));
    return !scaler->done() && lignes;
}

// ---- La grille des fichiers ----

constexpr ScaledQoiReader::Params grid_params { .factor = 3, .back = COLOR_BLACK, .radius = 0, .outside = COLOR_BLACK };
constexpr double carte_px = 104 * 57;

struct Carte {
    enum class Kind { none,
        folder,
        file } kind
        = Kind::none;
    uint8_t vue = 0;
    bool info = false, image = false, cherchee = false; ///< métadonnées connues, image à l'écran, mémoire externe regardée
};

struct Grille {
    std::array<Carte, 4> cartes;
    LazyDirViewBase *view = &page_view;
    int first = 0;
    int charge = -1; ///< carte en cours de lecture sur la clé
    enum class Etape { meta,
        meta_suite,
        cherche,
        bandes } etape
        = Etape::meta;
    FileInfo info;
    size_t image_max = 0; ///< plus grande image de la grille, en QOI
    double geste_ms = 0; ///< dernier geste
    double fige = 0; ///< la plus longue tranche
    int avance = -1; ///< entrée lue d'avance
    uint32_t vues = 0;
    int vues_depuis = -2;

    std::string chemin(uint8_t vue) const { return std::string("/usb/") + view->canonical_name_at(vue).first; }
    uint32_t store_key(uint8_t vue) const { return thumb_store::key(chemin(vue).c_str(), view->time_at(vue), COLOR_BLACK.raw); }

    void ouvre(bool retour) { // ScreenFiles(), load()
        const bool garde = retour && dir_cache;
        open_caches();
        view = dir_cache ? static_cast<LazyDirViewBase *>(dir_cache.get()) : &page_view;
        if (!garde) {
            view->ChangeDirectory("/usb", FileSort::SortPolicy::BY_CRMOD_DATETIME);
        }
        if (!retour) {
            first = 0;
        }
        remplit();
        dessine();
    }

    void remplit() { // fill()
        lache();
        const int start = view->set_window_offset(grid::window_start(view->TotalFilesCount(), view->WindowSize(), view->window_offset(), first, 4));
        for (int i = 0; i < 4; ++i) {
            const int entree = first + i;
            Carte &c = cartes[i] = {};
            if (entree <= view->TotalFilesCount() - 2) {
                c.vue = uint8_t(entree - start);
                c.kind = view->display_name_at(c.vue).second == FileSort::EntryType::DIR ? Carte::Kind::folder : Carte::Kind::file;
            }
            c.info = c.image = c.kind != Carte::Kind::file;
            if (c.kind == Carte::Kind::file) {
                c.info = info_cache && info_cache->find(chemin(c.vue));
            }
        }
    }

    void dessine() { // le flux de la page, puis les images déjà en RAM
        passe(modele.page_us);
        for (Carte &c : cartes) {
            if (c.kind == Carte::Kind::file && thumb_cache) {
                if (auto image = thumb_cache->qoi.find(cle(chemin(c.vue)))) {
                    vide(*image);
                    passe(carte_px * modele.pixel_ecran_us);
                    c.image = true;
                }
            }
        }
    }

    void lache() { // stop_load()
        if (thumb_cache) {
            thumb_cache->qoi.cancel();
        }
        ferme();
        charge = avance = -1;
    }

    bool complete() const {
        return std::ranges::all_of(cartes, [](const Carte &c) { return c.info && c.image; });
    }

    void depuis_flash(Carte &c) { // stored_slice()
        c.cherchee = true;
        const std::string path = chemin(c.vue);
        thumb_store::Entry stored(store_key(c.vue));
        if (!stored.ok()) {
            return;
        }
        if (!c.info) {
            if (info_cache) {
                info_cache->put(path, stored.info());
            }
            c.info = true;
            passe(modele.carte_us);
        }
        if (!c.image && stored.has_image()) {
            if (thumb_cache) {
                ScaledQoiReader copie(stored, { .factor = 1, .back = COLOR_BLACK, .radius = 0, .outside = COLOR_BLACK });
                if (copie.open()) {
                    thumb_cache->qoi.start(cle(path), copie.width(), copie.height());
                    copie.record = &thumb_cache->qoi;
                    vide(copie);
                    thumb_cache->qoi.finish();
                }
                passe(carte_px * modele.pixel_ecran_us * 1.5); // décodée, reposée en RAM et envoyée
            } else {
                vide(stored);
                passe(carte_px * modele.pixel_ecran_us);
            }
        }
        c.image = true;
    }

    void tranche_cle(uint8_t a_lire) { // usb_slice()
        if (charge < 0) {
            const int i = grid::next_card(a_lire, 0);
            if (!open_gcode(chemin(cartes[i].vue))) {
                cartes[i].info = cartes[i].image = true;
                return;
            }
            charge = i;
            etape = cartes[i].info ? Etape::cherche : Etape::meta;
            return;
        }
        Carte &c = cartes[charge];
        const std::string path = chemin(c.vue);
        switch (etape) {
        case Etape::meta:
        case Etape::meta_suite:
            if (!metadata_slice(etape == Etape::meta, info)) {
                etape = Etape::meta_suite;
                return;
            }
            if (!info.seconds || !info.used) {
                rate("métadonnées illisibles");
            }
            if (info_cache) {
                info_cache->put(path, info);
            }
            c.info = true;
            passe(modele.carte_us);
            etape = Etape::cherche;
            if (c.image) {
                lache();
            }
            return;
        case Etape::cherche:
            if (!find_image(path, grid_params)) {
                rate("image introuvable (tous les modèles en ont une)");
            }
            enregistre(path);
            etape = Etape::bandes;
            return;
        case Etape::bandes:
            if (!bande(grid_params, true)) {
                if (thumb_cache) {
                    thumb_cache->qoi.finish();
                    if (auto image = thumb_cache->qoi.find(cle(path))) {
                        image_max = std::max(image_max, image->size());
                    }
                }
                c.image = true;
                lache();
            }
            return;
        }
    }

    void enregistre(const std::string &path) {
        if (thumb_cache) {
            thumb_cache->qoi.start(cle(path), scaler->width(), scaler->height());
            scaler->record = &thumb_cache->qoi;
        }
    }

    bool lit_d_avance() { // prefetch_next() ; false : plus rien à faire
        if (!thumb_cache || !dir_cache) {
            return false;
        }
        if (avance < 0) {
            if (vues_depuis != view->window_offset()) {
                vues = 0;
                vues_depuis = view->window_offset();
            }
            const int n = std::min(view->VisibleFilesCount(), 32);
            int i = 0;
            while (i < n && (vues & (1u << i))) {
                ++i;
            }
            if (i == n) {
                return false;
            }
            vues |= 1u << i;
            if (view->display_name_at(i).second != FileSort::EntryType::FILE) {
                return true;
            }
            const std::string path = chemin(i);
            if (!thumb_store::Entry(store_key(i)).ok()) {
                const FileInfo *lue = info_cache ? info_cache->find(path) : nullptr;
                if (auto image = lue ? thumb_cache->qoi.find(cle(path)) : std::nullopt) {
                    store_later(store_key(i), *lue, image);
                } else if (open_gcode(path)) {
                    avance = i;
                    etape = Etape::meta;
                }
            }
            return true;
        }
        const std::string path = chemin(avance);
        switch (etape) {
        case Etape::meta:
        case Etape::meta_suite:
            if (!metadata_slice(etape == Etape::meta, info)) {
                etape = Etape::meta_suite;
                break;
            }
            if (info_cache) {
                info_cache->put(path, info);
            }
            etape = Etape::cherche;
            break;
        case Etape::cherche:
            if (find_image(path, grid_params)) {
                enregistre(path);
                etape = Etape::bandes;
            } else {
                store_later(store_key(avance), info, std::nullopt);
                lache();
            }
            break;
        case Etape::bandes:
            if (!bande(grid_params, false)) {
                thumb_cache->qoi.finish();
                if (auto image = thumb_cache->qoi.find(cle(path))) {
                    store_later(store_key(avance), info, image);
                }
                lache();
            }
            break;
        }
        return true;
    }

    /// Un tour de la boucle (load_next) ; false : rien à faire, ou attendre
    bool tour() {
        passe(modele.tour_us);
        const double debut = ms();
        uint8_t a_chercher = 0, a_lire = 0;
        for (int i = 0; i < 4; ++i) {
            if (!cartes[i].image || !cartes[i].info) {
                (cartes[i].cherchee ? a_lire : a_chercher) |= uint8_t(1 << i);
            }
        }
        bool fait = true;
        switch (grid::next_work({
            .idle_ms = uint32_t(ms() - geste_ms),
            .background = background_busy(),
            .to_check = charge < 0 && a_chercher,
            .to_read = charge >= 0 || a_lire,
        })) {
        case grid::Work::none:
            fait = false;
            break;
        case grid::Work::stored:
            if (avance >= 0) {
                lache();
            }
            depuis_flash(cartes[grid::next_card(a_chercher, 0)]);
            break;
        case grid::Work::usb:
            if (avance >= 0) {
                lache();
            }
            tranche_cle(a_lire);
            break;
        case grid::Work::ahead:
            fait = lit_d_avance();
            break;
        }
        fige = std::max(fige, ms() - debut);
        if (!fait) {
            passe(100000 - modele.tour_us); // sans gui_reset_loop_timer : le LOOP suivant 100 ms après (GUI_DELAY_LOOP)
        }
        return fait;
    }

    void jusqu_aux_images() {
        for (int i = 0; !complete(); ++i) {
            tour();
            if (i > 20000) {
                rate("la page ne se complète pas");
            }
        }
    }

    void repos(double duree_ms) {
        const double fin = ms() + duree_ms;
        int rien = 0; // plus rien à lire ni à écrire : inutile de compter le reste
        while (ms() < fin && rien < 25) {
            rien = tour() || background_busy() ? 0 : rien + 1;
        }
    }
};

// ---- Grandes images : « Avant l'impression » et accueil (big_thumb) ----

uint32_t memo_big = 0, memo_store = 0;
std::unique_ptr<Cache> big_cache;

uint32_t big_store_key(const std::string &path, uint8_t factor, uint8_t num) { // store_key() : la date se lit sur la clé
    const uint32_t taille = uint32_t(factor) << 24 | uint32_t(num) << 16;
    const uint32_t big = cle(path) ^ taille;
    if (big != memo_big || !memo_store) {
        struct stat st;
        if (::stat(path.c_str(), &st) != 0) {
            return 0;
        }
        memo_big = big;
        memo_store = thumb_store::key(path.c_str(), uint64_t(st.st_mtime), taille ^ 0x80000000u);
    }
    return memo_store;
}

/// L'image de path, à l'écran ; keep : « Avant l'impression » (en RAM), sinon enregistrement (accueil). Rend la plus longue tranche
double grande_image(const std::string &path, const ScaledQoiReader::Params &p, bool keep) {
    double fige = 0;
    const auto tranche = [&](auto &&f) {
        const double debut = ms();
        const bool suite = f();
        fige = std::max(fige, ms() - debut);
        passe(modele.tour_us);
        return suite;
    };
    std::unique_ptr<Cache> bloc; // big_cache ou recording
    size_t bloc_tas = 0;
    uint32_t key = 0;
    bool lit = false;
    // draw_cached() : mémoire externe, sinon start() puis step()
    if (tranche([&] {
            key = background_busy() ? 0 : big_store_key(path, p.factor, p.num);
            thumb_store::Entry stored(key);
            if (!key || !stored.ok() || !stored.has_image()) {
                return true;
            }
            vide(stored);
            passe(313.0 * 173 * p.num * p.num / p.factor / p.factor * modele.pixel_ecran_us);
            return false;
        })) {
        lit = tranche([&] {
            if (!open_gcode(path) || !find_image(path, p)) {
                return false;
            }
            key = big_store_key(path, p.factor, p.num);
            for (const size_t octets : { size_t(12 * 1024), size_t(8 * 1024) }) {
                const size_t veut = keep ? Tas::images + octets : Tas::recording + octets;
                if (!bloc && tas.permet(keep ? veut : veut + 1024, keep ? heap_reserve : transient_reserve)) {
                    bloc = std::make_unique<Cache>(octets);
                    tas.libre -= bloc_tas = veut;
                }
            }
            if (bloc) {
                bloc->qoi.soften(bloc->place.size() > 8 * 1024 ? 8 : 16, Color::mix(p.back, p.back, 0));
                bloc->qoi.start(1, scaler->width(), scaler->height());
                scaler->record = &bloc->qoi;
            }
            return true;
        });
        while (lit && tranche([&] { return bande(p, true); })) {
        }
        if (bloc) {
            bloc->qoi.finish();
            if (auto image = bloc->qoi.find(1); image && !background_busy()) {
                if (keep) {
                    store_later(key, {}, image);
                } else {
                    en_fond([&] { thumb_store::save(key, {}, &*image); });
                }
            }
        }
        ferme();
        tas.libre += bloc_tas;
    }
    return fige;
}

constexpr ScaledQoiReader::Params preview_params { .factor = 5, .back = COLOR_BLACK, .radius = 4, .outside = COLOR_BLACK };
constexpr ScaledQoiReader::Params home_params { .factor = 5, .back = COLOR_BLACK, .radius = 4, .outside = COLOR_BLACK, .num = 3 };

std::string dernier_fichier() { // screen_home_data_t::find_latest_gcode
    Directory dir { "/usb/" };
    FileSort::Entry entry;
    while (dirent *fno = FileSort::find_next(dir)) {
        const FileSort::EntryRef curr(*fno, "/usb/");
        if (curr.type == FileSort::EntryType::FILE && (!entry.is_valid() || FileSort::less_by_time(curr, entry))) {
            entry.CopyFrom(curr);
        }
    }
    return std::string("/usb/") + entry.name.canonical();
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

int main(int argc, char **argv) {
    if (argc < 5) {
        rate("arguments : <modèles> <fichiers> <0|1 effacée> <Ko de tas>");
    }
    for (const auto &[nom, valeur] : { std::pair("BANC_USB_DEMANDE_US", &modele.usb_demande_us), std::pair("BANC_USB_SECTEUR_US", &modele.usb_secteur_us) }) {
        if (const char *v = getenv(nom)) {
            *valeur = atof(v);
        }
    }
    lit_modeles(argv[1]);
    const int n = atoi(argv[2]);
    fabrique(n, atoi(argv[3]) != 0);
    banc::flash_neuve();
    tas.libre = size_t(atoi(argv[4])) * 1024;

    std::string path;
    Grille grille;
    { // clé branchée, accueil affiché : le dernier fichier cherché, puis son nom (refresh_file, set_file), puis son image
        Geste g { "accueil, clé branchée" };
        path = dernier_fichier();
        std::array<char, 256> lfn {}, sfn {};
        strlcpy(sfn.data(), path.c_str(), sfn.size());
        get_LFN(lfn.data(), lfn.size(), sfn.data());
        g.fige = ms() - g.debut;
        if (!strstr(lfn.data(), "COREONE")) {
            rate("nom long du dernier fichier");
        }
        passe(modele.page_us);
        g.noms = ms() - g.debut;
        g.fige = std::max(g.fige, grande_image(path, home_params, false));
        g.fin();
        passe(2e6);
    }
    const auto ouvre = [&](const char *nom, bool retour) {
        Geste g { nom };
        grille = Grille { .first = retour ? grille.first : 0 };
        grille.ouvre(retour);
        g.noms = ms() - g.debut;
        g.fige = g.noms - modele.page_us / 1000; // le dossier, lu d'un bloc
        grille.jusqu_aux_images();
        g.fige = std::max(g.fige, grille.fige);
        g.fin();
    };
    const auto defile = [&](const char *nom) {
        Geste g { nom };
        grille.geste_ms = ms();
        grille.fige = 0;
        grille.first = grid::clamp_first(grille.view->TotalFilesCount() - 1, 2, 2, grille.first + 2);
        grille.remplit();
        grille.dessine();
        g.noms = ms() - g.debut;
        grille.jusqu_aux_images();
        g.fige = std::max(g.noms - modele.page_us / 1000, grille.fige);
        g.fin();
    };
    const auto repos = [&](const char *nom) {
        Geste g { nom };
        grille.fige = 0;
        grille.repos(300000);
        g.fige = grille.fige;
        g.fin();
    };

    ouvre("onglet, 1re fois", false);
    if (getenv("BANC_IMAGE")) {
        fprintf(stderr, "plus grande image 104 x 57 gardée en RAM : %zu o\n", grille.image_max);
    }
    if (grille.cartes[0].kind != Carte::Kind::file || grille.chemin(grille.cartes[0].vue) != path) {
        rate("la première carte n'est pas le dernier fichier");
    }
    defile("défiler d'une rangée, aussitôt");
    repos("repos, onglet ouvert (lecture d'avance)");
    if (n > 8) {
        defile("défiler d'une rangée, après le repos");
    }
    grille.first = 0;
    grille.lache();
    if (dir_cache && !tas.permet(Tas::images + 8 * 1024, heap_reserve)) { // ~ScreenFiles() : la place de l'image d'« Avant l'impression »
        dir_cache.reset();
        tas.libre += Tas::dossier;
    }
    { // la première carte touchée : métadonnées si elles ne sont plus en RAM, page, image
        Geste g { "Avant l'impression" };
        if (!info_cache || !info_cache->find(path)) {
            FileInfo info;
            if (open_gcode(path)) {
                for (bool start = true; !metadata_slice(start, info); start = false) {
                }
                if (info_cache) {
                    info_cache->put(path, info);
                }
            }
            ferme();
        }
        g.fige = ms() - g.debut;
        passe(modele.page_us);
        g.noms = ms() - g.debut;
        g.fige = std::max(g.fige, grande_image(path, preview_params, true));
        g.fin();
    }
    ouvre("retour à l'onglet", true);
    grille.lache();
    close_caches();
    {
        Geste g { "accueil, de retour" };
        passe(modele.page_us);
        g.noms = ms() - g.debut;
        g.fige = grande_image(path, home_params, false);
        g.fin();
        passe(2e6);
    }
    ouvre("onglet, 2e fois", false);
    grille.lache();
    close_caches();
    return 0;
}
