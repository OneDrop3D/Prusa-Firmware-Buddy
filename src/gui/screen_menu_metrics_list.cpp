#include "screen_menu_metrics_list.hpp"

#include <sound.hpp>
#include <metric_handlers.h>
#include <ScreenHandler.hpp>
#include <utils/string_builder.hpp>

using namespace screen_menu_metrics_list;

MI_METRIC::MI_METRIC(metric_t *metric)
    : WI_ICON_SWITCH_OFF_ON_t(metric->enabled, {})
    , metric_(metric) //
{
    StringBuilder sb(label_);
    sb.append_printf("%3i %s", metric - metric_get_iterator_begin() + 1, metric->name);
    SetLabel(string_view_utf8::MakeRAM(label_.data()));
}

void MI_METRIC::OnChange(size_t) {
    metric_->enabled = value();
}

WindowMenuMetricsList::WindowMenuMetricsList(window_t *parent, Rect16 rect)
    : WindowMenuVirtual(parent, rect, CloseScreenReturnBehavior::yes) {
    setup_items();
}

int WindowMenuMetricsList::item_count() const {
    return metric_get_iterator_end() - metric_get_iterator_begin(); // OneDrop3D : pas de ligne « Retour », l'en-tête a déjà sa flèche
}

void WindowMenuMetricsList::setup_item(ItemVariant &variant, int index) {
    variant.emplace<MI_METRIC>(metric_get_iterator_begin() + index);
}

ScreenMenuMetricsList::ScreenMenuMetricsList()
    : ScreenMenuBase(nullptr, _("METRICS LIST"), EFooter::Off) {
}
