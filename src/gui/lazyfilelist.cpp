#include "lazyfilelist.hpp"
#include <bsod/bsod.h>
#include <errno.h>

namespace {

using Entry = LazyDirViewBase::Entry;
using EntryRef = LazyDirViewBase::EntryRef;
using Index = LazyDirViewBase::Index;

void rotate_left(Index *begin, Index *end, int amount) {
    std::rotate(begin, begin + amount, end);
}

void rotate_right(Index *begin, Index *end, int amount) {
    std::rotate(std::reverse_iterator(end), std::reverse_iterator(end) + amount, std::reverse_iterator(begin));
}

/// Inserts the $item into the range [$insert_range_begin, $insert_range_end) so that it is kept sorted by $less.
/// The range is expanded ($insert_range_end is increased) when inserting the items until $insert_range_end == $full_insert_range_end.
/// After fully expanded, the function basically upkeeps top $n (full_insert_range_end - insert_range_begin) of the sorted range
void insert_item(Index *insert_range_begin, Index *&insert_range_end, Index *full_insert_range_end, Entry *items, const EntryRef &item, FileSort::LessFunc less) {
    // Determine by binary search where we should insert the item
    uint8_t *it = std::lower_bound(insert_range_begin, insert_range_end, item, [&](Index a, const EntryRef &entry) { return less(items[a], entry); });

    // Outside of the full insert range (the final is correct) -> throw away
    if (it == full_insert_range_end) {
        return;
    }

    // Expand the working insert range
    if (insert_range_end < full_insert_range_end) {
        insert_range_end++;
    }

    // Make space for the inserted item
    rotate_right(it, insert_range_end, 1);

    items[*it].CopyFrom(item);
}

} // namespace

void LazyDirViewBase::Clear() {
    totalFiles = 0;
    windowStartingFrom = 0;

    for (auto i = 0; i < window_size; i++) {
        files_data[i].Clear();
        indices_data[i] = i;
    }
}

void LazyDirViewBase::ChangeDirectory(const char *p, SortPolicy sp, const char *firstDirEntry) {
    begin(p, sp, firstDirEntry);
    while (step() == Step::more) {
    }
}

void LazyDirViewBase::restore(const char *p, SortPolicy sp, int total, int start) {
    Clear();
    scan = Scan::none;
    dir = {};
    sortPolicy = sp;
    strlcpy(canonical_path, p, sizeof(canonical_path));
    totalFiles = total;
    windowStartingFrom = start;
    if (start == -1) {
        files_data[0].SetDirUp();
    }
}

LazyDirViewBase::Step LazyDirViewBase::step(const stdext::inplace_function<void(const EntryRef &)> &each) {
    if (scan == Scan::none) {
        return Step::done;
    }

    if (!opened) {
        opened = true;
        dir = Directory { canonical_path };
    }
    errno = 0; // readdir() leaves it alone at the end of the directory
    if (dirent *entry = dir ? FileSort::find_next(dir) : nullptr) {
        const EntryRef curr(*entry, canonical_path);

        // Check if the entry isn't a link or something we don't support
        if (curr.is_valid()) {
            if (each) {
                each(curr);
            }
            const auto less = sort_policy_less[std::to_underlying(sortPolicy)];
            switch (scan) {
            case Scan::open:
                insert_open(curr);
                break;
            case Scan::up:
                insert_up(curr);
                break;
            case Scan::down:
                // Check if we're not behind (comparison-wise) the anchor item
                if (less(files_data[*(insert_range_begin - 1)], curr)) {
                    insert_item(insert_range_begin, insert_range_end, full_insert_range_end, files_data, curr, less);
                }
                break;
            case Scan::none:
                break;
            }
        }
        return Step::more;
    }

    const bool ok = dir && errno == 0;
    dir = {};

    // Fill in voids, in case files were removed somewhen during the file list existence
    if (scan != Scan::open) {
        while (insert_range_end != full_insert_range_end) {
            files_data[*insert_range_end].Clear();
            insert_range_end++;
        }
    }
    scan = Scan::none;
    return ok ? Step::done : Step::error;
}

void LazyDirViewBase::begin(const char *p, SortPolicy sp, const char *firstDirEntry) {
    Clear();

    sortPolicy = sp;
    strlcpy(canonical_path, p, sizeof(canonical_path));

    // Try to find the first dir entry
    has_first_dir_entry = [&] {
        if (!firstDirEntry || firstDirEntry[0] == 0) {
            return false;
        }

        // the filename was not found, discard the firstDirEntry and start from the beginning
        // of the directory like if firstDirEntry was nullptr
        Directory dp { canonical_path };
        if (!dp) {
            return false;
        }
        while (dirent *fno = dp.read()) {
            if (strcmp(firstDirEntry, fno->d_name) != 0) {
                continue;
            }

            // Check if the entry isn't a link or something we don't support
            const auto eref = EntryRef(*fno, canonical_path);
            if (!eref.is_valid()) {
                return false;
            }

            // windowStartsFrom will be fine tuned later during iteration over the whole dir content
            // And the dir must closed here, because the search cycle uses a different search pattern
            files_data[0].CopyFrom(eref);
            return true;
        }
        return false;
    }();

    // If not found, set the first item to be dir up
    if (!files_data[0].is_valid()) {
        files_data[0].SetDirUp(); // this is always the first (zeroth) one
    }

    // Either way, we already have one total file
    totalFiles = 1;

    // This will be adjusted in the following calculation
    windowStartingFrom = -1;

    // We use indices_data + 1 because the 0th item has already been filled
    insert_range_begin = insert_range_end = indices_data + 1;
    full_insert_range_end = indices_data + window_size;
    dir = {};
    opened = false;
    scan = Scan::open;
}

