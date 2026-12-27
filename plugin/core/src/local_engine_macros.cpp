// Macro slots of LocalEngine: the host parameters of the plugin.
//
// The audio side applies automation in the block it arrives in, through a table
// resolved on the control side (node index, parameter index, descriptor) and
// handed over with two atomic slots, as the engine hands over graphs. The
// control side then brings the graph document in step (and tells the UI), so a
// saved state and the editor show what the host did.

#include "hep/plugin/local_engine.hpp"

#include "hep/engine/sidechain.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace hep::plugin {

struct MacroTable {
    struct Target {
        ParamAddress address;
        ParamDescriptor descriptor; // copied: the table must not reach into the control side
        double lo = 0.0;
        double hi = 127.0;
        bool bypass = false;
    };
    std::uint64_t generation = 0;
    std::array<std::vector<Target>, kMacroSlots> slots;
};

namespace {

constexpr double kTravel = 127.0;
using json = nlohmann::json;

std::string checkSlot(const MacroSlot& slot) {
    if (slot.name.size() > kMaxMacroNameBytes) return "name too long";
    if (slot.targets.size() > kMaxMacroTargets) return "too many targets";
    for (const auto& t : slot.targets) {
        if (t.node.empty()) return "a target has no node";
        if (!t.bypass && t.param.empty()) return "a target has no parameter";
        const auto inRange = [](double v) { return std::isfinite(v) && v >= 0.0 && v <= kTravel; };
        if (!inRange(t.rangeLo) || !inRange(t.rangeHi)) return "range must be within 0..127";
    }
    return {};
}

json targetToJson(const MacroTarget& t) {
    if (t.bypass) return {{"node", t.node}, {"bypass", true}};
    return {{"node", t.node}, {"param", t.param}, {"range", {t.rangeLo, t.rangeHi}}};
}

// Empty error = parsed.
std::string slotFromJson(const json& j, MacroSlot& out) {
    out = {};
    if (const auto name = j.find("name"); name != j.end()) {
        if (!name->is_string()) return "name must be a string";
        out.name = name->get<std::string>();
    }
    const auto targets = j.find("targets");
    if (targets == j.end()) return {};
    if (!targets->is_array()) return "targets must be an array";
    for (const auto& t : *targets) {
        if (!t.is_object()) return "a target must be an object";
        MacroTarget target;
        const auto node = t.find("node");
        if (node == t.end() || !node->is_string()) return "a target needs a node";
        target.node = node->get<std::string>();
        const auto bypass = t.find("bypass");
        target.bypass = bypass != t.end() && bypass->is_boolean() && bypass->get<bool>();
        if (!target.bypass) {
            const auto param = t.find("param");
            if (param == t.end() || !param->is_string()) return "a target needs a param";
            target.param = param->get<std::string>();
            if (const auto range = t.find("range"); range != t.end()) {
                if (!range->is_array() || range->size() != 2 || !(*range)[0].is_number() || !(*range)[1].is_number()) {
                    return "range must be [lo, hi]";
                }
                target.rangeLo = (*range)[0].get<double>();
                target.rangeHi = (*range)[1].get<double>();
            }
        }
        out.targets.push_back(std::move(target));
    }
    return {};
}

std::string reply(const json& id, const char* type, const char* code = nullptr, const std::string& message = {}) {
    json r = {{"type", type}};
    if (!id.is_null()) r["id"] = id;
    if (code) {
        r["code"] = code;
        r["message"] = message;
    }
    return r.dump();
}

} // namespace

// --- control side ----------------------------------------------------------

Outcome LocalEngine::setMacro(std::uint32_t index, MacroSlot slot) {
    if (index >= kMacroSlots) return {false, "no macro slot " + std::to_string(index)};
    if (const auto error = checkSlot(slot); !error.empty()) return {false, error};
    {
        std::lock_guard lock(mutex_);
        macros_[index] = std::move(slot);
        rebuildMacroTable();
    }
    macrosChangedNow();
    return {true, {}};
}

MacroSlot LocalEngine::macro(std::uint32_t index) const {
    std::lock_guard lock(mutex_);
    return index < kMacroSlots ? macros_[index] : MacroSlot{};
}

double LocalEngine::macroValue(std::uint32_t index) const noexcept {
    return index < kMacroSlots ? macroValues_[index].load(std::memory_order_relaxed) : 0.0;
}

