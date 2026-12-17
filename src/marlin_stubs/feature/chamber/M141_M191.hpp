#pragma once

#include <common/temperature.hpp>
#include <optional>

namespace PrusaGcodeSuite {

struct M141Args {
    buddy::Temperature target_temp;
    bool wait_for_heating = false;
    bool wait_for_cooling = false;
    std::optional<buddy::Temperature> od3d_wait_temp {}; ///< OneDrop3D : attendue à la place de target_temp (préréglage prioritaire)
};

/// Sets a chamber temperature to args.target_temp and optionally waits for reaching it
void M141_no_parser(const M141Args &args);

} // namespace PrusaGcodeSuite
