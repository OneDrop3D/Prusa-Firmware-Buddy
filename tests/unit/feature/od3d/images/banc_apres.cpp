/// @file
/// Banc des images de la clé, nouveau chemin (22/12) : les vrais file_list, usb_ahead, thumb_prep, thumb_source, thumb_store sur la
/// même clé, le même modèle de coût et les mêmes gestes que banc_cle.cpp. Les écrans (ScreenFiles, Thumb, ScreenHome) ne se
/// compilent pas ici : la page demande la même chose qu'eux, aux mêmes moments.
///
///     banc_apres <dossier des G-codes modèles> <fichiers> <0 neuve | 1 effacée> <Ko de tas libres>
#include "banc_commun.hpp"

#include <async_job/async_job.hpp>
#include <gui/od3d/file_list_od3d.hpp>
#include <gui/od3d/thumb_prep_od3d.hpp>
#include <gui/od3d/thumb_source_od3d.hpp>
#include <gui/od3d/thumb_store_od3d.hpp>
#include <marlin_vars.hpp>
#include <screen_home.hpp>
#include <task.h>

using namespace od3d;
using print_info::FileInfo;

// ---- La carte, autour ----

namespace {
double fond_fini_us = 0; ///< fin de la tranche en cours
double ecrit_jusqua_us = 0; ///< elle écrit en mémoire externe : thumb_prep::busy()
double prochain_loop_us = 0; ///< GUI_event_t::LOOP, toutes les 100 ms (GUI_DELAY_LOOP)
bool tas_montre = false;
} // namespace

TaskHandle_t xTaskGetCurrentTaskHandle() { return banc::en_fond_maintenant ? &ecrit_jusqua_us : &fond_fini_us; }
void gui_reset_loop_timer() { prochain_loop_us = 0; }

bool AsyncJob::is_active() const { return banc::horloge_us < fond_fini_us; }
void AsyncJob::issue(const std::function<void(AsyncJobExecutionControl &)> &f) {
    if (is_active()) {
        rate("un travail remplace celui qui tourne");
    }
    const double debut = banc::horloge_us;
    const Comptes avant = comptes;
    AsyncJobExecutionControl control;
    banc::en_fond_maintenant = true;
    f(control);
    banc::en_fond_maintenant = false;
    fond_fini_us = banc::horloge_us;
    const Comptes fait = comptes - avant;
    if (fait.demandes) {
        banc::fond_cle_us = fond_fini_us;
    }
    if (fait.effaces || fait.flash_ecrits) {
        ecrit_jusqua_us = fond_fini_us;
        ecriture_max = std::max(ecriture_max, (fond_fini_us - debut) / 1000);
    }
    banc::horloge_us = debut; // l'interface n'attend pas
}

/// Dessin d'une image gardée (thumb_draw_od3d.cpp) : décodée pour de vrai, sans écran
bool od3d::draw_thumb(AbstractByteReader &kept, Rect16 at, uint16_t grey_rows, uint16_t first, uint16_t rows) {
    ThumbPainter painter(kept, COLOR_BLACK, grey_rows);
    if (!painter.open(at.Width(), at.Height())) {
        return false;
    }
    std::vector<uint8_t> ligne(at.Width() * 3);
    for (int y = 0; y < first + int(rows ? int(rows) : int(at.Height())); ++y) {
        if (!painter.row(ligne.data())) {
            return false;
        }
    }
    passe(double(at.Width()) * at.Height() * modele.pixel_ecran_us);
    return true;
}

bool screen_home_data_t::find_latest_gcode(char *, int) { rate("find_latest_gcode : la liste suffit ici"); }

namespace {

// ---- L'écran montré ----

constexpr uint16_t larges[] = { 104, 156, 176 }, hauts[] = { 57, 86, 97 };

struct Fichier {
    std::string path;
    uint32_t time = 0, size = 0;
    ThumbSize taille = ThumbSize::grid;
    bool dossier = false;
    thumb_store::State etat = thumb_store::State::absent;
    FileInfo info;
    bool avant = false; ///< « Avant l'impression » : 62 × 34, réduite au dessin

