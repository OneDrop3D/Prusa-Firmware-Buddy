#pragma once

#include <utils/array_extensions.hpp>
#include <utils/byte_utils.hpp>

#include "concepts.hpp"
#include <freertos/task.hpp>

#pragma GCC push_options
#pragma GCC optimize("Os")

namespace journal {

/// OneDrop3D: a value read by a single instruction needs no lock (415 cycles, and a wait of several ms while another task writes the EEPROM)
template <typename DataT>
inline constexpr bool read_is_atomic = sizeof(DataT) <= 4 && alignof(DataT) == sizeof(DataT);

// OneDrop3D: reading and writing a value is the same code for all the types: one function per size and per store, not one per type

template <auto backend>
[[gnu::noinline]] void read_bytes(void *to, const void *data, size_t size) {
    if (freertos::is_inside_interrupt()) {
        memcpy(to, data, size);
        return;
    }

    auto l = backend().lock();
    memcpy(to, data, size);
}

template <auto backend>
[[gnu::noinline]] void write_bytes(void *data, const void *in, size_t size, uint16_t hashed_id) {
    auto l = backend().lock();
    memcpy(data, in, size);
    backend().save(hashed_id, Bytes { static_cast<const std::byte *>(data), size });
}

/// \p Word: float or an unsigned integer
template <auto backend, typename Word>
[[gnu::noinline]] void set_word(void *data, Word in, uint16_t hashed_id) {
    Word old;
    __atomic_load(static_cast<Word *>(data), &old, __ATOMIC_RELAXED);
    if (old == in) {
        return;
    }
    auto l = backend().lock();
    __atomic_store(static_cast<Word *>(data), &in, __ATOMIC_RELAXED); // in one go: get() reads it without the lock
    backend().save(hashed_id, Bytes { static_cast<const std::byte *>(data), sizeof(Word) });
}

/// Changes and saves \p data, unless it is already equal to \p in
template <auto backend, StoreItemDataC DataT>
void set_value(DataT &data, const DataT &in, uint16_t hashed_id) {
    if constexpr (std::is_same_v<DataT, float>) {
        set_word<backend>(&data, in, hashed_id);
    } else if constexpr (read_is_atomic<DataT> && std::has_unique_object_representations_v<DataT>) {
        using Word = std::conditional_t<sizeof(DataT) == 1, uint8_t, std::conditional_t<sizeof(DataT) == 2, uint16_t, uint32_t>>;
        set_word<backend>(&data, std::bit_cast<Word>(in), hashed_id);
    } else if (!(in == data)) {
        static_assert(!read_is_atomic<DataT>);
        write_bytes<backend>(&data, &in, sizeof(DataT), hashed_id);
    }
}

template <StoreItemDataC DataT, auto backend, bool ram_only>
struct JournalItemBase {
protected:
    DataT data;

public:
    // Obtain backend type based on the return type of the backend (instance) function. Not a part of Item signature to reduce text bloat when examining elf files for optimization purposes
    using BackendT = std::remove_cvref_t<std::invoke_result_t<decltype(backend)>>;
    static_assert(journal::BackendC<BackendT>); // BackendT type needs to fulfill this concept. Can be moved to signature with newer clangd, causes too many errors now (constrained auto)

    static constexpr size_t data_size { sizeof(DataT) };
    static_assert(data_size < BackendT::MAX_ITEM_SIZE, "Item is too large");
    using value_type = DataT;

    /// Optimal way of passing the data as a parameter (either const ref or by value, based on type)
    using DataArg = std::conditional_t<(sizeof(DataT) > 4), const DataT &, const DataT>;

    JournalItemBase(const JournalItemBase &other) = delete;
    JournalItemBase &operator=(const JournalItemBase &other) = delete;

    DataT get() {
        if constexpr (read_is_atomic<DataT>) { // OneDrop3D
            DataT value;
            __atomic_load(&data, &value, __ATOMIC_RELAXED);
            return value;
        } else {
            DataT value;
            read_bytes<backend>(&value, &data, sizeof(DataT));
            return value;
        }
    }

    /**
     * @brief Get overload when DataT is holding a string, ie std::array<char, ...>.
     */
    const char *get_c_str()
        requires is_std_array_v<DataT> && std::same_as<char, typename DataT::value_type>
    {
        if (freertos::is_inside_interrupt()) {
            return data.data();
        }

        auto l = backend().lock();
        return data.data();
    }

    inline void init(const Bytes &)
        requires(ram_only)
    {
    }

    void init(const Bytes &raw_data)
        requires(!ram_only)
    {
        if (raw_data.size() != sizeof(value_type)) {
            return; // OneDrop3D : écrit par une autre version ; valeur par défaut, pas un redémarrage en boucle
        }

        memcpy(&data, raw_data.data(), sizeof(value_type));
    }

protected:
    consteval inline JournalItemBase(const DataT &val)
        : data(val) {}

