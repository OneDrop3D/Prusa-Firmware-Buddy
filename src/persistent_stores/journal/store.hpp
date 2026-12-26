#pragma once

/**
 * @brief Journal storing strategy means that items are stored persistently using a journal. Changes to item value are stored as an entry to a journal, and upon device reset this journal is read from the beginning, adjusting individual items as the history is being read. Specific implementation may vary (see journal/backend for the one used).
 */

#include <span>

#include "store_config.hpp"
#include <common/visit_all_struct_fields.hpp>

#ifdef __arm__
extern "C" const std::byte _sidata[], _sdata[], _edata[]; // linker script: .data in the flash, .data in the RAM
#endif

namespace journal {

/// OneDrop3D: where a saved item is in its store. A store is loaded and saved by going through a table of these, not by
/// one function per item.
struct StoredItem {
    uint16_t hashed_id; ///< of its first value
    uint16_t offset; ///< of its first value, from the start of the store
    ItemFlags flags;
    uint16_t size : 9; ///< of one value
    uint16_t count : 7; ///< an array: values one after the other, and their ids too
};

template <class Config>
constexpr void for_each_stored_item(auto &&f) {
    Config config {};
    size_t end = 0;
    visit_all_struct_fields(config, [&]<typename Item>(Item &) {
        static constexpr size_t size = sizeof(typename Item::value_type);
        const size_t offset = (end + alignof(Item) - 1) / alignof(Item) * alignof(Item);
        end = offset + sizeof(Item);
        if constexpr (requires { Item::hashed_id_first; }) {
            static_assert(Item::item_count < 128 && size < 512);
            f(StoredItem { Item::hashed_id_first, uint16_t(offset), Item::flags, size, Item::item_count });
        } else if constexpr (requires { Item::hashed_id_of(0); }) { // legacy array: any ids
            for (uint8_t i = 0; i < Item::item_count; i++) {
                f(StoredItem { Item::hashed_id_of(i), uint16_t(offset + i * size), Item::flags, size, 1 });
            }
        } else if constexpr (!Item::is_ram_only) {
            f(StoredItem { Item::hashed_id, uint16_t(offset), Item::flags, size, 1 });
        }
    });
    if ((end + alignof(Config) - 1) / alignof(Config) * alignof(Config) != sizeof(Config)) {
        std::terminate(); // not the real offsets: does not compile
    }
}

template <class Config>
inline constexpr auto stored_items = [] {
    static constexpr size_t count = [] {
        size_t n = 0;
        for_each_stored_item<Config>([&](const StoredItem &) { n++; });
        return n;
    }();
    std::array<StoredItem, count> result {};
    size_t n = 0;
    for_each_stored_item<Config>([&](const StoredItem &item) { result[n++] = item; });
    return result;
}();

/// Unknown id or another size (written by another version): nothing changes
inline void load_item(std::span<const StoredItem> items, std::byte *store, uint16_t id, const Bytes &data) {
    for (const StoredItem &item : items) {
        const uint16_t index = id - item.hashed_id;
        if (index < item.count && data.size() == item.size) {
            memcpy(store + item.offset + index * item.size, data.data(), item.size);
        }
    }
}

/// Saves what differs from \p defaults
inline void dump_items(std::span<const StoredItem> items, const std::byte *store, const std::byte *defaults, ItemFlags exclude_flags, Backend &backend) {
    for (const StoredItem &item : items) {
        for (uint8_t i = 0; i < item.count && !(item.flags & exclude_flags); i++) {
            const size_t offset = item.offset + i * item.size;
            if (memcmp(store + offset, defaults + offset, item.size) != 0) {
                backend.save(item.hashed_id + i, Bytes { store + offset, item.size });
            }
        }
    }
}

/**
 * This class takes Config class as template parameter and it defines the items in ConfigStore, DeprecatedItems class has definition for deprecated items.
 */
template <class Config, class DeprecatedItems, const std::span<const journal::Backend::MigrationFunction> &MigrationFunctions>
class Store : public Config {

public:
    /**
     * @brief Loads data from a byte array with a hashed_id.
     * It's meant to be called only by migrating functions.
     *
     * @param id Hashed id of target store item
     * @param data Holds data in binary form to be loaded into current item
     */
    void load_item(uint16_t id, const Bytes &data) {
        journal::load_item(stored_items<Config>, reinterpret_cast<std::byte *>(static_cast<Config *>(this)), id, data);
    }

    void dump_items(ItemFlags exclude_flags = {}) {
        const auto *store = reinterpret_cast<const std::byte *>(static_cast<const Config *>(this));
#ifdef __arm__
        // A store is a constinit variable: the start-up copied its default values from the flash, they are still there
        if (store < _sdata || store >= _edata) {
            bsod_unreachable();
        }
        const std::byte *defaults = _sidata + (store - _sdata);
#else
        static constexpr Config default_store {};
        const auto *defaults = reinterpret_cast<const std::byte *>(&default_store);
#endif
        journal::dump_items(stored_items<Config>, store, defaults, exclude_flags, Config::get_backend());
    }

    void save_all() {
        dump_items();
    };

    void load_all() {
        Config::get_backend().load_all([this](uint16_t id, const Bytes &data) -> void { return load_item(id, data); }, MigrationFunctions);
    };
    void init() {
        Config::get_backend().init([this]() {
            dump_items();
        });
    }

    consteval Store()
        : Config {} {}

    Store(const Store &other) = delete;
    Store(Store &&other) = delete;
    Store &operator=(const Store &other) = delete;
    Store &operator=(Store &&other) = delete;
};

} // namespace journal