    uint32_t key() const { return CLE(path.c_str(), time, size); }
    void regarde() { etat = thumb_store::state(key(), time, taille, &info); } // Thumb::look
    void dessine() { // Thumb::paint
        const uint16_t w = avant ? 62 : larges[int(taille)], h = avant ? 34 : hauts[int(taille)];
        if (etat == thumb_store::State::ready && !thumb_store::draw(key(), time, taille, Rect16(0, 0, w, h))) {
            rate("image gardée illisible");
        }
    }
};

Fichier fichier(const file_list::Item &item, ThumbSize taille) {
    return { .path = std::string("/usb/") + item.canonical, .time = item.time, .size = item.size, .taille = taille, .dossier = item.folder };
}

struct Page { // ScreenFiles, ScreenHome, ScreenPreview : les images d'un écran
    std::vector<Fichier> images; ///< à l'écran
    std::vector<Fichier> suite; ///< la page suivante, demandée d'avance
    uint32_t vu = 0;
    bool demande = false;

    bool complete() const {
        return std::ranges::none_of(images, [](const Fichier &f) { return f.etat == thumb_store::State::absent; });
    }
    void montre() { // show_file(), puis le flux de la page
        vu = thumb_prep::changes();
        for (Fichier &f : images) {
            f.regarde();
        }
        demande = false;
        passe(modele.page_us);
        for (Fichier &f : images) {
            f.dessine();
        }
    }
    void loop() { // want_images(), refresh_images()
        if (!demande) {
            demande = true;
            std::vector<thumb_prep::Want> wants;
            for (const auto *liste : { &images, &suite }) {
                for (const Fichier &f : *liste) {
                    if (wants.size() < 8 && (liste == &suite || f.etat == thumb_store::State::absent)) {
                        wants.push_back(WANT(f));
                    }
                }
            }
            thumb_prep::want(wants);
        }
        if (vu == thumb_prep::changes() || banc::horloge_us < ecrit_jusqua_us) {
            return;
        }
        vu = thumb_prep::changes();
        for (Fichier &f : images) {
            if (f.etat == thumb_store::State::absent) {
                f.regarde();
                if (f.etat != thumb_store::State::absent) {
                    passe(modele.carte_us);
                    f.dessine();
                }
            }
        }
    }
};

double fige_ms = 0; ///< la plus longue attente de l'interface, hors dessin d'une page

void tour(Page *page) {
    passe(modele.tour_us);
    const double debut = banc::horloge_us;
    thumb_prep::gui_step();
    if (page && banc::horloge_us >= prochain_loop_us) {
        prochain_loop_us = banc::horloge_us + 100'000;
        page->loop();
    }
    fige_ms = std::max(fige_ms, (banc::horloge_us - debut) / 1000);
}

template <class F>
bool jusqua(Page *page, double max_ms, const F &fini) {
    for (const double fin = ms() + max_ms; !fini();) {
        if (ms() > fin) {
            return false;
        }
        tour(page);
    }
    return true;
}

bool liste_prete() { return file_list::state() == file_list::State::ready; }

Page grille(int first) {
    Page p;
    for (int i = first; i < first + 8; ++i) {
        if (const auto item = file_list::at(i)) {
            (i < first + 4 ? p.images : p.suite).push_back(fichier(*item, ThumbSize::grid));
        }
    }
    return p;
}

int pretes(int n, bool grandes) { ///< fichiers dont les images sont gardées, parmi les n premiers
    int prets = 0;
    for (int i = 0; i < n; ++i) {
        if (const auto item = file_list::at(i)) {
            const Comptes c = comptes;
            const double t = banc::horloge_us; // regarder ne coûte rien ici : ce n'est pas un geste
            Fichier f = fichier(*item, grandes ? ThumbSize::home : ThumbSize::grid);
            f.regarde();
            prets += f.etat != thumb_store::State::absent;
            comptes = c;
            banc::horloge_us = t;
        }
    }
    return prets;
}

/// Un geste qui montre une page : noms dès le premier dessin, puis ses images
void ouvre(const char *nom, const std::function<Page()> &page, Page &montree) {
    Geste g { nom };
    fige_ms = 0;
    if (!jusqua(nullptr, 20'000, liste_prete)) {
        printf("%s|0|0|0|0|0|0|0|0|0|0|0\n", nom); // pas de liste : pas assez de tas
        return;
    }
    const double debut = ms();
    montree = page();
    montree.montre();
    fige_ms = std::max(fige_ms, ms() - debut - modele.page_us / 1000);
    g.noms = ms() - g.debut;
    prochain_loop_us = banc::horloge_us;
    const bool ok = jusqua(&montree, 60'000, [&] { return montree.complete(); });
    g.fige = fige_ms;
    g.fin(ok);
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
    const int n = atoi(argv[2]), tas = atoi(argv[4]) * 1024;
    fabrique(n, atoi(argv[3]) != 0);
    banc::flash_neuve();
    banc::tas_total = banc::tas_pris + tas;
    banc::tas_pris_max = banc::tas_pris;
    const size_t tas_avant = banc::tas_pris;
    Page page;
    const auto apercu = [](int i) {
        Page p;
        p.images.push_back(fichier(*file_list::at(i), ThumbSize::grid));
        p.images[0].avant = true;
        return p;
    };
    const auto accueil = [] {
        Page p;
        p.images.push_back(fichier(*file_list::at(0), ThumbSize::home));
        return p;
    };

    if (getenv("BANC_PLEIN")) { // 96 autres fichiers déjà gardés, plus anciens
        while (thumb_store::tidy()) {
        }
        const FileInfo info {};
        std::vector<std::byte> image(3500, std::byte { 1 });
        for (uint32_t i = 0; i < 96; ++i) {
            for (const FileInfo *p : { &info, static_cast<const FileInfo *>(nullptr) }) {
                thumb_store::Writer w;
                const bool ok = w.open(i + 1, i + 1, p, {}) == thumb_store::Writer::Open::ok && w.write(image) && (p || w.write(image)) && w.commit();
                if (!ok) {
                    printf("fichier %u, errno %d\n", i, errno);
                    rate("mémoire externe : remplissage");
                }
            }
        }
    }
    if (getenv("BANC_ARRET")) { // un départ d'impression demandé à n'importe quel moment de la préparation
        double pire = 0, pire_ouverture = 0;
        for (int essai = 0; essai < 60; ++essai) {
            marlin_vars().print_state = marlin_server::State::Idle;
            if (!jusqua(nullptr, 20'000, liste_prete)) {
                rate("liste");
            }
            for (int i = 0; i < 7 + essai * 3; ++i) {
                tour(nullptr);
            }
            marlin_vars().print_state = marlin_server::State::PrintPreviewInit;
            pire_ouverture = std::max(pire_ouverture, (std::max(fond_fini_us, banc::fond_cle_us) - banc::horloge_us) / 1000); // Marlin attend la tranche
            fige_ms = 0;
            for (int i = 0; i < 1000; ++i) {
                tour(nullptr);
            }
            pire = std::max(pire, fige_ms);
        }
        printf("arrêt : interface figée %.0f ms au pire, un départ attend la tâche de fond ou la clé %.0f ms au pire\n", pire, pire_ouverture);
        return 0;
    }
    if (getenv("BANC_IMPATIENT")) { // la clé vient d'être branchée, l'onglet est ouvert aussitôt
        ouvre("onglet ouvert dès la clé branchée", [] { return grille(0); }, page);
        ouvre("puis une rangée plus bas, aussitôt", [] { return grille(2); }, page);
        ouvre("puis « Avant l'impression »", [&] { return apercu(2); }, page);
    } else {
        { // clé branchée, accueil affiché
            Geste g { "clé branchée → liste, puis image de l'accueil" };
            fige_ms = 0;
            if (!jusqua(nullptr, 20'000, liste_prete)) {
                rate("liste jamais prête (tas)");
            }
            g.noms = ms() - g.debut;
            page = accueil();
            page.montre();
            const bool ok = jusqua(&page, 60'000, [&] { return page.complete(); });
            g.fige = fige_ms;
            g.fin(ok);

            Geste p { "clé branchée → 1re page prête", g.debut, 0, 0, g.avant, 0 };
            const bool page_ok = jusqua(&page, 120'000, [&] { return pretes(4, false) >= std::min(n, 4); });
            p.fige = fige_ms;
            p.fin(page_ok);
            const int gardes = file_list::kept(); // 24, ou 8 si le tas est serré
            Geste t { "clé branchée → tous les fichiers de la liste prêts", g.debut, 0, 0, g.avant, 0 };
            const bool tout_ok = jusqua(&page, 300'000, [&] { return pretes(gardes, false) == gardes && pretes(gardes, true) == gardes; });
            t.fige = fige_ms;
            gardees = pretes(gardes, false) + pretes(gardes, true);
            t.fin(tout_ok);
        }
        ouvre("onglet", [] { return grille(0); }, page);
        ouvre("défiler d'une rangée", [] { return grille(2); }, page);
        ouvre("Avant l'impression", [&] { return apercu(0); }, page);
        ouvre("retour à l'onglet", [] { return grille(0); }, page);
        ouvre("accueil, de retour", accueil, page);
        ouvre("onglet, 2e fois", [] { return grille(0); }, page);
    }
    thumb_prep::want({});
    fprintf(stderr, "tas pris au plus : %zu o, gardé à la fin : %zu o\n", banc::tas_pris_max - tas_avant, banc::tas_pris - tas_avant);
    return 0;
}
