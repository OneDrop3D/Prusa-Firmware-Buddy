// OneDrop3D : recopié tel quel dans ili9488.cpp, entre ili9488_get_block() et ili9488_fill_rect_color_fast(), par
// son #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code). Il lit le tampon static du pilote.
uint8_t *ili9488_read_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    debug_assert(!ili9488_buff_borrowed && "Buffer lent to someone");

    const size_t size = size_t(w) * h * 3;
    if (!w || !h || x + w > ILI9488_COLS || y + h > ILI9488_ROWS || size > sizeof(ili9488_buff)) {
        return NULL;
    }
    ili9488_cmd_caset(x, x + w - 1);
    ili9488_cmd_raset(y, y + h - 1);
    ili9488_cmd_ramrd(ili9488_buff, size); // seulement la fenêtre : ili9488_get_block lit toujours tout le tampon
    return ili9488_buff;
}

