/// @file Implements functions from filament.hpp that are not buddy-dependent

#include "filament.hpp"
#include "filament_list.hpp"

#include <i18n.h>
#include "../lang/texts_od3d.hpp" // relative: one Prusa test has src/lang and not src

FilamentType FilamentType::from_name(const std::string_view &name) {
    if (name.length() >= filament_name_buffer_size) {
        return FilamentType::none;
    }

    for (const FilamentType filament_type : all_filament_types) {
        if (name == filament_type.parameters().name) {
            return filament_type;
        }
    }

    return FilamentType::none;
}

std::expected<void, const char *> FilamentType::can_be_renamed_to(const std::string_view &new_name) const {
    // OneDrop3D: M865 writes the reason to the serial line without _(): it stays in the firmware (lang/texts_od3d.hpp)
    const auto refused = [](od3d::texts::InFlash reason) { return std::unexpected<const char *>(reason); };

    if (!is_customizable()) {
        return refused(N_("Filament is not customizable"));
    }

    // Name must not be empty
    if (new_name.size() == 0) {
        return refused(N_("Name must not be empty"));
    }

    // Name must not be "---"
    if (new_name == "---") {
        return refused(N_("Name must not be '---'"));
    }

    // Check for valid symbols
    if (!std::ranges::all_of(new_name, [](char ch) {
            return (isalnum(ch)) || strchr("_-", ch);
        })) {
        return refused(N_("Name must contain only 'a-zA-Z0-9_-' characters"));
    }

    // Check for name collisions
    if (
        // Ad-hoc filaments can "override" standard ones, so we allow name collisions for them
        !is_adhoc()

        && std::ranges::any_of(all_filament_types, [&](FilamentType ft) {
               return (ft != *this) && (new_name == ft.parameters().name);
           })

    ) {
        return refused(N_("Filament with this name already exists"));
    }

    return {};
}
