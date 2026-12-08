/// @file
/// OneDrop3D (08/12) : un journal de Prusa (journal::Backend, transactions protégées par un CRC, deux banques) posé sur
/// un fichier au lieu de l'EEPROM. Sans dépendance au reste du firmware : testé dans tests/unit/persistent_stores.
#pragma once

#include <journal/backend.hpp>
#include <storage_drivers/storage.hpp>

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace od3d::file_journal {

/// Le fichier, ouvert à la demande et fermé à chaque flush() : la fermeture l'écrit d'un coup (LittleFS : tout ou rien,
/// une coupure rend la version d'avant) et aucun tampon ne reste en RAM entre deux écritures. Le journal appelle ces
/// fonctions sous son verrou : pas d'accès concurrent ici. Sans fichier (flash externe absente), tout reste en RAM :
/// lectures à zéro (journal vide, valeurs par défaut), écritures perdues.
class FileStorage final : public configuration_store::Storage {
public:
    explicit constexpr FileStorage(const char *path)
        : path(path) {}

    size_t read_bytes(size_t address, WritableBytes buffer) override {
        size_t got = 0;
        if (open() && ::lseek(fd, off_t(address), SEEK_SET) == off_t(address)) {
            got = size_t(std::max<ssize_t>(::read(fd, buffer.data(), buffer.size()), 0));
        }
        std::memset(buffer.data() + got, 0, buffer.size() - got); // après la fin du fichier : rien d'écrit
        return buffer.size();
    }

    size_t write_bytes(size_t address, Bytes data) override {
        if (open() && ::lseek(fd, off_t(address), SEEK_SET) == off_t(address) && ::write(fd, data.data(), data.size()) == ssize_t(data.size())) {
            bytes_written_.fetch_add(data.size(), std::memory_order_relaxed);
        }
        return data.size(); // le journal avance quoi qu'il arrive, comme avec l'EEPROM (qui ne signale rien)
    }

    void flush() override {
        close();
    }

    void close() {
        if (fd >= 0) {
            ::close(fd); // fsync compris
            fd = -1;
        }
    }

    void remove() {
        close();
        ::unlink(path);
    }

private:
    bool open() {
        if (fd < 0) {
            fd = ::open(path, O_RDWR | O_CREAT, 0666);
        }
        return fd >= 0;
    }

    const char *path;
    int fd = -1;
};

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
void open(Store &store, FileStorage &file, bool migrated) {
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
void reset(Store &store, FileStorage &file, journal::ItemFlags exclude_flags) {
    file.remove();
    store.init();
    store.get_backend().load_all([](uint16_t, const Bytes &) {}, {});
    store.dump_items(exclude_flags);
    file.close();
}

} // namespace od3d::file_journal