void LocalEngine::setMacrosChanged(std::function<void()> callback) {
    std::lock_guard lock(macrosChangedMutex_);
    macrosChanged_ = std::move(callback);
}

void LocalEngine::macrosChangedNow() {
    std::lock_guard lock(macrosChangedMutex_);
    if (macrosChanged_) macrosChanged_();
}

void LocalEngine::freeMacroTables() noexcept {
    delete activeTable_;
    activeTable_ = nullptr;
    delete pendingTable_.exchange(nullptr);
    delete retiredTable_.exchange(nullptr);
}

void LocalEngine::collectMacroTables() { delete retiredTable_.exchange(nullptr, std::memory_order_acq_rel); }

void LocalEngine::rebuildMacroTable() {
    auto table = std::make_unique<MacroTable>();
    table->generation = plane_->generation();
    for (std::uint32_t s = 0; s < kMacroSlots; ++s) {
        for (const auto& t : macros_[s].targets) {
            const auto node = plane_->nodeIndexOf(t.node);
            const NodeDescriptor* d = plane_->descriptorOf(t.node);
            if (!node || d == nullptr) continue; // not in this graph
            MacroTable::Target target;
            target.bypass = t.bypass;
            target.lo = t.rangeLo;
            target.hi = t.rangeHi;
            if (t.bypass) {
                target.address = ParamAddress{*node, kBypassParam};
            } else {
                const auto param = d->findParam(t.param);
                if (!param) continue;
                target.address = ParamAddress{*node, *param};
                target.descriptor = d->params[*param];
            }
            table->slots[s].push_back(std::move(target));
        }
    }
    macroGeneration_ = table->generation;
    collectMacroTables();
    delete pendingTable_.exchange(table.release(), std::memory_order_acq_rel); // one the audio side never took
}

void LocalEngine::rebuildIfGraphChanged() {
    if (plane_->generation() != macroGeneration_) rebuildMacroTable();
}

// The document and the UI catch up with what the host automated.
void LocalEngine::syncMacros(std::vector<std::string>& messages) {
    collectMacroTables();
    if (tempoDirty_.exchange(false, std::memory_order_acq_rel)) {
        const double bpm = plane_->setTempo(hostTempo_.load(std::memory_order_relaxed));
        messages.push_back(json{{"type", "tempo"}, {"bpm", bpm}}.dump());
    }
    const std::uint32_t dirty = macroDirty_.exchange(0, std::memory_order_acq_rel);
    for (std::uint32_t s = 0; s < kMacroSlots; ++s) {
        if ((dirty & (1u << s)) == 0) continue;
        const double v = macroValues_[s].load(std::memory_order_relaxed);
        for (const auto& t : macros_[s].targets) {
            if (t.bypass) {
                const auto out = plane_->setBypass(t.node, v >= 0.5);
                if (out.ok) messages.push_back(json{{"type", "bypass"}, {"node", t.node}, {"bypass", v >= 0.5}}.dump());
                continue;
            }
            const NodeDescriptor* d = plane_->descriptorOf(t.node);
            const auto param = d ? d->findParam(t.param) : std::nullopt;
            if (!param) continue;
            const double travel = (t.rangeLo + v * (t.rangeHi - t.rangeLo)) / kTravel;
            const auto out = plane_->setParam(t.node, t.param, paramFromNormalized(d->params[*param], travel));
            if (out.ok) messages.push_back(json{{"type", "param"}, {"node", t.node}, {"param", t.param}, {"value", out.value}}.dump());
        }
    }
}

std::string LocalEngine::macrosMessage() const {
    json list = json::array();
    for (std::uint32_t s = 0; s < kMacroSlots; ++s) {
        json targets = json::array();
        for (const auto& t : macros_[s].targets) targets.push_back(targetToJson(t));
        list.push_back({{"index", s}, {"name", macros_[s].name}, {"value", macroValues_[s].load()}, {"targets", targets}});
    }
    return json{{"type", "macros"}, {"macros", list}}.dump();
}

