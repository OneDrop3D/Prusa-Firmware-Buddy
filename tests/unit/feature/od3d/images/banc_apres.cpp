/// @file
/// Banc des images de la clé, nouveau chemin (22/12) : les vrais file_list, usb_ahead, thumb_prep, thumb_source, thumb_store sur la
/// même clé, le même modèle de coût et les mêmes gestes que banc_cle.cpp. Les écrans (ScreenFiles, Thumb, ScreenHome) ne se
/// compilent pas ici : la page demande la même chose qu'eux, aux mêmes moments.
///
///     banc_apres <dossier des G-codes modèles> <fichiers> <0 neuve | 1 effacée> <Ko de tas libres>
#include "banc_commun.hpp"

#include <async_job/async_job.hpp>
#include <gui/od3d/file_list_od3d.hpp>
#include <gui/od3d/folder_page_od3d.hpp>
#include <gui/od3d/layout_od3d.hpp>
#include <gui/od3d/thumb_prep_od3d.hpp>
#include <gui/od3d/thumb_source_od3d.hpp>
#include <gui/od3d/thumb_store_od3d.hpp>
#include <marlin_vars.hpp>
#include <task.h>
#include <unistd.h>
#include <transfers/changed_path.hpp>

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

    virtual ~Page() = default;
    virtual bool complete() const { return regardees(); }
    bool regardees() const {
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
    virtual void loop() { // want_images(), refresh_images()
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
double page_dessinee_us = 0;

void tour(Page *page) {
    passe(modele.tour_us);
    const double debut = banc::horloge_us;
    page_dessinee_us = 0;
    thumb_prep::gui_step();
    if (page && banc::horloge_us >= prochain_loop_us) {
        prochain_loop_us = banc::horloge_us + 100'000;
        page->loop();
    }
    fige_ms = std::max(fige_ms, (banc::horloge_us - debut - page_dessinee_us) / 1000);
    if (banc::verrous_pris) {
        rate("un verrou (FatFs, LittleFS) n'est pas rendu à la fin d'un tour");
    }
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

<<<<<<< HEAD
/// ScreenFiles : la vraie FolderPage, menée comme load(), show_aim(), fill(), follow_folder() et scroll_to()
struct Grille : Page {
    FolderPage folder;
    int first = 0, vise = -1;
    bool lecture = false;
    uint32_t liste_vue = 0;
    double noms_ms = 0; ///< premier dessin avec les noms

    bool complete() const override { return !lecture && vise < 0 && regardees(); }
=======
/// ScreenFiles : la vraie FolderPage, menée comme load(), fill(), show_aim(), follow_folder() et scroll_to()
struct Grille : Page {
    FolderPage folder;
    int first = 0, vise = -1;
    bool attente = false; ///< « Chargement » à l'écran
    uint32_t liste_vue = 0;
    double noms_ms = 0; ///< premier dessin avec les noms

    bool complete() const override { return !attente && vise < 0 && regardees(); }
>>>>>>> od3d/ui-i4

    void load(bool retour) {
        folder.open("/usb", retour);
        liste_vue = file_list::version();
        vise = vise < 0 ? first : vise;
<<<<<<< HEAD
        if (!montre_visee()) {
            lecture = true;
=======
        if (!montre_vise()) {
            attente = true;
>>>>>>> od3d/ui-i4
            first = 0;
            fill();
        }
    }

<<<<<<< HEAD
    bool montre_visee() { // show_aim()
        const auto etat = folder.state();
        if (etat == FolderPage::State::ready) {
            vise = grid::clamp_first(folder.total() - 1, 2, 2, vise);
            if (folder.show(vise)) {
                first = std::exchange(vise, -1);
                lecture = false;
=======
    bool montre_vise() {
        if (folder.state() == FolderPage::State::ready) {
            vise = grid::clamp_first(folder.total() - 1, 2, 2, vise);
            if (folder.show(vise)) {
                first = std::exchange(vise, -1);
                attente = false;
>>>>>>> od3d/ui-i4
                fill();
                return true;
            }
        }
<<<<<<< HEAD
        if (etat != FolderPage::State::unreadable) {
            gui_reset_loop_timer();
        }
=======
        gui_reset_loop_timer();
>>>>>>> od3d/ui-i4
        return false;
    }

    void fill() {
        images.clear();
        suite.clear();
        const auto &page = folder.page();
        for (int i = first - page.window_offset(); i >= 0 && i < page.VisibleFilesCount() && images.size() < 4; ++i) {
            const auto e = page.entry_at(i);
            if (e.is_valid() && strcmp(e.canonical, "..") != 0) {
                images.push_back(de(e));
            }
        }
        for (int i = first + 4; i < first + 8; ++i) {
            if (const auto e = folder.entry(i)) {
                suite.push_back(de(*e));
            }
        }
        montre();
<<<<<<< HEAD
        if (!lecture && !noms_ms) {
=======
        if (!attente && !noms_ms) {
>>>>>>> od3d/ui-i4
            noms_ms = ms();
        }
        fige_ms_hors_page();
    }

    void defile(int de_combien) {
        noms_ms = 0;
        const int vers = grid::clamp_first(folder.page().TotalFilesCount() - 1, 2, 2, first + de_combien);
        if (!folder.show(vers)) {
            vise = vers;
            gui_reset_loop_timer();
            return;
        }
        first = vers;
        fill();
    }

<<<<<<< HEAD
    void loop() override { // follow_folder(), puis refresh_images()
        file_list::want();
        if (file_list::version() != liste_vue) {
            load(false);
        } else if (vise >= 0) {
            montre_visee();
        } else {
            Page::loop();
=======
    void loop() override {
        file_list::want();
        if (file_list::version() != liste_vue) {
            load(false);
        } else if (vise < 0) {
            Page::loop();
        } else if (!attente && folder.failed()) {
            rate("dossier illisible");
        } else {
            montre_vise();
>>>>>>> od3d/ui-i4
        }
    }

    static Fichier de(const FileSort::EntryRef &e) {
        return { .path = std::string("/usb/") + e.canonical, .time = uint32_t(e.time), .size = e.size, .dossier = e.type == FileSort::EntryType::DIR };
    }
    static void fige_ms_hors_page() { page_dessinee_us += modele.page_us; }
};

int pretes(int n, bool grandes) { ///< fichiers dont les images sont gardées, parmi les n premiers
    static uint32_t vus[2] = { ~0u, ~0u }; // regardés seulement quand un fichier de plus est fini
    static int demandes[2], comptes_prets[2];
    if (vus[grandes] == thumb_prep::changes() && demandes[grandes] == n) {
        return comptes_prets[grandes];
    }
    vus[grandes] = thumb_prep::changes();
    demandes[grandes] = n;
    int &prets = comptes_prets[grandes] = 0;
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

/// Un geste qui montre une page simple : ses noms au premier dessin, puis ses images
void ouvre(const char *nom, const std::function<Page()> &page) {
    Geste g { nom };
    fige_ms = 0;
    Page montree = page();
    montree.montre();
    fige_ms = ms() - g.debut - modele.page_us / 1000;
    g.noms = ms() - g.debut;
    prochain_loop_us = banc::horloge_us;
    const bool ok = jusqua(&montree, 60'000, [&] { return montree.complete(); });
    g.fige = fige_ms;
    g.fin(ok);
}

/// Un geste sur la grille
void sur_grille(const char *nom, Grille &grille, const std::function<void()> &geste) {
    Geste g { nom };
    page_dessinee_us = grille.noms_ms = 0;
    geste();
    fige_ms = ms() - g.debut - page_dessinee_us / 1000;
    const bool ok = jusqua(&grille, 60'000, [&] { return grille.complete(); });
    g.noms = grille.noms_ms - g.debut;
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
    alarm(60); // une boucle sans fin se voit
    lit_modeles(argv[1]);
    const int n = atoi(argv[2]), tas = atoi(argv[4]) * 1024;
    fabrique(n, atoi(argv[3]) != 0);
    banc::flash_neuve();
    banc::tas_total = banc::tas_pris + tas;
    banc::tas_pris_max = banc::tas_pris;
    const size_t tas_avant = banc::tas_pris;
    banc::cle_interdite = getenv("BANC_STRICT") != nullptr; // l'interface ne lit jamais la clé, même au branchement (R2)
    std::string dernier; ///< celui de l'accueil
    uint32_t date = 0, octets = 0;
    const auto apercu = [&] { // « Avant l'impression » du dernier fichier
        Page p;
        p.images.push_back({ .path = dernier, .time = date, .size = octets, .avant = true });
        return p;
    };
    const auto accueil = [&] {
        Page p;
        p.images.push_back({ .path = dernier, .time = date, .size = octets, .taille = ThumbSize::home });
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
            if (getenv("BANC_ENVOI")) { // ou un fichier arrivé par le réseau : la liste se relit pendant une préparation
                transfers::ChangedPath::instance.changed_path("/usb/x.bgcode", transfers::ChangedPath::Type::File, transfers::ChangedPath::Incident::Created);
            } else {
                marlin_vars().print_state = marlin_server::State::PrintPreviewInit;
            }
            pire_ouverture = std::max(pire_ouverture, (std::max(fond_fini_us, banc::fond_cle_us) - banc::horloge_us) / 1000); // Marlin attend la tranche
            fige_ms = 0;
            for (int i = 0; i < 1000; ++i) {
                tour(nullptr);
            }
            pire = std::max(pire, fige_ms);
        }
        if (getenv("BANC_ENVOI")) {
            printf("fichier reçu pendant une préparation : interface figée %.0f ms au pire\n", pire);
            return 0;
        }
        printf("arrêt : interface figée %.0f ms au pire, un départ attend la tâche de fond ou la clé %.0f ms au pire\n", pire, pire_ouverture);
        return 0;
    }
    const auto cherche_dernier = [&] { // ScreenHome::refresh_file
        if (!jusqua(nullptr, 20'000, liste_prete)) {
            rate("liste jamais prête");
        }
        std::array<char, 256> path, nom;
        const double debut = ms();
        if (!file_list::latest(path, nom)) {
            rate("dernier fichier introuvable");
        }
        dernier = path.data();
        if (const auto item = file_list::find(path.data())) {
            date = item->time, octets = item->size;
        } else {
            struct stat st;
            ::stat(path.data(), &st);
            date = uint32_t(st.st_mtime), octets = uint32_t(st.st_size);
        }
        fige_ms = std::max(fige_ms, ms() - debut);
    };
    {
        Grille grille;
        if (getenv("BANC_IMPATIENT")) { // la clé vient d'être branchée, l'onglet est ouvert aussitôt
            sur_grille("onglet ouvert dès la clé branchée", grille, [&] { grille.load(false); });
            sur_grille("puis une rangée plus bas, aussitôt", grille, [&] { grille.defile(2); });
        } else {
            { // clé branchée, accueil affiché
                Geste g { "clé branchée → nom, puis image de l'accueil" };
                fige_ms = 0;
                cherche_dernier();
                g.noms = ms() - g.debut;
                Page page = accueil();
                page.montre();
                const bool ok = jusqua(&page, 60'000, [&] { return page.complete(); });
                g.fige = fige_ms;
                g.fin(ok);
                if (file_list::kept()) {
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
                } else {
                    jusqua(&page, 30'000, [] { return false; });
                }
            }
            sur_grille("onglet, 1re fois", grille, [&] { grille.load(false); });
            sur_grille("défiler d'une rangée", grille, [&] { grille.defile(2); });
            grille.first = 0;
            ouvre("Avant l'impression", apercu);
            sur_grille("retour à l'onglet", grille, [&] { grille.load(true); });
            FolderPage::release();
            ouvre("accueil, de retour", accueil);
            sur_grille("onglet, 2e fois", grille, [&] { grille.load(false); });
            if (n > 24) {
                sur_grille("défiler loin, au-delà de la liste", grille, [&] { grille.defile(28); });
            }
        }
    }
    FolderPage::release();
    thumb_prep::want({});
    fprintf(stderr, "tas pris au plus : %zu o, gardé à la fin : %zu o\n", banc::tas_pris_max - tas_avant, banc::tas_pris - tas_avant);
    return 0;
}
