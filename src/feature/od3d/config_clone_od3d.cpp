/// @file
#include "config_clone_od3d.hpp"

#include <common/crc32.h>
#include <config_store/store_instance.hpp>
#include <feature/od3d/store_od3d.hpp>
#include <marlin_vars.hpp>
#include <memory>
#include <option/has_emergency_stop.h>
#include <option/has_indx.h>
#include <option/has_nozzle_cleaner.h>
#include <printers.h>

namespace od3d::config_clone {

namespace {

#if PRINTER_IS_PRUSA_COREONEL()
    constexpr std::string_view model = HAS_INDX() ? "COREONEL INDX" : "COREONEL";
#else
    constexpr std::string_view model = HAS_INDX() ? "COREONE INDX" : "COREONE";
#endif

    using config_store_ns::ItemFlag;
    constexpr journal::ItemFlags wanted = ItemFlag::features | ItemFlag::hw_config | ItemFlag::user_presets | ItemFlag::user_interface;
    constexpr journal::ItemFlags never = ItemFlag::network | ItemFlag::calibrations | ItemFlag::printer_state | ItemFlag::stats | ItemFlag::special;

    /// Propre à cette machine, ou une sécurité et son consentement : l'autre garde les siens
    bool stays(const std::byte *at) {
        auto &s = config_store();
        auto &o = od3d_store();
        const void *const items[] = {
            &s.loadcell_scale,
#if HAS_NOZZLE_CLEANER()
            &s.nozzle_cleaner_x_origin_offset,
            &s.nozzle_cleaner_y_origin_offset,
#endif
            &s.last_boot_base_printer_model,
            &s.printer_hw_config_done,
#if HAS_EXTENDED_PRINTER_TYPE()
            &s.extended_printer_type,
#endif
            &s.fan_check_enabled,
#if HAS_EMERGENCY_STOP()
            &s.emergency_stop_enable,
            &s.emergency_stop_disable_consent_given,
#endif
            &s.happy_printing_seen,
#if HAS_HEATBED_SCREWS_DURING_TRANSPORT()
            &s.heatbed_screws_removal_approved,
#endif
            &o.od3d_update_tried,
            &o.od3d_priority_by_hand,
        };
        return std::any_of(std::begin(items), std::end(items), [at](const void *item) { return item == at; });
    }

    struct Store {
        char name;
        std::span<const journal::StoredItem> items;
        std::byte *data;
        journal::Backend &backend;
    };

    /// f(store) pour les deux mémoires
    void for_each_store(auto &&f) {
        using Prusa = std::remove_cvref_t<decltype(config_store())>;
        using Ours = od3d::store::CurrentStore;
        f(Store { 'P', journal::stored_items<Prusa>, reinterpret_cast<std::byte *>(&config_store()), Prusa::get_backend() });
        f(Store { 'O', journal::stored_items<Ours>, reinterpret_cast<std::byte *>(&od3d_store()), od3d::store::backend() });
    }

    bool exported(const Store &s, const journal::StoredItem &item) {
        // Pas par mm, courants, course en Z, contournements de l'écran : réglés pour cette machine, dangereux sur une autre
        constexpr journal::ItemFlags tuned = ItemFlag::hw_config | ItemFlag::common_misconfigurations;
        return (item.flags & wanted) && !(item.flags & never) && (item.flags & tuned) != tuned && item.size <= max_value && !stays(s.data + item.offset);
    }

    struct File {
        FILE *f;
        explicit File(const char *mode)
            : f(fopen(path, mode)) {}
        ~File() { close(); }
        bool close() {
            return !f || fclose(std::exchange(f, nullptr)) == 0;
        }
    };

    /// Lit une ligne sans sa fin ; faux : fini, ou trop longue
    bool get_line(FILE *f, std::span<char> buffer, std::string_view &line) {
        if (!fgets(buffer.data(), int(buffer.size()), f)) {
            return false;
        }
        line = buffer.data();
        if (!line.ends_with('\n')) {
            return false;
        }
        line.remove_suffix(1);
        return true;
    }

