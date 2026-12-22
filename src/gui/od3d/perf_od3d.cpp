/// @file
#include "perf_od3d.hpp"
#include "theme_od3d.hpp"

#include <array>
#include <config_store/store_instance.hpp>
#include <cstdio>
#include <device/hal.h>
#include <feature/od3d/force_probe_od3d.hpp>
#include <FreeRTOS.h>
#include <freertos/critical_section.hpp>
#include <heap.h>
#include <malloc.h>
#include <option/has_touch.h>
#include <timing.h>
#include <version/version.hpp>
#if HAS_TOUCH()
    #include <hw/touchscreen/touchscreen.hpp>
#endif

/// newlib nano : blocs libres, dans l'ordre des adresses
struct FreeChunk {
    long size;
    FreeChunk *next;
};
extern "C" FreeChunk *__malloc_free_list;

namespace od3d::perf {

Counters counters;
Usb usb;

uint32_t cycles() {
    return DWT->CYCCNT; // actif dans toutes les compilations (main.cpp)
}

namespace {

    constexpr size_t ring_rows = 16; // 16 × 44 o en RAM (64 avant : 1,3 Ko rendus au tas, 25/11 ; icônes : +8 o, 09/12)

    // Tas libre le plus bas vu à la fin d'un dessin (écran bleu « Out of heap memory » du 25/11). La part que newlib n'a
    // jamais prise (heap_bytes_remaining) ne fait que baisser : elle est déjà son plus bas, toutes tâches comprises
    uint32_t heap_free_min = UINT32_MAX;

    std::array<Row, ring_rows> rows;
    uint32_t written = 0; ///< lignes écrites depuis le dernier vidage (la dernière est rows[(written - 1) % ring_rows])
    bool dumping = false;

    Counters at_begin;
    theme::Reads art_at_begin;
    bool whole = false;
    uint32_t begin_cycles = 0;
    uint32_t begin_ms = 0;
    Cause input_cause = Cause::none;
    uint32_t input_us = 0;
    uint32_t input_count = 0;
    uint32_t last_tick_us = 0; ///< tour précédent de gui_loop (0 : pas encore)
    uint32_t longest_gap_us = 0;
    uint32_t last_touch_ms = 0; ///< relevé précédent du tactile (0 : pas encore)
    uint32_t longest_touch_gap_ms = 0; ///< depuis le dernier vidage
    uint32_t touch_ghosts = 0; ///< depuis le démarrage

    // Images d'une page (note_images) : ce que valaient l'heure et les compteurs de la clé à la dernière entrée
    uint32_t asked_ms = 0;
    Usb usb_when_asked;
    uint32_t gap_since_asked_us = 0;
    uint32_t gap_since_dump_us = 0; ///< toutes pages comprises
    std::array<uint16_t, size_t(Prep::_count)> preps {};

    uint16_t sat16(uint32_t v) {
        return uint16_t(std::min<uint32_t>(v, UINT16_MAX));
    }

