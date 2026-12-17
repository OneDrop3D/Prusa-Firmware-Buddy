// OneDrop3D : tous les textes de l'écran d'erreur tiennent en entier, dans les 7 langues que nous compilons. Bloquant, à
// la différence du test de Prusa (tests/unit/lang/text_fit, [!mayfail]), qui ne voit que les textes du fichier YAML
#include <locale> // avant i18n.h : ses macros (textdomain…) cassent le libintl.h de la bibliothèque standard sous Linux

#include <gui/od3d/error_layout_od3d.hpp>

#include <crash_dump/dump.hpp>
#include <errors.hpp>
#include <fonts.hpp>
#include <guiconfig/GuiDefaults.hpp>
#include <lang/string_view_utf8.hpp>
#include <str_utils.hpp>
#include <translation_provider_FILE.hpp>
#include <translator.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>

namespace el = od3d::error_layout;

namespace {

const FILETranslationProvider providers[] {
    FILETranslationProvider(OD3D_MO_DIR "/cs.mo"),
    FILETranslationProvider(OD3D_MO_DIR "/de.mo"),
    FILETranslationProvider(OD3D_MO_DIR "/es.mo"),
    FILETranslationProvider(OD3D_MO_DIR "/fr.mo"),
    FILETranslationProvider(OD3D_MO_DIR "/it.mo"),
    FILETranslationProvider(OD3D_MO_DIR "/pl.mo"),
};
constexpr const char *langs[] { "cs", "de", "es", "fr", "it", "pl" };

void check_fits(const string_view_utf8 &text, Rect16 rect, Font font, is_multiline multiline) {
    const font_t *f = resource_font(font);
    StringReaderUtf8 reader(text);
    const RectTextLayout layout(reader, rect.Width() / f->w, rect.Height() / f->h, multiline);
    INFO("Place : " << rect.Width() / f->w << " x " << rect.Height() / f->h << ", texte : " << text.computeNumUtf8Chars() << " caractères");
    CHECK(!layout.has_text_overflown());
}

/// Le texte en anglais et dans les 6 traductions
void check_all(const char *text, Rect16 rect, Font font, is_multiline multiline) {
    INFO(text);
    check_fits(string_view_utf8::MakeRAM(text), rect, font, multiline);
    for (size_t i = 0; i < std::size(langs); ++i) {
        INFO(langs[i]);
        check_fits(providers[i].GetText(text), rect, font, multiline);
    }
}

} // namespace

TEST_CASE("error screen: our texts and the fixed labels fit in every language") {
    for (size_t i = 0; i < std::size(langs); ++i) { // une traduction oubliée rendrait l'anglais, qui tient
        INFO(langs[i]);
        for (const char *text : { el::txt_crash, el::txt_mute }) {
            CHECK(!providers[i].GetText(text).is_same_ref(string_view_utf8::MakeCPUFLASH(text)));
        }
    }
    check_all(el::txt_crash, el::crash_description, Font::small, is_multiline::yes);
    check_all(el::txt_mute, el::mute, Font::small, is_multiline::no);
    check_all("More details at", el::help, Font::small, is_multiline::no);
    check_all("Scan me", el::scan_me, Font::small, is_multiline::no);
    check_fits(string_view_utf8::MakeRAM("onedrop3d.github.io/e/#60901"), el::link, Font::small, is_multiline::no);
    check_fits(string_view_utf8::MakeRAM("9.1.0+17999.OD3D.99"), el::version, Font::small, is_multiline::no);
    check_fits(string_view_utf8::MakeRAM("CORE One+ Gen2"), el::model, Font::small, is_multiline::no);
    check_all("INTERNAL ERROR", GuiDefaults::RedscreenTitleRect, GuiDefaults::DefaultFont, is_multiline::no);
}

TEST_CASE("error screen: every red screen of Prusa fits in every language") {
    size_t count = 0;
    for (const ErrorEntry &error : error_list) {
        if (error.layout != GuiLayout::red_screen) {
            continue;
        }
        ++count;
        check_all(error.title, GuiDefaults::RedscreenTitleRect, GuiDefaults::DefaultFont, is_multiline::no);
        check_all(error.text, el::description, Font::small, is_multiline::yes);
    }
    CHECK(count > 50);
}

TEST_CASE("error screen: the technical message and the line number are never cut") {
    // Le plus long message que la flash garde, en mots de 12 lettres : la coupure entre deux mots perd de la place
    std::string message;
    while (message.size() < crash_dump::MSG_MAX_LEN - 1) {
        message += message.size() % 13 == 12 ? ' ' : 'x';
    }
    check_fits(string_view_utf8::MakeRAM(message.c_str()), el::crash_message, Font::small, is_multiline::yes);
    // Le message d'un défaut du processeur (crash_od3d.cpp), au plus long
    check_fits(string_view_utf8::MakeRAM("Imprecise data access error, imprecise, PC 08123456, LR 08123457, address 20001234, task:connect_client_"), el::crash_message, Font::small, is_multiline::yes);
    const std::string title(crash_dump::MSG_TITLE_MAX_LEN - 1, 'x');
    CHECK(("STACK_OVF " + title).size() < el::debug_size);
    check_fits(string_view_utf8::MakeRAM(("BSOD " + title).c_str()), el::debug, Font::small, is_multiline::no);
}