void LazyDirViewBase::insert_open(const EntryRef &curr) {
    const auto less = sort_policy_less[std::to_underlying(sortPolicy)];
    totalFiles++;

    // Check if we're <= first entry, in that case we don't add to the list, but instead increase windowStartingFrom
    // The <= is important and correct, because windowStartingFrom is initialized to -1
    if (has_first_dir_entry && !less(files_data[indices_data[0]], curr)) {
        windowStartingFrom++;
        return;
    }

    insert_item(insert_range_begin, insert_range_end, full_insert_range_end, files_data, curr, less);
}

int LazyDirViewBase::set_window_offset(int target) {
    move_window_by(target - window_offset());
    return window_offset();
}

int LazyDirViewBase::move_window_by(int amount) {
    int remaining = amount;

    while (remaining > 0) {
        int step = std::min(remaining, max_move_down_step());
        if (step == 0) {
            break;
        }
        [[maybe_unused]] const bool moved = MoveDown(step);
        debug_assert(moved);
        remaining -= step;
    }

    while (remaining < 0) {
        int step = std::min(-remaining, max_move_up_step());
        if (step == 0) {
            break;
        }
        [[maybe_unused]] const bool moved = MoveUp(step);
        debug_assert(moved);
        remaining += step;
    }

    return amount - remaining;
}

bool LazyDirViewBase::MoveUp(int amount) {
    // This function does not support moving by more whan window_size - 1, because if needs anchor_item to base sorting off.
    // For larger jumps, use move_window_by
    debug_assert(amount < window_size);

    if (amount > max_move_up_step()) {
        return false;
    }

    begin_move(-amount);
    while (step() == Step::more) {
    }
    return true;
}

bool LazyDirViewBase::MoveDown(int amount) {
    // This function does not support moving by more whan window_size - 1, because if needs anchor_item to base sorting off.
    // For larger jumps, use move_window_by
    debug_assert(amount < window_size);

    if (amount > max_move_down_step()) {
        return false; // no more files
    }

    begin_move(amount);
    while (step() == Step::more) {
    }
    return true;
}

void LazyDirViewBase::begin_move(int amount) {
    scan = Scan::none;
    dir = {};
    opened = false;
    if (const int down = std::min(amount, max_move_down_step()); down > 0) {
        begin_down(down);
    } else if (const int up = std::min(-amount, max_move_up_step()); up > 0) {
        begin_up(up);
    }
}

void LazyDirViewBase::begin_up(int amount) {
    windowStartingFrom -= amount;

    insert_range_begin = insert_range_end = indices_data;
    full_insert_range_end = indices_data + amount;

    // Shift the existing items
    rotate_right(indices_data, indices_data + window_size, amount);

    // special case - add a ".."
    if (windowStartingFrom == -1) {
        files_data[indices_data[0]].SetDirUp();

        // If we added just the "..", we don't have to iterate the directory at all
        if (amount == 1) {
            return;
        }

        // first record is fixed -> exclude from inserting
        insert_range_begin++;
        insert_range_end++;
    }

    scan = Scan::up;
}

void LazyDirViewBase::insert_up(const EntryRef &curr) {
    const auto less = sort_policy_less[std::to_underlying(sortPolicy)];

    // Check if we're not behind (comparison-wise) the anchor item
    if (!less(curr, files_data[*full_insert_range_end])) {
        return;
    }

    // Cannot use insert_item because we're actually building a tail of the list, which needs different behavior
    // Determine by binary search where we should insert the item
    Index *it = std::lower_bound(insert_range_begin, insert_range_end, curr, [&](Index a, const EntryRef &entry) { return less(files_data[a], entry); });

    // If we're trying to insert behind the full end of the sorted range, move everything to the left to make space
    if (it == full_insert_range_end) {
        rotate_left(insert_range_begin, insert_range_end, 1);
        it--;
    }

    // We're full and are trying to prepend item -> discard
    else if (insert_range_end == full_insert_range_end && it == insert_range_begin) {
        return;
    }

    // If the buffer is full, start shifting to the left
    else if (insert_range_end == full_insert_range_end) {
        rotate_left(insert_range_begin, it, 1);
        it--;
    }

    // Otherwise expand the range and move items to the right to make space
    else {
        insert_range_end++;
        rotate_right(it, insert_range_end, 1);
    }

    files_data[*it].CopyFrom(curr);
}

void LazyDirViewBase::begin_down(int amount) {
    windowStartingFrom += amount;

    full_insert_range_end = indices_data + window_size;
    insert_range_begin = insert_range_end = full_insert_range_end - amount;

    // Shift the existing items
    rotate_left(indices_data, full_insert_range_end, amount);

    scan = Scan::down;
}

int LazyDirViewBase::max_move_up_step() const {
    debug_assert(windowStartingFrom >= -1);
    const int to_top = windowStartingFrom + 1;
    return std::min(to_top, window_size - 1);
}

int LazyDirViewBase::max_move_down_step() const {
    const int to_bottom = std::max(totalFiles - window_size - windowStartingFrom - 1, 0);
    return std::min(to_bottom, window_size - 1);
}