    /// Plus grand bloc que malloc peut donner sans repli : le tas libre peut être morcelé. Lit la liste des blocs libres de
    /// newlib nano (nano-mallocr.c) sous son verrou, sans rien prendre
    uint32_t largest_free_block() {
        uint32_t largest = heap_bytes_remaining();
        __malloc_lock(_REENT);
        for (const FreeChunk *c = __malloc_free_list; c; c = c->next) {
            largest = std::max<uint32_t>(largest, c->size);
        }
        __malloc_unlock(_REENT);
        return largest;
    }

} // namespace

uint32_t cycles_to_us(uint32_t c) {
    return c / (SystemCoreClock / 1000000);
}

uint32_t inputs() {
    return input_count;
}

void loop_tick() {
    const uint32_t now = ticks_us();
    if (last_tick_us) {
        const uint32_t gap = now - last_tick_us;
        longest_gap_us = std::max(longest_gap_us, gap);
        gap_since_asked_us = std::max(gap_since_asked_us, gap);
        gap_since_dump_us = std::max(gap_since_dump_us, gap);
    }
    last_tick_us = now;
}

uint32_t take_longest_gap_us() {
    const uint32_t gap = longest_gap_us;
    longest_gap_us = 0;
    return gap;
}

void touch_read() {
    const uint32_t now = ticks_ms();
    if (last_touch_ms) {
        longest_touch_gap_ms = std::max(longest_touch_gap_ms, now - last_touch_ms);
    }
    last_touch_ms = now;
}

void touch_ghost() {
    ++touch_ghosts;
}

void input(Cause cause) {
    ++input_count;
    asked_ms = ticks_ms();
    usb_when_asked = usb;
    gap_since_asked_us = 0;
    if (input_cause == Cause::none) { // la première entrée pas encore dessinée : la latence part d'elle
        input_cause = cause;
        input_us = ticks_us();
    }
}

void drop_input() {
    input_cause = Cause::none;
}

void note_whole() {
    whole = true;
}

void draw_begin() {
    at_begin = counters;
    art_at_begin = theme::reads;
    whole = false;
    begin_ms = ticks_ms();
    begin_cycles = cycles();
}

void draw_end(uint32_t screen) {
    const uint32_t draw_cycles = cycles() - begin_cycles;
    heap_free_min = std::min<uint32_t>(heap_free_min, xPortGetFreeHeapSize());
    const Row row {
        .t_ms = begin_ms,
        .screen = screen,
        .draw_us = cycles_to_us(draw_cycles),
        .bytes = counters.bytes - at_begin.bytes,
        .dma_wait_us = cycles_to_us(counters.dma_cycles - at_begin.dma_cycles),
        .windows = sat16(counters.windows - at_begin.windows),
        .span_ms = sat16(cycles_to_us(draw_cycles) / 1000),
        .input_10us = input_cause == Cause::none ? uint16_t(0) : sat16((ticks_us() - input_us) / 10),
        .draws = 1,
        .cause = input_cause,
        .art_bytes = theme::reads.bytes - art_at_begin.bytes,
        .art_reads = sat16(theme::reads.count - art_at_begin.count),
        .whole = whole,
        .res_reads = sat16(counters.res_reads - at_begin.res_reads),
        .res_us = cycles_to_us(counters.res_cycles - at_begin.res_cycles),
    };
    input_cause = Cause::none;
    if (row.bytes == 0) {
        return; // invalidé mais rien d'envoyé
    }
    const uint32_t end_ms = begin_ms + row.span_ms;
    freertos::CriticalSection lock; // M2010 lit l'anneau depuis le fil de Marlin
    if (dumping) {
        return;
    }
    if (written == 0 || !merge(rows[(written - 1) % ring_rows], row, end_ms)) {
        rows[written++ % ring_rows] = row;
    }
}

void note(Step step, uint32_t start_ms, uint32_t us, const Usb &delta) {
    const Row piece {
        .t_ms = start_ms,
        .screen = uint32_t(step) | delta.split << 8,
        .draw_us = us,
        .bytes = delta.sectors * 512,
        .dma_wait_us = delta.us,
        .windows = sat16(delta.commands),
        .span_ms = sat16(ticks_ms() - start_ms),
        .input_10us = sat16(us / 10),
        .draws = 1,
        .cause = Cause::usb,
    };
    freertos::CriticalSection lock; // M2010 lit l'anneau depuis le fil de Marlin
    if (dumping) {
        return;
    }
    // Les dessins de la carte (ligne « durée · grammes ») s'intercalent entre ses tranches : sa ligne est cherchée parmi
    // les dernières ; la lecture d'avance, dans tout l'anneau
    for (uint32_t back = 1; back <= std::min<uint32_t>(written, step == Step::ahead ? ring_rows : 4); ++back) {
        if (merge_step(rows[(written - back) % ring_rows], piece)) {
            return;
        }
    }
    rows[written++ % ring_rows] = piece;
}

void note_images(Step page, uint32_t shown_ms) {
    // Une page venue sans geste (démarrage, délai des menus) : depuis son affichage
    const uint32_t since_input = shown_ms - asked_ms;
    const bool asked = asked_ms && since_input < 2000;
    const uint32_t start_ms = asked ? asked_ms : shown_ms;
    Row row {
        .t_ms = start_ms,
        .screen = uint32_t(page),
        .draw_us = (shown_ms - start_ms) * 1000,
        .bytes = 0,
        .dma_wait_us = 0,
        .windows = 0,
        .span_ms = sat16(ticks_ms() - start_ms),
        .input_10us = sat16(gap_since_asked_us / 10),
        .draws = 1,
        .cause = Cause::usb,
    };
    if (asked) {
        const Usb read = usb - usb_when_asked;
        row.bytes = read.sectors * 512;
        row.dma_wait_us = read.us;
        row.windows = sat16(read.commands);
    }
    freertos::CriticalSection lock;
    if (!dumping) {
        rows[written++ % ring_rows] = row;
    }
}

void note_prep(Prep what) {
    uint16_t &n = preps[size_t(what)];
    n += n < UINT16_MAX;
}

void note_bench(const Bench &b) {
    const Row row {
        .t_ms = b.start_ms,
        .screen = b.page,
        .draw_us = b.median_us,
        .bytes = b.heap_free,
        .dma_wait_us = b.median_wait_us,
        .windows = b.windows,
        .span_ms = sat16(ticks_ms() - b.start_ms),
        .input_10us = 0,
        .draws = b.draws,
        .cause = Cause::bench,
        .art_bytes = b.min_us,
        .res_reads = b.frame,
        .res_us = b.max_us,
    };
    freertos::CriticalSection lock;
    if (!dumping) {
        rows[written++ % ring_rows] = row;
    }
}

void note_heap(uint32_t free_before, uint32_t free_after, uint8_t caches, uint8_t thumbs_kb) {
    const Row row {
        .t_ms = ticks_ms(),
        .screen = uint32_t(Step::heap),
        .draw_us = 0,
        .bytes = free_before,
        .dma_wait_us = free_after,
        .windows = caches,
        .span_ms = 0,
        .input_10us = 0,
        .draws = thumbs_kb,
        .cause = Cause::heap,
    };
    freertos::CriticalSection lock;
    if (!dumping) {
        rows[written++ % ring_rows] = row;
    }
}

bool dump(const char *path) {
    FILE *probe = fopen(path, "r");
    const bool fresh = !probe;
    if (probe) {
        fclose(probe);
    }
    FILE *f = fopen(path, "a");
    if (!f) {
        return false;
    }
    uint32_t count;
    {
        freertos::CriticalSection lock;
        dumping = true; // l'interface n'écrit plus dans l'anneau
        count = written;
    }
    const uint32_t kept = std::min<uint32_t>(count, ring_rows);
    bool ok = true;
    if (fresh) {
        ok &= force_probe::csv_printf(f, "t_ms,screen,cause,input_ms,draws,span_ms,draw_us,bytes,windows,dma_wait_us,art_reads,art_bytes,whole,res_reads,res_us\n") > 0;
    }
    ok &= force_probe::csv_printf(f, "# OneDrop3D UI %s, at %lu ms, %lu rows, %lu lost\n", version::project_version_full,
              static_cast<unsigned long>(ticks_ms()), static_cast<unsigned long>(kept), static_cast<unsigned long>(count - kept))
        > 0;
    ok &= force_probe::csv_printf(f, "# heap free now %lu B, lowest at a draw %lu B, never used %lu B of %lu B\n",
              static_cast<unsigned long>(xPortGetFreeHeapSize()), static_cast<unsigned long>(heap_free_min),
              static_cast<unsigned long>(heap_bytes_remaining()), static_cast<unsigned long>(heap_total_size()))
        > 0;
    ok &= force_probe::csv_printf(f, "# heap: largest free block %lu B; loop: longest gap %lu ms since the last dump\n",
              static_cast<unsigned long>(largest_free_block()), static_cast<unsigned long>(gap_since_dump_us / 1000))
        > 0;
    gap_since_dump_us = 0;
    ok &= force_probe::csv_printf(f, "# thumbs since start: %u kept, %u no picture, %u no heap, %u flash refused, %u unreadable, %u stopped\n",
              unsigned(preps[0]), unsigned(preps[1]), unsigned(preps[2]), unsigned(preps[3]), unsigned(preps[4]), unsigned(preps[5]))
        > 0;
    // Onglet Imprimer (AUDIT_PERF_IMPRIMER.md) : lignes « u » et « h », colonnes réutilisées. Trois lignes : csv_printf
    // coupe à 255 caractères, et la ligne d'avant (404) perdait sa fin et son retour à la ligne (09/12)
    ok &= force_probe::csv_printf(f, "# u: screen=step (1 folder 2 card 3 page 4 preview 5 preview image 6 stored 7 store write "
                                     "8 read ahead 9 tab shown 10 stall)+256*split reads\n")
        > 0;
    // Du geste aux images (22/12) : le résultat attendu tient dans ces lignes
    ok &= force_probe::csv_printf(f, "# u: 3 files 11 home 12 before print 13 printing: span_ms=touch to all pictures, draw_us=touch to page start, "
                                     "input_ms=longest loop gap, bytes/windows=USB since touch\n")
        > 0;
    ok &= force_probe::csv_printf(f, "# u: draw_us=work, input_ms=longest slice, draws=slices, bytes=read, windows=USB reads, "
                                     "dma_wait_us=USB wait; steps 3 and 10: input_ms=longest wait between two UI loops\n")
        > 0;
    ok &= force_probe::csv_printf(f, "# h: bytes=free heap before, dma_wait_us=after, windows=1 folder 2 infos 4 thumbs, draws=thumbs KB\n") > 0;
    // Page d'essai de l'affichage (T101) : une série de dessins complets de la même page
    ok &= force_probe::csv_printf(f, "# b: display engine test, screen=page, draws=full draws, draw_us=median, art_bytes=min us, res_us=max us, "
                                     "dma_wait_us=median DMA wait\n")
        > 0;
    ok &= force_probe::csv_printf(f, "# b: windows=per draw, res_reads=frame bytes (0: no heap, slow path), bytes=free heap\n") > 0;
    // Thème (08/12 au soir) : lectures et octets de son illustration, whole=1 pour un écran entier (changement de page).
    // Un fichier commencé avant n'a pas ces trois colonnes dans son en-tête : l'effacer pour repartir d'un en-tête juste
    ok &= force_probe::csv_printf(f, "# art_reads, art_bytes: theme picture read from external flash; whole=1: full-screen draw (page change)\n") > 0;
    // Icônes (09/12) : deux colonnes de plus à la fin ; decode_ui_csv.py aligne les lignes d'un fichier commencé avant
    ok &= force_probe::csv_printf(f, "# res_reads, res_us: icon reads from /system/res/qoi.data and time spent seeking and reading them\n") > 0;
    // T111 : la vitesse du lien avec l'écran (la colonne black_ms du changement de page « éclair » est partie avec lui, T135)
    ok &= force_probe::csv_printf(f, "# lcd spi %s\n", config_store().reduce_display_baudrate.get() ? "21 MHz (Low)" : "42 MHz (High)") > 0;
    // T169b : relevé pendant les dessins ; un écart long reste possible hors dessin (lecture de la clé dans un LOOP...).
    // T169d : contacts rejetés (tactile coupé 5 s chacun) et erreurs I2C du contrôleur, depuis le démarrage
#if HAS_TOUCH()
    const unsigned long touch_errors = touchscreen.total_read_error_count();
#else
    const unsigned long touch_errors = 0;
#endif
    ok &= force_probe::csv_printf(f, "# touch: longest gap between two reads %lu ms; since start: %lu ghost touches ignored (touch off 5 s each), %lu read errors\n",
              static_cast<unsigned long>(longest_touch_gap_ms), static_cast<unsigned long>(touch_ghosts), touch_errors)
        > 0;
    longest_touch_gap_ms = 0;
    for (uint32_t i = count - kept; i < count; ++i) {
        const Row &r = rows[i % ring_rows];
        char input[12] = "";
        if (r.cause == Cause::knob || r.cause == Cause::touch || r.cause == Cause::usb) {
            snprintf(input, sizeof(input), "%u.%02u", unsigned(r.input_10us / 100), unsigned(r.input_10us % 100));
        }
        static constexpr char cause_letter[] = { '-', 'k', 't', 'u', 'h', 'b' };
        ok &= force_probe::csv_printf(f, "%lu,0x%08lx,%c,%s,%u,%u,%lu,%lu,%u,%lu,%u,%lu,%u,%u,%lu\n", static_cast<unsigned long>(r.t_ms),
                  static_cast<unsigned long>(r.screen), cause_letter[uint8_t(r.cause)], input, unsigned(r.draws), unsigned(r.span_ms),
                  static_cast<unsigned long>(r.draw_us), static_cast<unsigned long>(r.bytes), unsigned(r.windows),
                  static_cast<unsigned long>(r.dma_wait_us), unsigned(r.art_reads), static_cast<unsigned long>(r.art_bytes), unsigned(r.whole),
                  unsigned(r.res_reads), static_cast<unsigned long>(r.res_us))
            > 0;
    }
    ok &= fclose(f) == 0;
    freertos::CriticalSection lock;
    written = 0;
    dumping = false;
    return ok;
}

} // namespace od3d::perf
