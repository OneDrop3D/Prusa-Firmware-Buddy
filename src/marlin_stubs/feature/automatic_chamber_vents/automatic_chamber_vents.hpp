/// @file
#pragma once

#include <option/has_chamber_vents.h>
#include <feature/chamber/chamber.hpp>
#include <feature/od3d/vents_od3d.hpp>
#include <option/has_indx.h>

static_assert(HAS_CHAMBER_VENTS());

namespace automatic_chamber_vents {

using VentState = buddy::Chamber::VentState;

/// @brief Opens/closes the printer's vent grille.
/// @return true if the operation was successful, false otherwise.
bool execute_control(VentState target_state);

#if !HAS_INDX()
/// OneDrop3D (30/12) : où est le levier : la place de l'utilisateur (à contrôler : vents::valid()), sinon celle de Prusa
od3d::vents::Place place();
od3d::vents::Limits limits();
#endif

} // namespace automatic_chamber_vents