control::ProtocolHandler::Outgoing LocalEngine::handleMacro(std::string_view text) {
    const json msg = json::parse(text, nullptr, false);
    const json id = msg.is_object() && msg.contains("id") ? msg["id"] : json();
    const std::string type = msg.is_object() ? msg.value("type", "") : "";
    if (type == "macro.list") return {{macrosMessage()}, {}};
    const auto index = msg.find("index");
    if (index == msg.end() || !index->is_number_integer()) return {{reply(id, "error", "bad_request", "index must be an integer")}, {}};
    MacroSlot slot;
    if (const auto error = slotFromJson(msg, slot); !error.empty()) return {{reply(id, "error", "bad_request", error)}, {}};
    const auto i = index->get<long long>();
    if (i < 0 || i >= static_cast<long long>(kMacroSlots)) return {{reply(id, "error", "invalid_value", "no such macro slot")}, {}};
    if (const auto error = checkSlot(slot); !error.empty()) return {{reply(id, "error", "invalid_value", error)}, {}};
    macros_[static_cast<std::size_t>(i)] = std::move(slot);
    rebuildMacroTable();
    return {{reply(id, "ack")}, {macrosMessage()}};
}

void LocalEngine::macrosToState(json& state) const {
    json list = json::array();
    for (std::uint32_t s = 0; s < kMacroSlots; ++s) {
        const double v = macroValues_[s].load();
        if (macros_[s].targets.empty() && macros_[s].name.empty() && v == 0.0) continue;
        json targets = json::array();
        for (const auto& t : macros_[s].targets) targets.push_back(targetToJson(t));
        list.push_back({{"index", s}, {"name", macros_[s].name}, {"value", v}, {"targets", targets}});
    }
    state["macros"] = list;
}

// Empty error = applied. A state without "macros" clears every slot.
std::string LocalEngine::macrosFromState(const json& state, bool apply) {
    std::array<MacroSlot, kMacroSlots> slots{};
    std::array<double, kMacroSlots> values{};
    if (const auto list = state.find("macros"); list != state.end()) {
        if (!list->is_array()) return "macros must be an array";
        for (const auto& m : *list) {
            if (!m.is_object()) return "a macro must be an object";
            const auto index = m.find("index");
            if (index == m.end() || !index->is_number_integer() || index->get<long long>() < 0 ||
                index->get<long long>() >= static_cast<long long>(kMacroSlots)) {
                return "a macro has no valid index";
            }
            const auto i = static_cast<std::size_t>(index->get<long long>());
            if (const auto error = slotFromJson(m, slots[i]); !error.empty()) return error;
            if (const auto error = checkSlot(slots[i]); !error.empty()) return error;
            const auto value = m.find("value");
            if (value != m.end() && value->is_number()) values[i] = std::clamp(value->get<double>(), 0.0, 1.0);
        }
    }
    if (!apply) return {};
    macros_ = std::move(slots);
    for (std::uint32_t s = 0; s < kMacroSlots; ++s) macroValues_[s].store(values[s], std::memory_order_relaxed);
    return {};
}

// --- audio side ------------------------------------------------------------

void LocalEngine::adoptMacroTable() noexcept {
    if (retiredTable_.load(std::memory_order_acquire) != nullptr) return; // not collected yet: keep the current one
    MacroTable* next = pendingTable_.exchange(nullptr, std::memory_order_acq_rel);
    if (next == nullptr) return;
    retiredTable_.store(activeTable_, std::memory_order_release);
    activeTable_ = next;
}

void LocalEngine::beginBlock() noexcept {
    engine_->adoptChanges();
    adoptMacroTable();
}

void LocalEngine::setHostTempo(double bpm) noexcept {
    if (!std::isfinite(bpm)) return;
    const double clamped = std::clamp(bpm, kMinTempoBpm, kMaxTempoBpm);
    if (hostTempo_.exchange(clamped, std::memory_order_relaxed) == clamped) return;
    engine_->setTempo(clamped);
    tempoDirty_.store(true, std::memory_order_release);
}

void LocalEngine::setMacroValue(std::uint32_t index, double normalized) noexcept {
    if (index >= kMacroSlots || !std::isfinite(normalized)) return;
    const double v = std::clamp(normalized, 0.0, 1.0);
    macroValues_[index].store(v, std::memory_order_relaxed);
    macroDirty_.fetch_or(1u << index, std::memory_order_acq_rel);
    if (activeTable_ == nullptr) return;
    for (const auto& t : activeTable_->slots[index]) {
        const double value = t.bypass ? (v >= 0.5 ? 1.0 : 0.0)
                                      : paramFromNormalized(t.descriptor, (t.lo + v * (t.hi - t.lo)) / kTravel);
        engine_->setParamNow(activeTable_->generation, t.address, value);
    }
}

} // namespace hep::plugin
