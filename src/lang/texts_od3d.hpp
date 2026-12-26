/// @file
/// OneDrop3D : les textes de l'interface, anglais compris, sont dans les fichiers de langue de la mémoire externe.
///
/// Sur l'imprimante, un texte écrit _("…") ou N_("…") n'est plus qu'un numéro : son adresse, à partir de 0x00100000. L'éditeur
/// de liens y range les textes sans les mettre dans le firmware (stm32f4_platform.ld) et utils/od3d/mo_rapide.py écrit
/// dans chaque fichier de langue le texte de chaque adresse. Seul gettext() sait le lire ; strlen(), snprintf(),
/// std::string_view ou MakeCPUFLASH() y trouveraient les octets du programme (l'alias de la flash).
/// Un texte lu directement, ou montré quand ces fichiers peuvent manquer (plantage, réinitialisation d'usine), s'écrit
/// InFlash(N_("…")) : il reste dans le firmware.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>

#ifdef __NEWLIB__
    #include <sys/lock.h>
#endif

#ifdef __arm__ // les essais sur l'ordinateur ont des textes ordinaires
    #define OD3D_TEXTS_IN_FILES
#endif

template <char... chars>
struct TranslatableStringT;

namespace od3d::texts {

/// Première adresse de .od3d_texts (stm32f4_platform.ld), au-dessus du premier Mo que core_init.cpp interdit
inline constexpr uintptr_t first = 0x00100000;

inline bool in_files(const char *text) { return uintptr_t(text) - first < 0x00100000; }

/// Se placer dans le fichier de langue puis y lire, sans qu'une autre tâche s'y place entre les deux
struct FileLock {
    FILE *const file;

#ifdef __NEWLIB__ // elle déclare flockfile(), sans la fournir
    explicit FileLock(FILE *file_)
        : file { file_ } { __lock_acquire_recursive(file->_lock); }
    ~FileLock() { __lock_release_recursive(file->_lock); }
#else
    explicit FileLock(FILE *file_)
        : file { file_ } { flockfile(file); }
    ~FileLock() { funlockfile(file); }
#endif
    FileLock(const FileLock &) = delete;
};

/// Les caractères d'un texte écrit dans _("…"), tels que le compilateur les a lus
template <size_t size>
struct Written {
    char chars[size] {};

    consteval Written(const char *text) {
        for (size_t i = 0; i < size; ++i) {
            chars[i] = text[i];
        }
    }
};

/// Le même texte que N_("…") ; `text` si _() a reçu autre chose qu'un texte écrit sur place
template <Written written>
constexpr const char *key(const char *text) {
    if constexpr (sizeof(written.chars) == 1) {
        return text;
    } else {
        return []<size_t... i>(std::index_sequence<i...>) {
            return TranslatableStringT<written.chars[i]...>::str;
        }(std::make_index_sequence<sizeof(written.chars) - 1>());
    }
}

/// N_("…") qui reste dans le firmware
class InFlash {
    const char *text = nullptr;

    template <char... chars>
    static constexpr char stored[] = { chars..., '\0' };

public:
    constexpr InFlash() = default;

    constexpr InFlash(const char *plain)
        : text { plain } {}

    template <char... chars>
    constexpr InFlash(TranslatableStringT<chars...>)
        : text { stored<chars...> } {}

    constexpr operator const char *() const { return text; }
};

} // namespace od3d::texts

#define OD3D_TEXT_IS_WRITTEN(text) ((#text)[0] == '"')
#define OD3D_TEXT_KEY(text) \
    od3d::texts::key<od3d::texts::Written<OD3D_TEXT_IS_WRITTEN(text) ? sizeof(text) : 1>(OD3D_TEXT_IS_WRITTEN(text) ? static_cast<const char *>(text) : "")>(text)
