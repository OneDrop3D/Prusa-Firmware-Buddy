// OneDrop3D : recopié tel quel dans ili9488.cpp, entre ili9488_draw_from_buffer() et ili9488_draw_qoi_ex(), par son
// #include, à la même place. Il lit les variables static du pilote (tampon, drapeaux, tâche, SPI, tiles).
void ili9488_draw_bands(Rect16 rect, ili9488_band_fn fill, const void *ctx) {
    debug_assert(!ili9488_buff_borrowed && "Buffer lent to someone");
    debug_assert_correct_task();

    // BFW-6328 Some displays possibly problematic with higher baudrate, reduce 40 -> 20 MHz
    // Pris pour toute la fonction : aucune garde ne doit changer le diviseur pendant un envoi DMA
    SPIBaudRatePrescalerGuard _g(spi_handle_lcd, SPI_BAUDRATEPRESCALER_4, reduce_display_baudrate);

    constexpr size_t half = sizeof(ili9488_buff) / 2; // 2 880 o, deux lignes de l'écran
    // Bandes d'un huitième de l'image, 4 lignes au moins : la dernière, envoyée sans calcul en face, reste courte. Un
    // petit rectangle (marge de 2 × 46, coin de 12 × 12) part d'un seul envoi, au lieu de 10 ou 3 (09/12)
    const int rows = rect.Width() * rect.Height() * 3 <= int(half) ? std::max(1, int(rect.Height()))
                                                                    : std::max(1, std::min(int(half / 3) / rect.Width(), std::max(4, rect.Height() / 8)));
    const bool dma = (ili9488_flg & ILI9488_FLG_DMA) && !(ili9488_flg & ILI9488_FLG_SAFE);
    bool sending = false;
    const auto wait = [&] {
        if (sending) {
            const uint32_t wait_start = od3d::perf::cycles();
            osSignalWait(ILI9488_SIG_SPI_TX, osWaitForever);
            od3d::perf::counters.dma_cycles += od3d::perf::cycles() - wait_start;
            sending = false;
        }
    };

    // Un parasite sur le câble peut abîmer un point sans qu'on le sache : chaque page renvoie quelques lignes quoi qu'il
    // arrive, à tour de rôle (toute la page en 30 changements), pour que le défaut ne reste pas
    if (rect.Height() > ILI9488_ROWS / 2) {
        static uint8_t turn = 0;
        const int y = rect.Top() + turn++ % 30 * 8;
        tiles.forget(rect.Left(), y, rect.Right(), y + 7);
    }

    // Ce qui est déjà à l'écran n'est pas renvoyé (screen_tiles_od3d.hpp) : une bande part des premières aux dernières
    // colonnes qui changent. Tant qu'elles restent les mêmes d'une bande à la suivante, les bandes se suivent dans la même
    // fenêtre, ouverte jusqu'au bas du rectangle (CS reste bas sur xBuddy, comme fill_rect)
    od3d::ScreenTiles::Span window { 0, -1 };
    int next = 0; // la ligne que la fenêtre ouverte attend
    uint8_t *out = ili9488_buff;
    for (int y = rect.Top(), end; y <= rect.Bottom(); y = end) {
        end = od3d::ScreenTiles::aligned_end(y, std::min(y + rows, rect.Bottom() + 1));
        const Rect16 band(rect.Left(), y, rect.Width(), end - y);
        fill(ctx, out, band); // pendant que l'autre moitié part
#if HAS_TOUCH()
        touchscreen.update_during_draw(); // T169b : le tactile relevé pendant le dessin, toutes les 10 ms au plus
#endif
        od3d::ScreenTiles::Span part = tiles.note(out, band);
        if (!dma) {
            part = { band.Left(), band.Right() }; // écran rouge : tout part
        }
        if (part.empty()) {
            continue; // rien n'est parti : la même moitié du tampon sert à la bande suivante
        }
        // Les colonnes à envoyer se rangent l'une contre l'autre au début du tampon
        const int stride = band.Width() * 3, bytes = (part.right - part.left + 1) * 3;
        uint8_t *const data = out + (part.left - band.Left()) * 3;
        for (int row = 1; row < band.Height() && bytes != stride; ++row) {
            memmove(data + row * bytes, data + row * stride, bytes);
        }
        const uint16_t size = band.Height() * bytes;
        od3d::perf::counters.bytes += size;
        wait();
        if (part.left != window.left || part.right != window.right || y != next) {
            if (part.left != window.left || part.right != window.right) {
                ++od3d::perf::counters.windows;
                ili9488_cmd_range(CMD_CASET, part.left, part.right);
                window = part;
            }
            ili9488_cmd_range(CMD_RASET, y, rect.Bottom());
            ili9488_cmd_ramwr(0, 0);
            ili9488_set_rs();
        }
        next = end;
        if (dma) {
            osSignalSet(ili9488_task_handle, ILI9488_SIG_SPI_TX); // vide un signal resté levé, comme ili9488_spi_wr_bytes
            osSignalWait(ILI9488_SIG_SPI_TX, osWaitForever);
            debug_assert(can_be_used_by_dma(data));
            sending = HAL_SPI_Transmit_DMA(spi_handle_lcd, data, size) == HAL_OK; // refusé : pas d'attente sans fin
            if (!sending) {
                tiles.forget(part.left, y, part.right, end - 1);
                next = 0; // la fenêtre n'a pas avancé : la bande suivante la rouvre
            }
        } else {
            HAL_SPI_Transmit(spi_handle_lcd, data, size, HAL_MAX_DELAY); // mode sûr (écran rouge)
        }
        out = out == ili9488_buff ? ili9488_buff + half : ili9488_buff;
    }
    wait(); // rien ne reste en vol au retour : le tampon et le bus sont libres pour les autres
    ili9488_set_cs();
}

void ili9488_forget_screen() {
    tiles.forget(0, 0, ILI9488_COLS - 1, ILI9488_ROWS - 1);
}
