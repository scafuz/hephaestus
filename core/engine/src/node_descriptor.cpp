#include "hep/engine/node_descriptor.hpp"

#include <cmath>
#include <set>

namespace hep {

ParamDescriptor continuousParam(std::string id, std::string name, std::string unit, double minValue,
                                double maxValue, double defaultValue, double smoothingMs) {
    ParamDescriptor p;
    p.id = std::move(id);
    p.name = std::move(name);
    p.unit = std::move(unit);
    p.type = ParamType::Continuous;
    p.minValue = minValue;
    p.maxValue = maxValue;
    p.defaultValue = defaultValue;
    p.smoothingMs = smoothingMs;
    return p;
}

ParamDescriptor boolParam(std::string id, std::string name, bool defaultValue, double smoothingMs) {
    ParamDescriptor p = continuousParam(std::move(id), std::move(name), "", 0.0, 1.0, defaultValue ? 1.0 : 0.0,
                                        smoothingMs);
    p.type = ParamType::Bool;
    p.step = 1.0;
    p.decimals = 0;
    return p;
}

ParamDescriptor enumParam(std::string id, std::string name, std::vector<std::string> labels,
                          std::uint32_t defaultIndex) {
    const double last = labels.empty() ? 0.0 : static_cast<double>(labels.size() - 1);
    ParamDescriptor p = continuousParam(std::move(id), std::move(name), "", 0.0, last, defaultIndex, 0.0);
    p.type = ParamType::Enum;
    p.step = 1.0;
    p.decimals = 0;
    p.enumLabels = std::move(labels);
    return p;
}

ParamDescriptor triggerParam(std::string id, std::string name) {
    ParamDescriptor p = continuousParam(std::move(id), std::move(name), "", 0.0, 1.0, 0.0, 0.0);
    p.type = ParamType::Trigger;
    p.step = 1.0;
    p.decimals = 0;
    p.automatable = false;
    return p;
}

namespace {

void checkParam(const ParamDescriptor& p, std::vector<std::string>& out) {
    const std::string where = "param '" + p.id + "': ";
    if (p.id.empty() || p.name.empty()) out.push_back(where + "id and name are required");
    if (!std::isfinite(p.minValue) || !std::isfinite(p.maxValue) || !(p.minValue < p.maxValue)) {
        out.push_back(where + "needs finite min < max");
    }
    if (!p.contains(p.defaultValue)) out.push_back(where + "default outside [min, max]");
    if (p.taper == ParamTaper::Logarithmic && p.minValue <= 0.0) out.push_back(where + "logarithmic taper needs min > 0");
    if (p.step < 0.0) out.push_back(where + "negative step");
    if (p.type == ParamType::Enum &&
        (p.enumLabels.size() < 2 || p.minValue != 0.0 || p.maxValue != static_cast<double>(p.enumLabels.size() - 1))) {
        out.push_back(where + "enum needs >= 2 labels and range [0, labels-1]");
    }
    if (p.type != ParamType::Enum && !p.enumLabels.empty()) out.push_back(where + "labels on a non-enum param");
}

} // namespace

std::vector<std::string> checkDescriptor(const NodeDescriptor& d) {
    std::vector<std::string> out;
    if (d.typeId.empty() || d.name.empty()) out.push_back("typeId and name are required");
    if (d.version == 0) out.push_back("version starts at 1");
    if (!d.inputNames.empty() && d.inputNames.size() != d.numInputs) out.push_back("inputNames size != numInputs");
    if (!d.outputNames.empty() && d.outputNames.size() != d.numOutputs) out.push_back("outputNames size != numOutputs");
    if (!d.inputRoles.empty() && d.inputRoles.size() != d.numInputs) out.push_back("inputRoles size != numInputs");
    if (!d.inputRoles.empty() && d.inputRoles.front() != PortRole::Main) out.push_back("the first input must be Main");
    if (d.meters.size() > kMaxNodeMeters) out.push_back("too many meters");
    std::set<std::string> ids;
    for (const ParamDescriptor& p : d.params) {
        checkParam(p, out);
        if (!ids.insert(p.id).second) out.push_back("duplicate param id '" + p.id + "'");
    }
    std::set<std::string> meterIds;
    for (const MeterDescriptor& m : d.meters) {
        if (m.id.empty() || !meterIds.insert(m.id).second) out.push_back("meter ids must be unique and non-empty");
        if (!std::isfinite(m.minValue) || !std::isfinite(m.maxValue) || !(m.minValue < m.maxValue)) out.push_back("meter '" + m.id + "' needs min < max");
    }
    return out;
}

} // namespace hep