    uint32_t add(uint32_t crc, std::string_view text) {
        return crc32_calc_ex(crc, reinterpret_cast<const uint8_t *>(text.data()), text.size());
    }

    /// f(ligne) pour chaque valeur ; l'en-tête, le modèle et la somme sont contrôlés
    template <class F>
    Result scan(std::span<char> buffer, F &&f) {
        File file("r");
        if (!file.f) {
            return Result::no_file;
        }
        std::string_view line;
        if (!get_line(file.f, buffer, line) || !line.starts_with(head)) {
            return Result::damaged;
        }
        if (line.substr(head.size()) != model) {
            return Result::other_model;
        }
        uint32_t crc = add(add(0, line), "\n");
        while (get_line(file.f, buffer, line)) {
            if (line.starts_with(tail)) {
                char expected[9];
                snprintf(expected, sizeof(expected), "%08lx", static_cast<unsigned long>(crc));
                return line.substr(tail.size()) == expected ? Result::ok : Result::damaged;
            }
            crc = add(add(crc, line), "\n");
            const auto value = read(line);
            if (!value) {
                return Result::damaged;
            }
            f(*value);
        }
        return Result::damaged;
    }

} // namespace

Result write_file() {
    if (!marlin_vars().media_inserted.get()) {
        return Result::no_drive;
    }
    const auto buffer = std::make_unique<char[]>(line_size); // pas sur la pile de l'interface
    const std::span<char> text { buffer.get(), line_size };
    File file("w");
    if (!file.f) {
        return Result::write_failed;
    }
    uint32_t crc = 0;
    bool ok = true;
    const auto put = [&](size_t n) {
        ok = ok && n && fwrite(text.data(), 1, n, file.f) == n;
        crc = add(crc, { text.data(), n });
    };
    put(size_t(snprintf(text.data(), text.size(), "%s%s\n", head.data(), model.data())));
    for_each_store([&](const Store &s) {
        for (const journal::StoredItem &item : s.items) {
            if (!exported(s, item)) {
                continue;
            }
            for (uint8_t i = 0; i < item.count && ok; ++i) {
                auto lock = s.backend.lock();
                put(write(text, s.name, uint16_t(item.hashed_id + i), { s.data + item.offset + i * item.size, item.size }));
            }
        }
    });
    put(size_t(snprintf(text.data(), text.size(), "%s%08lx\n", tail.data(), static_cast<unsigned long>(crc))));
    return file.close() && ok ? Result::ok : Result::write_failed;
}

Result read_file() {
    if (!marlin_vars().media_inserted.get()) {
        return Result::no_drive;
    }
    const auto buffer = std::make_unique<char[]>(line_size);
    const std::span<char> text { buffer.get(), line_size };
    if (const Result r = scan(text, [](const Line &) {}); r != Result::ok) {
        return r; // rien n'a changé
    }
    const Result r = scan(text, [](const Line &line) {
        for_each_store([&line](const Store &s) {
            if (s.name != line.store) {
                return;
            }
            for (const journal::StoredItem &item : s.items) {
                const uint16_t index = line.id - item.hashed_id;
                if (index >= item.count || line.size != item.size || !exported(s, item)) {
                    continue; // écrit par une autre version : ce réglage garde sa valeur
                }
                std::byte *const at = s.data + item.offset + index * item.size;
                auto lock = s.backend.lock();
                if (memcmp(at, line.value, item.size) != 0) {
                    memcpy(at, line.value, item.size);
                    s.backend.save(line.id, { line.value, item.size });
                }
            }
        });
    });
    // La hauteur d'un essuyeur du plateau se montre sur chaque machine : la buse descend dessus
    if (auto w = od3d_store().od3d_wiper.get(); w.mount == wiper::Mount::bed && w.known & wiper::Saved::height) {
        w.known &= uint8_t(~wiper::Saved::height);
        od3d_store().od3d_wiper.set(w);
    }
    return r == Result::ok ? r : Result::partial;
}

} // namespace od3d::config_clone
