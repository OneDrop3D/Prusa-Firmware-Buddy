/// @file
/// OneDrop3D (demande du 08/12) : image de démarrage choisie par l'utilisateur. Il pose `OD3D_IMG.QOI` (QOI 480 × 320,
/// fait par ~/Desktop/Prusa Firmware/outils/image-demarrage.html) à la racine de la clé, puis Réglages › Démarrage et
/// sons › Importer : l'image est vérifiée en entier, copiée dans la flash externe, puis renommée d'un coup (une coupure
/// laisse l'ancienne image ou aucune, jamais une image à moitié écrite). L'écran de démarrage du firmware (après le logo
/// du bootloader, qui ne change pas) la dessine, la progression dans une bande noire en bas. Image absente ou invalide :
/// l'écran de Prusa, comme avant. Les vérifications sont pures (tests/unit/feature/od3d).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include <gui/qoi_decoder.hpp>

namespace od3d::boot_image {

inline constexpr uint32_t width = 480;
inline constexpr uint32_t height = 320;
/// Une photo en QOI fait 200 à 500 Ko ; au-delà (bruit, 4 octets par point) on refuse : la flash externe est partagée
inline constexpr size_t max_bytes = 640 * 1024;
inline constexpr size_t header_bytes = qoi::Decoder::HEADER_SIZE;
inline constexpr std::array<std::byte, 8> end_marker { std::byte(0), std::byte(0), std::byte(0), std::byte(0), std::byte(0), std::byte(0), std::byte(0), std::byte(1) };

inline constexpr const char *usb_path = "/usb/OD3D_IMG.QOI"; ///< nom 8.3 : lu sur toutes les clés
inline constexpr const char *path = "/system/od3d_demarrage.qoi";
inline constexpr const char *tmp_path = "/system/od3d_demarrage.tmp";
/// Bande du bas laissée à la progression sur l'écran de démarrage (le convertisseur la montre)
inline constexpr uint16_t band_top = 276;

enum class Check : uint8_t {
    ok,
    missing, ///< pas de fichier sur la clé
    too_big,
    not_qoi,
    wrong_size, ///< pas 480 × 320
    corrupt, ///< flux QOI incomplet ou en trop
    no_space, ///< flash externe pleine
    write_failed,
};

/// En-tête QOI (14 octets) et taille du fichier
constexpr Check check_header(std::span<const std::byte, header_bytes> h, size_t file_bytes) {
    if (file_bytes > max_bytes) {
        return Check::too_big;
    }
    if (file_bytes < header_bytes + end_marker.size() + 1 || h[0] != std::byte('q') || h[1] != std::byte('o') || h[2] != std::byte('i') || h[3] != std::byte('f')) {
        return Check::not_qoi;
    }
    if (qoi::Decoder::get_image_width(h) != width || qoi::Decoder::get_image_height(h) != height) {
        return Check::wrong_size;
    }
    const auto channels = std::to_integer<uint8_t>(h[12]), colorspace = std::to_integer<uint8_t>(h[13]);
    return (channels == 3 || channels == 4) && colorspace <= 1 ? Check::ok : Check::not_qoi;
}

/// Flux après l'en-tête : exactement width × height points, puis la marque de fin et rien d'autre.
/// read(std::span<std::byte>) rend le nombre d'octets lus (0 à la fin).
template <class Read>
Check check_stream(Read &&read) {
    constexpr uint32_t total = width * height;
    qoi::Decoder decoder;
    uint32_t pixels = 0;
    std::array<std::byte, end_marker.size()> tail {};
    size_t tail_len = 0;
    std::array<std::byte, 256> buffer;
    for (size_t got; (got = read(std::span<std::byte>(buffer))) != 0;) {
        for (size_t i = 0; i < got; ++i) {
            if (pixels < total) {
                decoder.push(buffer[i]);
                if (decoder.is_error()) {
                    return Check::corrupt;
                }
                while (decoder.has_pixel()) {
                    (void)decoder.pull_pixel();
                    if (++pixels > total) {
                        return Check::corrupt; // une série déborde de l'image
                    }
                }
            } else if (tail_len < tail.size()) {
                tail[tail_len++] = buffer[i];
            } else {
                return Check::corrupt; // octets après la marque de fin
            }
        }
    }
    return pixels == total && tail_len == tail.size() && tail == end_marker ? Check::ok : Check::corrupt;
}

/// Une image personnalisée est enregistrée
bool present();

/// Dessine l'image enregistrée à l'écran (0, 0) ; false si absente ou invalide (rien n'est dessiné)
bool draw();

/// Copie OD3D_IMG.QOI de la clé vers la flash externe, après vérification complète (quelques secondes, tâche de
/// l'interface) ; l'image précédente reste si quelque chose échoue
Check import_from_usb();

/// Retour à l'écran de Prusa
bool remove(); ///< false : le fichier n'a pas pu être retiré

} // namespace od3d::boot_image
