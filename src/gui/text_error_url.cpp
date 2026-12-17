#include <gui/text_error_url.hpp>

#include <common/error_code_mangle.hpp>
#include <utils/string_builder.hpp>
#include <feature/od3d/crash_math_od3d.hpp>

TextErrorUrlWindow::TextErrorUrlWindow(window_t *parent, Rect16 rect, ErrCode ec)
    : TextErrorUrlWindow(parent, rect) {
    set_error_code(ec);
}

TextErrorUrlWindow::TextErrorUrlWindow(window_t *parent, Rect16 rect)
    : window_text_t { parent, rect, is_multiline::no } {
}

void TextErrorUrlWindow::set_error_code(ErrCode ec) {
    if (const uint16_t code = uint16_t(ec); od3d::crash::is_our_code(code)) { // OneDrop3D
        StringBuilder { buffer }.append_printf("%s%u", od3d::crash::link, code);
    } else {
        StringBuilder { buffer }.append_printf("prusa.io/%05u", map_error_code(ec));
    }
    SetText(string_view_utf8::MakeRAM(buffer.data()));
    Invalidate();
}
