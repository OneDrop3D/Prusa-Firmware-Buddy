#pragma once
#include "file_sort.hpp"
#include "mutable_path.hpp"
#include <bsod/bsod.h>
#include <buddy/filename_defs.hpp>
#include <inplace_function.hpp>

class LazyDirViewBase : public FileSort {

public:
    using Index = uint8_t;

public:
    void Clear();

    /// @param windowIndex index within the window (i.e. [0 - window_size-1])
    /// @return pointer to a filename (or nullptr, if there is nothing at that index) and the type of the entry (FILE / DIR)
    std::pair<const char *, EntryType> display_name_at(size_t windowIndex) const {
        const auto &rec = files_data[indices_data[windowIndex]];
        return std::make_pair(rec.name.display(), rec.type);
    }

    /// @param windowIndex index within the window (i.e. [0 - window_size-1])
    /// @return pointer to a filename (or nullptr, if there is nothing at that index) and the type of the entry (FILE / DIR)
    std::pair<const char *, EntryType> canonical_name_at(size_t windowIndex) const {
        const auto &rec = files_data[indices_data[windowIndex]];
        return std::make_pair(rec.name.canonical(), rec.type);
    }

    /// OneDrop3D : date de l'entrée (celle de la clé), clé du cache des vignettes en flash externe
    uint64_t time_at(size_t windowIndex) const { return files_data[indices_data[windowIndex]].time; }
    uint32_t size_at(size_t windowIndex) const { return files_data[indices_data[windowIndex]].size; } ///< OneDrop3D : octets

    /// @return total number of files/entries in a directory
    int TotalFilesCount() const { return totalFiles; }

    /// @return number of visible files/entries in a directory supported by this instance
    int WindowSize() const { return window_size; }

    /// @return number of currently visible files in the window
    int VisibleFilesCount() const { return std::min(totalFiles - windowStartingFrom - 1, window_size); }

    /// Returns current window offset
    int window_offset() const { return windowStartingFrom; }

    /// Initial population of the window + sorting is a normal insert sort algorithm with one run through the directory.
    /// Much of the comparison is done in RAM while avoiding slower USB interface as much possible.
    ///
    /// Future implementation consideration for sorting policy:
    /// - compile time - making ChangeDirectory a template: +faster -more code size
    /// - run time - sort policy as a parameter: -slower +less code size
    ///
    /// @param p directory path (will be remembered inside this class)
    /// @param firstDirEntry filename to be placed at the 0th index of the window - the rest is computed accordingly - useful for restoring the view's content.
    ///                      A value of nullptr means put ".." first
    void ChangeDirectory(const char *p, SortPolicy sp = SortPolicy::BY_NAME, const char *firstDirEntry = nullptr);

    // OneDrop3D (22/12, onglet de la clé très lent) : les mêmes lectures, une entrée du dossier à la fois ; ChangeDirectory,
    // MoveUp et MoveDown les enchaînent. Entre begin() ou begin_move() et la fin, la fenêtre ne se lit pas.
    enum class Step : uint8_t {
        more,
        done,
        error, ///< le dossier ne se lit pas (jusqu'au bout) : ce n'est pas un dossier vide
    };
    // begin() (sans firstDirEntry) et begin_move() ne lisent rien : le dossier s'ouvre au premier step(), sur sa tâche.
    void begin(const char *p, SortPolicy sp, const char *firstDirEntry = nullptr);
    void begin_move(int amount); ///< vers amount, d'au plus une fenêtre moins une entrée
    /// each : appelé avec l'entrée lue, valable le temps de l'appel
    Step step(const stdext::inplace_function<void(const EntryRef &)> &each = nullptr);

    /// Fenêtre remplie sans lire le dossier (start : rang de sa première entrée, -1 : « .. », posé ici) ; ensuite put()
    void restore(const char *p, SortPolicy sp, int total, int start);
    void put(size_t windowIndex, const EntryRef &entry) { files_data[indices_data[windowIndex]].CopyFrom(entry); }
    EntryRef entry_at(size_t windowIndex) const { return files_data[indices_data[windowIndex]]; }

    /// Sets window offset to the specified position (clamped to the valid range).
    /// \returns the actual offset set
    int set_window_offset(int target);

    /// Moves the window by $amount items (>0 -> down, < -> up).
    /// Handles amounts larger than window_size and clamps to the valid offset range.
    /// \returns amount of items actually moved.
    int move_window_by(int amount);

    /// This is what a user does with the knob - moves the window up or down if the cursor is at the top end.
    /// It rotates the items downwards (to the right) and computes the new top missing entries (up to window_size - 1)
    /// by iterating through the directory's content (which is reading one or more FAT sectors).
    /// @return true if the window was actually moved (i.e. not at the very beginning of the dir)
    bool MoveUp(int amount = 1);

    /// A similar operation like MoveUp, but moves the window down by amount items.
    /// @return true if the window was actually moved
    bool MoveDown(int amount = 1);

protected:
    int window_size;

    Entry *files_data;

    /// files_data are not accessed directly, but through indices
    Index *indices_data;

    int totalFiles = 0; ///< total number of entries in the directory
    int windowStartingFrom = 0; ///< from which entry index the window starts (e.g. from the 3rd file in dir).
                                ///< intentionally int, because -1 means ".."
    char canonical_path[filename_defs::path_buffer_size]; ///< current directory path (canonical)

    SortPolicy sortPolicy; ///< sort policy set in ChangeDirectory

private:
    enum class Scan : uint8_t {
        none, ///< nothing to read
        open,
        up,
        down,
    };
    Scan scan = Scan::none;
    bool has_first_dir_entry = false;
    bool opened = false; ///< dir was opened for this scan (it may have failed)
    Directory dir; ///< open during a scan
    // Range of indices_data the scan inserts into, sorted, [begin, end) filled so far
    Index *insert_range_begin = nullptr;
    Index *insert_range_end = nullptr;
    Index *full_insert_range_end = nullptr;

    void begin_up(int amount);
    void begin_down(int amount);
    void insert_open(const EntryRef &curr);
    void insert_up(const EntryRef &curr);

    // Largest amount accepted by MoveUp() from the current position
    int max_move_up_step() const;
    // Largest amount accepted by MoveDown() from the current position
    int max_move_down_step() const;
};

/// Lazy Dir View
/// Implements a fixed size view over a directory's content.
///
/// The entries are sorted according to one of the selected policies: BY_NAME, BY_CRMOD_DATETIME
/// Sorting is always done directories-first. Directories may be also sorted by name or by their CR/MOD datetime
/// You can start from a given filename to be displayed first - support for restoring file browser's exact content when returning from One Click Print for example (for going up a directory)
/// The window may be smaller than the BUFFER_SIZE backing it (see the constructor), the extra buffer slots are then unused.
template <int BUFFER_SIZE>
class LazyDirView : public LazyDirViewBase {

public:
    explicit LazyDirView(int window_size = BUFFER_SIZE) {
        debug_assert(window_size > 0 && window_size <= BUFFER_SIZE);
        files_data = files_array.data();
        indices_data = indices_array.data();
        this->window_size = window_size;
        Clear();
    }

protected:
    std::array<Entry, BUFFER_SIZE> files_array;
    std::array<Index, BUFFER_SIZE> indices_array;
};
