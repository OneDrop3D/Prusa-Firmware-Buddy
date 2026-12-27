/// @file
#include "plate_od3d.hpp"
#include "mesh_memory_od3d.hpp"

#include <array>
#include <cmath>
#include <feature/od3d/store_od3d.hpp>
#include <gcode_info.hpp>
#include <marlin_server.hpp>
#include <tool_index.hpp>

namespace od3d::plate {

Id current() {
    return id_of(od3d_store().od3d_plate.get());
}

void set_current(Id id) {
    if (id == current()) {
        return;
    }
    od3d_store().od3d_plate.set(uint8_t(id));
    mesh_memory::forget(); // F44 : un maillage gardé a été palpé sur l'autre plateau
}

Temps temps() {
    return od3d_store().od3d_plate_temps.get();
}

void set_temps(const Temps &t) {
    od3d_store().od3d_plate_temps.set(t);
}

float first_layer_z() {
    return first_layer_z(current(), od3d_store().od3d_plate_z.get());
}

void set_first_layer_z(float mm) {
    Heights h = od3d_store().od3d_plate_z.get();
    h.z[size_t(current())] = int8_t(std::lround(mm * 100));
    od3d_store().od3d_plate_z.set(h);
    mesh_memory::forget(); // le maillage gardé compte l'ancienne hauteur
}

int16_t for_print(int16_t file_temp) {
    const Id id = current();
    if (!cold(id)) {
        return file_temp;
    }
    struct {
        int16_t asked;
        bool print_temp = false; ///< une température d'impression du fichier, pas un refroidissement de fin (M190 R27)
        std::array<Material, VirtualToolIndex::count> list {};
        size_t n = 0;
    } used { .asked = file_temp }; // une seule capture : la place de l'inplace_function est comptée
    GCodeInfo::getInstance().for_each_used_extruder([&used](GcodeToolIndex, VirtualToolIndex, const GCodeInfo::ExtruderInfo &info) {
        used.print_temp |= used.asked == info.od3d_temps.first_bed || used.asked == info.od3d_temps.bed;
        if (used.n < used.list.size()) {
            used.list[used.n++] = material_of(info.filament_name.data());
        }
    });
    return bed_target(file_temp, id, std::span(used.list.data(), used.n), temps(),
        // Par le port série, GCodeInfo est celui du dernier fichier ouvert : jamais plus chaud que demandé
        used.print_temp && !marlin_server::od3d_print_is_serial() && GCodeInfo::getInstance().is_od3d_cold_sheet());
}

int16_t for_measure(int16_t temp, std::string_view material) {
    return measure_target(temp, current(), material, temps());
}

} // namespace od3d::plate
