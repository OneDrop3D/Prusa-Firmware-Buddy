/// @file
/// OneDrop3D (audit du 21/12) : pourquoi une cible est éteinte (ui::Zone::enable). Un toucher sur elle l'écrit dans
/// l'en-tête (show_notice) : deux lignes de notice_w points au plus, dans les 7 langues (utils/od3d/
/// traductions_od3d.py controle le vérifie pour tous les N_() de ce fichier).
#pragma once

#include <cstddef>
#include <i18n.h>

namespace od3d::ui::why {

/// Une ligne d'alerte : la place du titre à côté du retour (ui::header_parts)
inline constexpr int notice_w = 178; // style: lue aussi par utils/od3d/traductions_od3d.py

inline constexpr const char *other = N_("Not available\nright now"); ///< sans raison donnée
inline constexpr const char *printing = N_("Unavailable:\nprint in progress");
inline constexpr const char *while_printing = N_("Only while\nprinting");
inline constexpr const char *busy = N_("Printer busy.\nTry again.");

// Mesures
inline constexpr const char *measuring = N_("Unavailable:\nmeasuring");
inline constexpr const char *not_measured = N_("Nothing measured\nyet");
inline constexpr const char *load_first = N_("Load this spool\nfirst");
inline constexpr const char *prusa_already = N_("Already the\nPrusa value");
inline constexpr const char *nothing_new = N_("Nothing new\nto apply");
inline constexpr const char *test_first = N_("Start the test\nfirst");
inline constexpr const char *choose_test = N_("Check a test\nfirst");
inline constexpr const char *not_needed = N_("Not needed on\nthis printer");
inline constexpr const char *details_later = N_("Details at the end\nof the series");
inline constexpr const char *nozzle_hot = N_("Nozzle still hot:\nplease wait");
inline constexpr const char *measure_again = N_("Run the\nmeasurement again");
inline constexpr const char *damping_range = N_("Outside the limits\n0.05 to 0.15");
inline constexpr const char *flexible = N_("Flexible filament:\nnot measured");
inline constexpr const char *mpc_only = N_("Only with the MPC\nregulation");

// MMU et bobines
inline constexpr const char *mmu = N_("MMU not ready:\nwait a moment");
inline constexpr const char *mmu_off = N_("MMU turned off\nin Settings");
inline constexpr const char *no_cancel = N_("This step cannot\nbe cancelled");
inline constexpr const char *mmu_firmware = N_("Newer MMU\nfirmware needed");
inline constexpr const char *in_selector = N_("Filament in the\nMMU selector");
inline constexpr const char *cleaning = N_("Stop the cleaning\nfirst");
inline constexpr const char *in_nozzle = N_("Unload the nozzle\nfirst");
inline constexpr const char *choose_filament = N_("Choose a filament\nfirst");
inline constexpr const char *from_tag = N_("Set by the\nNFC tag");
inline constexpr const char *net_first = N_("Enter the net\nweight first");

// Impression, fichiers, musique
inline constexpr const char *first_layers = N_("Live Z: only in\nthe first mm");
inline constexpr const char *one_object = N_("Only one object\non the bed");
inline constexpr const char *object_cancelled = N_("Object already\ncancelled");
inline constexpr const char *choose_object = N_("Choose an object\nfirst");
inline constexpr const char *insert_usb = N_("Insert the\nUSB drive");
inline constexpr const char *reading_usb = N_("Reading the\nUSB drive...");
inline constexpr const char *remove_usb = N_("Remove the\nUSB drive first");
inline constexpr const char *no_file = N_("No file to print\non the USB drive");
inline constexpr const char *no_music = N_("No music file\non the USB drive");
inline constexpr const char *other_music = N_("No other\nmusic file");
inline constexpr const char *music_playing = N_("Stop the music\nfirst");
inline constexpr const char *music_silent = N_("No music\nplaying");
inline constexpr const char *chamber_manual = N_("Extraction by hand:\nset it to Auto");

} // namespace od3d::ui::why