    /// Sets the config to the provided value \p in
    /// \returns true if the set value was different from the previous one
    void set(uint16_t hashed_id, DataArg in) {
        if constexpr (!ram_only) {
            set_value<backend, DataT>(data, in, hashed_id);
        } else if (!(in == data)) {
            auto l = backend().lock();
            data = in;
        }
    }

    /**
     * @brief Set overload when DataT is holding a string, ie std::array<char, ...>.
     */
    void set(uint16_t hashed_id, const char *in_buff, size_t max_length = std::tuple_size_v<DataT>)
        requires is_std_array_v<DataT> && std::same_as<char, typename DataT::value_type>
    {
        DataT arr_buff;
        strlcpy(arr_buff.data(), in_buff, std::min(arr_buff.size(), max_length));
        set(hashed_id, arr_buff);
    }

    void ram_dump(uint16_t hashed_id, DataArg default_val) {
        if (data != default_val) {
            do_save(hashed_id);
        }
    }

    void do_save(uint16_t hashed_id) {
        if constexpr (!ram_only) {
            backend().save(hashed_id, trivial_as_bytes(data));
        }
    }
};

// hash_alloc_range is used by the gen_journal_hashes.py and is expected after journal::hash. The argument is added here to prevent clashes with ram_only
template <StoreItemDataC DataT, auto DefaultVal, ItemFlags flags_, auto &(*backend)(), uint16_t HashedID, uint8_t hash_alloc_range, bool ram_only>
struct JournalItem : public JournalItemBase<DataT, backend, ram_only> {
    static_assert(hash_alloc_range >= 1);

public:
    static constexpr DataT default_val { DefaultVal };
    static constexpr uint16_t hashed_id { HashedID };
    static constexpr ItemFlags flags { flags_ }; // All items have flag 1 (for easier filtering)
    static constexpr bool is_ram_only { ram_only };

    using Base = JournalItemBase<DataT, backend, ram_only>;

public:
    consteval JournalItem()
        : Base(default_val) {
        // Current implementation of journal relies heavily on this
        static_assert(sizeof(JournalItem) == sizeof(DataT));
    }

    inline void check_init(uint16_t id, const Bytes &data) {
        if (hashed_id == id) {
            this->init(data);
        }
    }

    /// Sets the config to the provided value \p in
    /// \returns true if the set value was different from the previous one
    inline void set(Base::DataArg in) {
        Base::set(hashed_id, in);
    }

    /// Sets the item to f(old_value).
    /// This is done under the lock, so the operation is atomic
    inline void transform(std::invocable<typename Base::DataArg> auto f) {
        // This class gets instantiated for each f anyway, so no need to put it into base class
        auto l = backend().lock();
        const auto old_value = this->data;
        const auto new_value = f(old_value);
        if (new_value != old_value) {
            this->data = new_value;
            this->do_save(hashed_id);
        }
    }

    /// Applies f(val) on the item value
    /// This is done under the lock, so the operation is atomic
    inline void apply(std::invocable<DataT &> auto f) {
        // This class gets instantiated for each f anyway, so no need to put it into base class
        auto l = backend().lock();
        const auto old_value = this->data;
        DataT new_value = old_value;
        f(new_value);
        if (new_value != old_value) {
            this->data = new_value;
            this->do_save(hashed_id);
        }
    }

    /// Sets the config item to its default value.
    /// \returns the default value
    DataT set_to_default() {
        set(default_val);
        return default_val;
    }

    /**
     * @brief Set overload when DataT is holding a string, ie std::array<char, ...>.
     */
    inline void set(const char *in_buff, size_t max_length = std::tuple_size_v<DataT>)
        requires is_std_array_v<DataT> && std::same_as<char, typename DataT::value_type>
    {
        Base::set(hashed_id, in_buff, max_length);
    }

    inline void ram_dump(ItemFlags exclude_flags) {
        if (!(flags & exclude_flags)) {
            Base::ram_dump(hashed_id, default_val);
        }
    }
};

template <StoreItemDataC DataT, auto DefaultVal, journal::BackendC BackendT, uint16_t HashedID>
struct DeprecatedStoreItem {
    static constexpr uint16_t hashed_id { HashedID };
    static constexpr size_t data_size { sizeof(DataT) };
    static constexpr bool is_deleted { true };
    static constexpr DataT default_val { DefaultVal };

    static_assert(data_size < BackendT::MAX_ITEM_SIZE, "Item is too large");
    using value_type = DataT;
};

template <StoreItemDataC DataT, auto DefaultVal, journal::BackendC BackendT, uint16_t HashedID, uint8_t max_item_count, uint8_t item_count>
struct DeprecatedStoreItemArray {
    static constexpr uint16_t hashed_id { HashedID };
    static constexpr size_t data_size { sizeof(DataT) * item_count };
    static constexpr bool is_deleted { true };
    static constexpr ::std::array<DataT, max_item_count> default_val = { DefaultVal };

    static_assert(data_size < BackendT::MAX_ITEM_SIZE * max_item_count, "Item array is too large");
    using value_type = ::std::array<DataT, max_item_count>;
};

} // namespace journal

#pragma GCC pop_options
