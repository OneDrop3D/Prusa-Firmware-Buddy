/// @file
#include "screen_demo_od3d.hpp"

#include "perf_od3d.hpp"
#include "spinner_od3d.hpp"

#include <algorithm>
#include <new>
#include <cstdio>
#include <cstring>
#include <event/knob_event.hpp>
#include <FreeRTOS.h>
#include <i18n.h>
#include <ili9488.hpp>
#include <sound.hpp>
#include <timing.h>
#include <type_traits>

namespace od3d {

namespace {

    // Ce que le texte de l'écran ne voit pas : 7 modèles de page, l'un après l'autre dans la même place
    static_assert(std::is_trivially_destructible_v<demo::HomeModel> && std::is_trivially_destructible_v<demo::SettingsModel>);
    static_assert(std::is_trivially_destructible_v<demo::PrintModel> && std::is_trivially_destructible_v<demo::CalibrationModel>);
    static_assert(sizeof(ScreenEngineDemo) <= 2048, "la page d'essai reste petite (plan §7.5)");

    uint32_t ms_of(uint32_t us) {
        return (us + 500) / 1000;
    }

    /// Une ligne de plus dans out (après '\n' s'il y a déjà du texte), coupée à cols caractères et à la place qui reste
    /// (jamais au milieu d'un caractère) : une alerte trop large ne serait pas montrée du tout (ui::header)
    void add_line(std::array<char, 48> &out, const char *line, size_t cols) {
        size_t at = strnlen(out.data(), out.size() - 1);
        if (at && at + 1 < out.size()) {
            out[at++] = '\n';
        }
        for (size_t glyphs = 0; *line && glyphs < cols; ++glyphs) {
            const uint8_t c = uint8_t(*line);
            const size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (at + n >= out.size()) {
                break;
            }
            for (size_t i = 0; i < n && *line; ++i) {
                out[at++] = *line++;
            }
        }
        out[at] = '\0';
    }

    /// Tri par insertion : 20 valeurs, et std::sort coûte un demi-Ko de flash (plafond de la refonte : 85 %)
    constexpr void sort(std::array<uint32_t, ScreenEngineDemo::bench_draws> &a) {
        for (size_t i = 1; i < a.size(); ++i) {
            const uint32_t v = a[i];
            size_t j = i;
            for (; j && a[j - 1] > v; --j) {
                a[j] = a[j - 1];
            }
            a[j] = v;
        }
    }

    static_assert([] {
        std::array<uint32_t, ScreenEngineDemo::bench_draws> a {};
        for (size_t i = 0; i < a.size(); ++i) {
            a[i] = uint32_t((i * 7) % a.size()); // une permutation de 0 à 19
        }
        sort(a);
        for (size_t i = 0; i < a.size(); ++i) {
            if (a[i] != i) {
                return false;
            }
        }
        return true;
    }());

    /// La place du titre dans l'en-tête de ch, comptée comme ui::header() : la mesure y est écrite
    Rect16 title_of(const ui::Chrome &ch) {
        return ui::header_parts(ch.has_back, ch.compact, uint8_t(strnlen(ch.clock.data(), ch.clock.size()))).title;
    }

    /// La feuille d'essai : la page dessous, le nom de l'essai, la dernière mesure, « Fermer »
    class DemoSheet final : public ui::Sheet {
    public:
        DemoSheet(ui::Paint under, const void *under_model, const std::array<char, 48> &measure)
            : ui::Sheet(ui::SheetSize::small, paint, this, under, under_model)
            , text(measure)
            , close(this, ui::sheet_button(ui::SheetSize::small, 0, 1), 0) {
            close.SetFocus();
        }

    protected:
        void windowEvent(window_t *sender, GUI_event_t event, void *param) override {
            if (event == GUI_event_t::CHILD_CLICK) {
                close_dialog();
                return;
            }
            ui::Sheet::windowEvent(sender, event, param);
        }

    private:
        static void paint(ui::Canvas &c, const void *model) {
            const DemoSheet &s = *static_cast<const DemoSheet *>(model);
            ui::sheet(c, ui::SheetSize::small, { .tone = style::Tone::neutral, .title = ui::tr(N_("Display engine test\nThe new pages and their drawing time")), .text = ui::raw(s.text.data()) });
            ui::button(c, ui::sheet_button(ui::SheetSize::small, 0, 1), { .label = ui::tr(N_("Close")), .look = ui::Look::outline }, ui::state(s.focus(), 0));
        }

