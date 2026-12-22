/// @file
#include "folder_page_od3d.hpp"

#include "layout_od3d.hpp"
#include "perf_od3d.hpp"

#include <buddy/usb_ahead_od3d.hpp>
#include <marlin_vars.hpp>
#include <timing.h>

#include <algorithm>
#include <cstring>

namespace od3d {

namespace {

    constexpr auto by_date = FileSort::SortPolicy::BY_CRMOD_DATETIME;
    constexpr uint32_t slice_us = 5000;

    // Hors de l'écran, dont la place est comptée ; gardée tant que la grille est dans la pile des écrans (P-05)
    file_list::Window::Ptr window;
    uint16_t window_mount = 0; ///< montage de la clé lue dans window
    uint32_t window_changes = 0; ///< file_list::usb_changes() à sa lecture
    bool window_busy = false;
    uint32_t window_start_ms = 0;
    std::optional<usb_ahead::Scope> window_ahead; ///< le temps d'une lecture

    void start_window() {
        window_start_ms = ticks_ms();
        window_ahead.emplace();
        window_busy = true;
    }

    /// Début d'une page pleine qui contient wanted, comme LazyDirView
    int start_of(int total, int wanted) {
        return std::min(wanted, std::max(total - FolderPage::places - 1, -1));
    }

} // namespace

void FolderPage::release() {
    window_ahead.reset();
    window_busy = false;
    window.reset();
}

void FolderPage::take_window() {
    release();
    window = file_list::Window::take(24, file_list::heap_reserve, 8, file_list::few_reserve); // 24 entrées : une lecture toutes les 10 rangées
    window_changes = file_list::usb_changes();
}

void FolderPage::from_list(LazyDirViewBase &to, int start) const {
    to.restore(dir, by_date, file_list::total() + 1, start);
    for (int i = 0; i < to.WindowSize(); ++i) {
        if (const auto item = file_list::at(start + i)) {
            to.put(i, file_list::entry(*item));
        }
    }
}

void FolderPage::show_none() {
    view.restore(dir, by_date, 1, -1);
}

bool FolderPage::busy() const {
    return window_busy;
}

bool FolderPage::listed() const {
    return strcmp(dir, "/usb") == 0 && file_list::state() == file_list::State::ready;
}

int FolderPage::total() const {
    return listed() ? file_list::total() + 1 : window ? window->TotalFilesCount()
                                                      : view.TotalFilesCount();
}

FolderPage::State FolderPage::open(const char *new_dir, bool reuse) {
    dir = new_dir;
    if (!reuse || window_busy || window_mount != file_list::usb_mount() || window_changes != file_list::usb_changes()) {
        release();
    }
    show_none(); // jamais les entrées d'un autre dossier
    if (!marlin_vars().media_inserted) {
        return State::ready;
    }
    if (strcmp(dir, "/usb") == 0) {
        // Déjà lue le plus souvent ; d'avant un envoi : montrée, et relue ensuite
        const bool more = file_list::read_for(file_list::first_draw_ms);
        switch (file_list::state()) {
        case file_list::State::ready:
        case file_list::State::no_usb:
            return State::ready;
        case file_list::State::error:
            return State::unreadable;
        case file_list::State::reading:
            break;
        }
        if (more) {
            return State::reading;
        }
    } else {
        if (window) {
            return State::ready;
        }
        take_window();
        if (window) {
            start_window();
            window->begin(dir, by_date);
            window_mount = file_list::usb_mount(); // après l'ouverture : elle monte la clé
            Step step;
            do {
                step = read();
            } while (step == Step::more && ticks_diff(ticks_ms(), window_start_ms) < file_list::first_draw_ms);
            return step == Step::more ? State::reading : step == Step::done ? State::ready
                                                                            : State::unreadable;
        }
    }
    // Tas serré, ou envoi en cours : la page seule, lue d'un bloc
    const usb_ahead::Scope ahead;
    view.begin(dir, by_date);
    Step step;
    while ((step = view.step()) == Step::more) {
    }
    return step == Step::done ? State::ready : State::unreadable;
}

FolderPage::Step FolderPage::read() {
    const uint32_t start_us = ticks_us();
    const usb_ahead::Slice slice(slice_us);
    Step step;
    do {
        step = window->step();
    } while (step == Step::more && ticks_us() - start_us < slice_us);
    if (step == Step::more) {
        return step;
    }
    perf::note(perf::Step::folder, window_start_ms, uint32_t(ticks_diff(ticks_ms(), window_start_ms)) * 1000, {});
    if (step == Step::error) {
        release();
    } else {
        window_ahead.reset();
        window_busy = false;
    }
    return step;
}

bool FolderPage::show(int wanted) {
    const bool list = listed();
    const int count = total();
    const int start = start_of(count, wanted);
    if (list && std::min(start + places, count - 1) <= file_list::kept()) {
        from_list(view, start);
        return true;
    }
    if (list && !window) {
        take_window();
        if (window) {
            window_mount = file_list::usb_mount();
            if (const int skip = file_list::kept() - window->WindowSize(); skip >= 0) {
                from_list(*window, skip); // elle continue la liste : une lecture au lieu de deux
            } else {
                start_window();
                window->begin(dir, by_date);
            }
        } else if (view.TotalFilesCount() != count) {
            from_list(view, file_list::kept() - places);
        }
    }
    if (window_busy) {
        return false;
    }
    if (!window) {
        const usb_ahead::Scope ahead;
        view.set_window_offset(start); // tas serré : relu d'un bloc
        return true;
    }
    // Le compte de la fenêtre : elle a pu être lue après la liste, qui se relit à son tour
    const int read = window->TotalFilesCount();
    const int from = window->window_offset(), at = start_of(read, wanted);
    if (const int target = grid::window_start(read, window->WindowSize(), from, at, places); target != from) {
        start_window();
        window->begin_move(target - from);
        return false;
    }
    view.restore(dir, by_date, read, at);
    for (int i = 0; i < view.VisibleFilesCount(); ++i) {
        view.put(i, window->entry_at(at - from + i));
    }
    return true;
}

std::optional<FileSort::EntryRef> FolderPage::entry(int n) const {
    if (n < 0 || n > total() - 2) {
        return std::nullopt;
    }
    if (const int i = n - view.window_offset(); i >= 0 && i < view.VisibleFilesCount()) {
        return view.entry_at(i);
    }
    if (listed() && n < file_list::kept()) {
        return file_list::entry(*file_list::at(n));
    }
    if (window && !window_busy) {
        if (const int i = n - window->window_offset(); i >= 0 && i < window->VisibleFilesCount()) {
            return window->entry_at(i);
        }
    }
    return std::nullopt;
}

} // namespace od3d
