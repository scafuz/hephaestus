// Host parameters (CLAP params extension): the 16 macro slots of LocalEngine.
// Ids are the slot numbers, stable across versions; the name is the slot's own
// when it has one, else "Macro <n>", and the host rescans when it changes.

#include "hep_plugin.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace hep::plugin {
namespace {

HepPlugin* self(const clap_plugin_t* p) { return static_cast<HepPlugin*>(p->plugin_data); }

bool valueToText(const clap_plugin_t*, clap_id id, double value, char* out, std::uint32_t size) {
    if (id >= kMacroSlots || size == 0) return false;
    std::snprintf(out, size, "%.0f %%", std::clamp(value, 0.0, 1.0) * 100.0);
    return true;
}

bool textToValue(const clap_plugin_t*, clap_id id, const char* text, double* value) {
    if (id >= kMacroSlots || text == nullptr) return false;
    char* end = nullptr;
    const double percent = std::strtod(text, &end);
    if (end == text) return false;
    *value = std::clamp(percent / 100.0, 0.0, 1.0);
    return true;
}

} // namespace

bool HepPlugin::paramInfo(std::uint32_t index, clap_param_info_t* info) {
    if (index >= kMacroSlots) return false;
    const MacroSlot slot = engine_->macro(index);
    *info = {};
    info->id = index;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE;
    info->min_value = 0.0;
    info->max_value = 1.0;
    info->default_value = 0.0;
    if (slot.name.empty()) {
        std::snprintf(info->name, sizeof(info->name), "Macro %u", index + 1);
    } else {
        std::snprintf(info->name, sizeof(info->name), "%s", slot.name.c_str());
    }
    std::snprintf(info->module, sizeof(info->module), "Macros");
    return true;
}

// Parameter and transport events; the caller runs the audio up to each event's time.
void HepPlugin::applyEvent(const clap_event_header_t* event) {
    if (event->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    if (event->type == CLAP_EVENT_PARAM_VALUE) {
        const auto* e = reinterpret_cast<const clap_event_param_value_t*>(event);
        engine_->setMacroValue(e->param_id, e->value);
    } else if (event->type == CLAP_EVENT_TRANSPORT) {
        const auto* e = reinterpret_cast<const clap_event_transport_t*>(event);
        if (e->flags & CLAP_TRANSPORT_HAS_TEMPO) engine_->setHostTempo(e->tempo);
    }
}

// Outside process(): the host sends values while we do not run (audio thread if active, else main).
void HepPlugin::flush(const clap_input_events_t* in) {
    engine_->beginBlock();
    const std::uint32_t n = in->size(in);
    for (std::uint32_t i = 0; i < n; ++i) applyEvent(in->get(in, i));
}

void HepPlugin::onMacrosChanged() {
    macrosChangedPending_ = true;
    host_->request_callback(host_);
}

void HepPlugin::rescanParams() {
    if (!macrosChangedPending_.exchange(false)) return;
    const auto* params = static_cast<const clap_host_params_t*>(host_->get_extension(host_, CLAP_EXT_PARAMS));
    if (params && params->rescan) params->rescan(host_, CLAP_PARAM_RESCAN_INFO | CLAP_PARAM_RESCAN_TEXT | CLAP_PARAM_RESCAN_VALUES);
}

const void* HepPlugin::paramsExtension() {
    static const clap_plugin_params_t params = {
        [](const clap_plugin_t*) { return kMacroSlots; },
        [](const clap_plugin_t* p, std::uint32_t index, clap_param_info_t* info) { return self(p)->paramInfo(index, info); },
        [](const clap_plugin_t* p, clap_id id, double* value) {
            if (id >= kMacroSlots) return false;
            *value = self(p)->engine_->macroValue(id);
            return true;
        },
        valueToText,
        textToValue,
        [](const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t*) { self(p)->flush(in); },
    };
    return &params;
}

} // namespace hep::plugin