        std::array<char, 48> text;
        ui::Zone close;
    };

} // namespace

ScreenEngineDemo::ScreenEngineDemo()
    : ui::PageScreen(true, nullptr, nullptr, nullptr) // les pages d'essai gardent leur propre focus
    , content(this, style::page, 0)
    , back(this, ui::header_parts(true, false, 0).back, ui::tag_back) {
    show(0);
}

template <class Model>
void ScreenEngineDemo::set(Model &slot, Model (*build)(), ui::Paint page) {
    const std::array<char, 48> notice = shown ? shown->notice : std::array<char, 48> {}; // la mesure d'avant reste lisible
    new (&slot) Model(build()); // construit sur place : ni copie ni modèle temporaire sur la pile de l'interface
    shown = &slot.chrome;
    shown->notice = notice;
    paint = page;
    model = &slot;
}

void ScreenEngineDemo::show(uint8_t s) {
    step = s;
    switch (s) {
    case 0:
        set(models.home, demo::demo_home, ui::paint<demo::HomeModel, demo::draw_home>);
        break;
    case 1:
        set(models.files, demo::demo_files, ui::paint<demo::FilesModel, demo::draw_files>);
        break;
    case 2:
        set(models.print, demo::demo_print, ui::paint<demo::PrintModel, demo::draw_print>);
        break;
    case 4:
        set(models.list, demo::demo_list, ui::paint<demo::ListModel, demo::draw_list>);
        break;
    case 5:
    case animation:
        set(models.calibration, demo::demo_calibration, ui::paint<demo::CalibrationModel, demo::draw_calibration>);
        if (s == animation) {
            models.calibration.percent = -1; // l'anneau tourne
            models.calibration.axes[0].value = ui::raw(value.data());
            frames = 0;
            loop();
        }
        break;
    case 6:
        set(models.workshop, demo::demo_workshop, ui::paint<demo::WorkshopModel, demo::draw_workshop>);
        break;
    default: // 3 (Réglages) et les 20 dessins : la page du seuil de 200 ms (§3.10 du plan)
        set(models.settings, demo::demo_settings, ui::paint<demo::SettingsModel, demo::draw_settings>);
        bench_done = 0;
        bench_start_ms = ticks_ms();
        break;
    }
    back.enable(shown->has_back); // l'accueil n'a pas de flèche
    Invalidate(); // un dessin complet
}

void ScreenEngineDemo::loop() {
    if (step == bench && bench_done > 0 && bench_done < bench_draws && !IsInvalid() && !HasDialog()) {
        Invalidate(); // le dessin suivant de la série, au prochain tour de la boucle
    }
    if (step == animation) {
        shown->spin = spinner::step_at(ticks_ms());
        snprintf(value.data(), value.size(), "zeta 0.%03u", unsigned(80 + frames++ % 20));
        mark(layout::note(2)); // l'anneau
        mark(layout::column(layout::share_rows(layout::body(2), { 4, 5 }, 0), 2, 0)); // la valeur de l'axe X
    }
}

void ScreenEngineDemo::draw() {
    const bool whole = IsInvalid();
    const perf::Counters before = perf::counters;
    ili9488_forget_screen(); // style: rien n'est peint ici ; sans cet oubli, la même page redessinée ne repart pas et la mesure est fausse
    const uint32_t start = perf::cycles();
    ui::PageScreen::draw();
    const uint32_t us = perf::cycles_to_us(perf::cycles() - start);
    const uint32_t wait_us = perf::cycles_to_us(perf::counters.dma_cycles - before.dma_cycles);
    const unsigned windows = unsigned(perf::counters.windows - before.windows);
    if (windows == 0 || (!whole && step != animation)) {
        return; // rien d'envoyé, ou la place d'une feuille refermée : pas une mesure
    }

    // La mesure, à la place du titre, en deux lignes de la largeur du titre
    const Rect16 title = title_of(*shown);
    const size_t cols = title.Width() / style::char_w(style::font_body);
    const uint32_t heap = xPortGetFreeHeapSize();
    char line[32];
    StringViewUtf8Parameters<24> params;
    shown->notice[0] = '\0';
    if (step == bench && whole && bench_done < bench_draws) {
        bench_us[bench_done] = us;
        bench_wait_us[bench_done] = wait_us;
        ++bench_done;
    }
    if (step == bench && bench_done == bench_draws && whole) {
        // Triés sur place (la série est finie) : pas de copie sur la pile de l'interface
        std::array<uint32_t, bench_draws> &sorted = bench_us;
        std::array<uint32_t, bench_draws> &waits = bench_wait_us;
        sort(sorted);
        sort(waits);
        const uint32_t median = (sorted[bench_draws / 2 - 1] + sorted[bench_draws / 2]) / 2;
        snprintf(line, sizeof(line), "%lu/%lu/%lu ms", static_cast<unsigned long>(ms_of(sorted.front())), static_cast<unsigned long>(ms_of(median)),
            static_cast<unsigned long>(ms_of(sorted.back())));
        ui::Chrome &ch = *shown;
        add_line(ch.notice, line, cols);
        _("min/median/max").copyToRAM(line, sizeof(line));
        add_line(ch.notice, line, cols);
        perf::note_bench({
            .start_ms = bench_start_ms,
            .page = 4,
            .draws = bench_draws,
            .min_us = sorted.front(),
            .median_us = median,
            .max_us = sorted.back(),
            .median_wait_us = (waits[bench_draws / 2 - 1] + waits[bench_draws / 2]) / 2,
            .windows = uint16_t(windows),
            .frame = uint16_t(last_frame()),
            .heap_free = heap,
        });
        ++bench_done; // fini : la boucle ne relance plus rien
    } else {
        snprintf(line, sizeof(line), "%lu ms (DMA %lu)", static_cast<unsigned long>(ms_of(us)), static_cast<unsigned long>(ms_of(wait_us)));
        add_line(shown->notice, line, cols);
        if (step == bench && bench_done < bench_draws) {
            snprintf(line, sizeof(line), "%u/%u", unsigned(bench_done), unsigned(bench_draws));
        } else if (last_frame() == 0) {
            _("Slow, heap %u kB").formatted(params, unsigned(heap / 1024)).copyToRAM(line, sizeof(line));
        } else {
            _("%u win., heap %u kB").formatted(params, windows, unsigned(heap / 1024)).copyToRAM(line, sizeof(line));
        }
        add_line(shown->notice, line, cols);
    }
    // Dans le même dessin : une seule ligne de OD3D_UI.CSV par page. Sous un dialogue (écran de Prusa) : plus tard
    if (!HasDialog()) {
        ui::render(title, paint, model, ui::screen_sink);
    }
}

void ScreenEngineDemo::open_sheet() {
    DemoSheet sheet(paint, model, shown->notice);
    loop_until_closed_or_fsm(); // fermée aussi si une machine à états de Prusa passe au-dessus
}

void ScreenEngineDemo::windowEvent(window_t *sender, GUI_event_t event, void *param) {
    switch (event) {
    case GUI_event_t::KNOB: {
        auto &ctx = *static_cast<GuiEventContext *>(param);
        const int diff = ctx.event.value<gui_event::KnobEvent>().diff % steps;
        show(uint8_t((step + steps + diff) % steps));
        sound::play(SoundType::encoder_move);
        ctx.accept();
        return;
    }
    case GUI_event_t::CHILD_CLICK: // un toucher sur le contenu : le cran suivant ; sur la flèche : retour
        if (reinterpret_cast<uintptr_t>(param) == ui::tag_back) {
            close_screen();
        } else {
            show(uint8_t((step + 1) % steps));
        }
        return;
    case GUI_event_t::CLICK:
        open_sheet();
        return;
    case GUI_event_t::LOOP:
        loop();
        break;
    default:
        break;
    }
    ui::PageScreen::windowEvent(sender, event, param);
}

MI_ENGINE_DEMO::MI_ENGINE_DEMO()
    : IWindowMenuItem(_("Display engine test\nThe new pages and their drawing time"), &img::selftest_16x16, is_enabled_t::yes, is_hidden_t::no, expands_t::yes) {}

void MI_ENGINE_DEMO::click(IWindowMenu &) {
    open_screen<ScreenEngineDemo>();
}

} // namespace od3d
