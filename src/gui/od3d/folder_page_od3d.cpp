/// @file
#include "folder_page_od3d.hpp"

#include "layout_od3d.hpp"

#include <marlin_vars.hpp>

#include <algorithm>
#include <cstring>

namespace od3d {

namespace {

    constexpr auto by_date = FileSort::SortPolicy::BY_CRMOD_DATETIME;

    /// Début d'une page pleine qui contient wanted, comme LazyDirView
    int start_of(int total, int wanted) {
        return std::min(wanted, std::max(total - FolderPage::places - 1, -1));
    }

    file_list::Window::Ptr take_window() {
        return file_list::Window::take(24, file_list::heap_reserve, 8, file_list::few_reserve); // 24 entrées : une lecture toutes les 10 rangées
    }

} // namespace

void FolderPage::release() {
    file_list::page.drop();
}

bool FolderPage::root() const {
    return strcmp(dir, "/usb") == 0;
}

bool FolderPage::listed() const {
    return root() && file_list::state() == file_list::State::ready;
}

int FolderPage::total() const {
    const auto *const window = file_list::page.window();
    return listed() ? file_list::total() + 1 : window && !root() ? window->TotalFilesCount()
                                                                 : view.TotalFilesCount();
}

void FolderPage::from_list(LazyDirViewBase &to, int start) const {
    to.restore(dir, by_date, file_list::total() + 1, start);
    for (int i = 0; i < to.WindowSize(); ++i) {
        if (const auto item = file_list::at(start + i)) {
            to.put(i, file_list::entry(*item));
        }
    }
}

bool FolderPage::read_folder() {
    if (!file_list::page.put(take_window()) || !file_list::page.window()) {
        return false;
    }
    file_list::page.window()->begin(dir, by_date);
    file_list::page.queue();
    return true;
}

void FolderPage::open(const char *new_dir, bool reuse) {
    dir = new_dir;
    const file_list::Reading &read = file_list::page;
    if (!reuse || !read.window() || read.failed() || read.mount() != file_list::usb_mount() || read.changes() != file_list::usb_changes()) {
        release();
    }
    view.restore(dir, by_date, 1, -1);
    file_list::want();
}

FolderPage::State FolderPage::state() {
    file_list::want();
    if (!marlin_vars().media_inserted) {
        return State::ready; // « Insérez une clé USB »
    }
    if (root()) {
        switch (file_list::state()) {
        case file_list::State::ready:
        case file_list::State::no_usb:
            return State::ready;
        case file_list::State::reading:
            return State::reading;
        case file_list::State::error:
            break;
        }
        return State::unreadable;
    }
    if (file_list::page.busy()) {
        return State::reading;
    }
    if (file_list::page.failed()) {
        return State::unreadable;
    }
    if (file_list::page.window()) {
        return State::ready;
    }
    read_folder();
    return State::reading;
}

bool FolderPage::show(int wanted) {
    const bool list = listed();
    const int count = total();
    const int start = start_of(count, wanted);
    if (list && std::min(start + places, count - 1) <= file_list::kept()) {
        from_list(view, start);
        return true;
    }
    file_list::want();
    if (!marlin_vars().media_inserted) {
        return true;
    }
    if (file_list::page.busy()) {
        return false;
    }
    if (file_list::page.failed()) {
        release(); // un nouvel essai
    }
    if (!file_list::page.window()) {
        if (!list) {
            read_folder();
            return false;
        }
        if (!file_list::page.put(take_window()) || !file_list::page.window()) {
            return false;
        }
        file_list::Window &window = *file_list::page.window();
        if (const int skip = file_list::kept() - window.WindowSize(); skip >= 0) {
            from_list(window, skip); // elle continue la liste : une lecture au lieu de deux
        } else {
            window.begin(dir, by_date);
            file_list::page.queue();
            return false;
        }
    }
    file_list::Window &window = *file_list::page.window();
    // Le compte de la fenêtre : elle a pu être lue après la liste, qui se relit à son tour
    const int read = window.TotalFilesCount();
    const int from = window.window_offset(), at = start_of(read, wanted);
    if (const int target = grid::window_start(read, window.WindowSize(), from, at, places); target != from) {
        window.begin_move(target - from);
        file_list::page.queue();
        return false;
    }
    view.restore(dir, by_date, read, at);
    for (int i = 0; i < view.VisibleFilesCount(); ++i) {
        view.put(i, window.entry_at(at - from + i));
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
    if (const auto *const window = file_list::page.window()) {
        if (const int i = n - window->window_offset(); i >= 0 && i < window->VisibleFilesCount()) {
            return window->entry_at(i);
        }
    }
    return std::nullopt;
}

} // namespace od3d
