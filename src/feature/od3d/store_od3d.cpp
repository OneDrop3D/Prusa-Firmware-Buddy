/// @file
#include "store_od3d.hpp"
#include "file_journal_od3d.hpp"

#include <config_store/store_instance.hpp>

namespace od3d::store {

namespace {

    file_journal::FileStorage &file() {
        static file_journal::FileStorage instance { path }; // jamais utilisé avant init() (la migration n'écrit qu'en RAM)
        return instance;
    }

    configuration_store::Storage &storage() {
        return file();
    }

    /// migrate_from_eeprom() a mis des valeurs de l'EEPROM en RAM : init() doit les écrire
    constinit bool migrated = false;

} // namespace

journal::Backend &backend() {
    return journal::backend_instance<0, file_size, storage>();
}

Store &journal_store() {
    static constinit Store instance {};
    return instance;
}

void migrate_from_eeprom(journal::Backend &eeprom) {
    file_journal::copy_from(eeprom, journal_store());
    migrated = true;
}

void init() {
    file_journal::open(journal_store(), file(), migrated);
    migrated = false;
    if (!od3d_store().od3d_priority_by_hand.get()) {
        using namespace preset_priority;
        Masks m = od3d_store().od3d_preset_priority.get();
        m[Param::nozzle] = m[Param::bed] = 0; // la chambre garde la sienne
        od3d_store().od3d_preset_priority.set(m);
        od3d_store().od3d_priority_by_hand.set(true);
    }
#if HAS_MMU2()
    if (!od3d_store().od3d_alert_25_g.get()) {
        for (uint8_t slot = 0; slot < VirtualToolIndex::count; ++slot) {
            if (spool_usage::Record r = config_store().od3d_spool_usage.get(slot); r.alert_g == 50) { // un autre seuil a été choisi : il reste
                r.alert_g = spool_usage::default_alert_g;
                config_store().od3d_spool_usage.set(slot, r);
            }
        }
        od3d_store().od3d_alert_25_g.set(true);
    }
#endif
}

void factory_reset(FactoryReset::ItemBitset items_to_keep) {
    journal::ItemFlags exclude_flags = 0;
    for (size_t i = 0; i < std::to_underlying(FactoryReset::Item::_cnt); i++) {
        if (!items_to_keep.test(i)) {
            exclude_flags |= FactoryReset::items_config[i].item_flags;
        }
    }
    file_journal::reset(journal_store(), file(), exclude_flags);
}

// La place prise et la limite, dans le journal de la CI (avertissement de GCC qui écrit « used = …, limit = … »)
#pragma GCC diagnostic push
#pragma GCC diagnostic warning "-Wdeprecated-declarations"
template <size_t used, size_t limit>
[[deprecated("place des réglages OneDrop3D dans leur fichier (used, limit)")]] constexpr bool place() {
    return true;
}
static_assert(place<used_bytes, limit_bytes>());
#pragma GCC diagnostic pop

} // namespace od3d::store

od3d::store::CurrentStore &od3d_store() {
    return od3d::store::journal_store();
}
