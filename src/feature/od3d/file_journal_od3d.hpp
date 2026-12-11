/// @file
/// OneDrop3D (08/12) : un journal de Prusa (journal::Backend, transactions protégées par un CRC, deux banques) posé sur
/// un fichier au lieu de l'EEPROM. Sans dépendance au reste du firmware : testé dans tests/unit/persistent_stores.
#pragma once

#include <journal/backend.hpp>
#include <storage_drivers/storage.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace od3d::file_journal {

/// Accès au fichier par POSIX (LittleFS derrière, sur l'imprimante). Le test qui compte les effacements de la flash le
/// remplace par une LittleFS en RAM (tests/unit/persistent_stores/od3d_file_journal_test.cpp).
struct PosixFile {
    static int open(const char *path) { return ::open(path, O_RDWR | O_CREAT, 0666); }
    static bool seek(int fd, size_t address) { return ::lseek(fd, off_t(address), SEEK_SET) == off_t(address); }
    static ssize_t read(int fd, void *data, size_t size) { return ::read(fd, data, size); }
    static ssize_t write(int fd, const void *data, size_t size) { return ::write(fd, data, size); }
    static void close(int fd) { ::close(fd); } // fsync compris
    static void unlink(const char *path) { ::unlink(path); }
};

/// Le fichier, ouvert à la demande et fermé à chaque flush() : la fermeture l'écrit d'un coup (LittleFS : tout ou rien,
/// une coupure rend la version d'avant). Le journal appelle ces fonctions sous son verrou : pas d'accès concurrent ici.
/// Sans fichier (flash externe absente), tout reste en RAM : lectures à zéro (journal vide, valeurs par défaut),
/// écritures perdues.
///
/// IMP-501 : le journal écrit un élément en six morceaux dans le désordre (CRC, données, en-tête, puis l'élément de fin).
/// LittleFS recopie le bloc du fichier, donc efface un secteur, à chaque écriture qui suit un déplacement : 5 effacements
/// par set(). Les morceaux attendent donc ici, en une plage continue de capacity octets au plus, et partent en une seule
/// écriture à flush() : 1 effacement par set(), une transaction entière comprise. capacity = 0 : l'ancien comportement
/// (le test s'en sert pour le « avant »).
template <class File, size_t capacity = 512>
class BasicFileStorage final : public configuration_store::Storage {
public:
    explicit constexpr BasicFileStorage(const char *path)
        : path(path) {}

    size_t read_bytes(size_t address, WritableBytes buffer) override {
        read_file(address, buffer);
        const size_t from = std::max(address, pending_at), to = std::min(address + buffer.size(), pending_at + pending_len);
        if (from < to) { // pas encore écrit : le tampon passe devant le fichier
            std::memcpy(buffer.data() + (from - address), pending.data() + (from - pending_at), to - from);
        }
        return buffer.size();
    }

    size_t write_bytes(size_t address, Bytes data) override {
        if (data.empty()) {
            return 0;
        }
        const size_t end = address + data.size();
        if (pending_len > 0 && std::max(end, pending_at + pending_len) - std::min(address, pending_at) > capacity) {
            write_pending(); // trop loin de la plage en attente : elle part d'abord
        }
        if (data.size() > capacity) {
            write_file(address, data);
            return data.size(); // le journal avance quoi qu'il arrive, comme avec l'EEPROM (qui ne signale rien)
        }
        if (pending_len == 0) {
            pending_at = address;
        }
        const size_t old_end = pending_at + pending_len;
        const size_t lo = std::min(address, pending_at), hi = std::max(end, old_end);
        std::memmove(pending.data() + (pending_at - lo), pending.data(), pending_len);
        // Trou entre la plage en attente et le morceau (en-tête de fin écrit après son CRC) : repris du fichier
        if (end < pending_at) {
            read_file(end, { pending.data() + (end - lo), pending_at - end });
        }
        if (address > old_end) {
            read_file(old_end, { pending.data() + (old_end - lo), address - old_end });
        }
        std::memcpy(pending.data() + (address - lo), data.data(), data.size());
        pending_at = lo;
        pending_len = hi - lo;
        return data.size();
    }

    void flush() override {
        close();
    }

    void close() {
        write_pending();
        if (fd >= 0) {
            File::close(fd);
            fd = -1;
        }
    }

    void remove() {
        pending_len = 0;
        close();
        File::unlink(path);
    }

private:
    bool open() {
        if (fd < 0) {
            fd = File::open(path);
        }
        return fd >= 0;
    }

    void read_file(size_t address, WritableBytes buffer) {
        size_t got = 0;
        if (open() && File::seek(fd, address)) {
            got = size_t(std::max<ssize_t>(File::read(fd, buffer.data(), buffer.size()), 0));
        }
        std::memset(buffer.data() + got, 0, buffer.size() - got); // après la fin du fichier : rien d'écrit
    }

    void write_file(size_t address, Bytes data) {
        if (open() && File::seek(fd, address) && File::write(fd, data.data(), data.size()) == ssize_t(data.size())) {
            bytes_written_.fetch_add(data.size(), std::memory_order_relaxed);
        }
    }

    void write_pending() {
        if (pending_len > 0) {
            write_file(pending_at, { pending.data(), pending_len });
            pending_len = 0;
        }
    }

    const char *path;
    int fd = -1;
    size_t pending_at = 0;
    size_t pending_len = 0;
    std::array<std::byte, capacity> pending {};
};

using FileStorage = BasicFileStorage<PosixFile>;

/// Migration du config_store (Backend::MigrationFunction) : les éléments de l'EEPROM qui appartiennent à store passent
/// dans sa RAM, sans toucher à son fichier ni à son verrou (au démarrage, avant les constructeurs C++)
template <class Store>
void copy_from(journal::Backend &eeprom, Store &store) {
    eeprom.read_items_for_migrations([&store](journal::Backend::ItemHeader header, std::array<std::byte, journal::Backend::MAX_ITEM_SIZE> &buffer) {
        store.load_item(header.id, { buffer.data(), header.len });
    });
}

/// Charge store depuis son fichier (ses valeurs remplacent celles de la RAM) ; le réécrit en entier s'il est neuf ou
/// abîmé, ou si copy_from() vient de remplir la RAM
template <class Store>
void open(Store &store, auto &file, bool migrated) {
    store.init();
    store.load_all();
    journal::Backend &backend = store.get_backend();
    using State = journal::Backend::JournalState;
    const State state = backend.get_journal_state();
    if (migrated || state == State::ColdStart || state == State::CorruptedBank) {
        backend.trigger_bank_migration(); // une banque neuve avec toute la RAM, son en-tête écrit en dernier
    }
    file.close();
}

/// Comme la réinitialisation d'usine de Prusa pour l'EEPROM : fichier vierge, puis seulement les éléments gardés (la
/// RAM les a encore)
template <class Store>
void reset(Store &store, auto &file, journal::ItemFlags exclude_flags) {
    file.remove();
    store.init();
    store.get_backend().load_all([](uint16_t, const Bytes &) {}, {});
    store.dump_items(exclude_flags);
    file.close();
}

} // namespace od3d::file_journal
