#include "hep/control/unit_profile.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace hep::control {
namespace fs = std::filesystem;
using json = nlohmann::json;
namespace {

constexpr const char* kFormat = "hephaestus.unit";
constexpr std::uint32_t kMaxSessions = 64;
constexpr std::uintmax_t kMaxFileBytes = 64 * 1024;

bool matches(std::string_view pattern, std::string_view id) {
    if (!pattern.empty() && pattern.back() == '*') return id.substr(0, pattern.size() - 1) == pattern.substr(0, pattern.size() - 1);
    return pattern == id;
}

bool anyMatch(const std::vector<std::string>& patterns, std::string_view id) {
    return std::any_of(patterns.begin(), patterns.end(), [&](const std::string& p) { return matches(p, id); });
}

std::vector<std::string> strings(const json& doc, const char* key, std::vector<std::string>& errors) {
    std::vector<std::string> out;
    if (!doc.contains(key)) return out;
    if (!doc[key].is_array()) {
        errors.push_back(std::string("'") + key + "' must be a list of strings");
        return out;
    }
    for (const auto& v : doc[key]) {
        if (v.is_string()) {
            out.push_back(v.get<std::string>());
        } else {
            errors.push_back(std::string("'") + key + "' must be a list of strings");
        }
    }
    return out;
}

bool hasLocalAudio(const std::vector<std::string>& cards, const std::vector<std::string>& wanted,
                   const std::vector<std::string>& ignored) {
    return std::any_of(cards.begin(), cards.end(), [&](const std::string& c) { return anyMatch(wanted, c) && !anyMatch(ignored, c); });
}

} // namespace

std::optional<UnitProfile> parseUnitProfile(std::string_view text, std::vector<std::string>& errors) {
    const json doc = json::parse(text, nullptr, false);
    if (!doc.is_object()) {
        errors.push_back("not a JSON object");
        return std::nullopt;
    }
    if (doc.value("format", "") != kFormat || !doc.contains("version") || doc["version"] != 1) {
        errors.push_back("not a hephaestus.unit document, version 1");
        return std::nullopt;
    }
    const std::size_t before = errors.size();
    const auto str = [&](const char* key, bool required) {
        if (doc.contains(key) && doc[key].is_string() && !doc[key].get<std::string>().empty()) return doc[key].get<std::string>();
        if (required) errors.push_back(std::string("'") + key + "' must be a non-empty string");
        return std::string{};
    };
    const auto flag = [&](const char* key) {
        if (!doc.contains(key)) return false;
        if (!doc[key].is_boolean()) errors.push_back(std::string("'") + key + "' must be true or false");
        return doc[key].is_boolean() && doc[key].get<bool>();
    };
    UnitProfile p;
    p.id = str("id", true);
    p.edition = str("edition", true);
    p.platform = str("platform", true);
    p.model = str("model", false);
    p.home = doc.contains("home") ? str("home", true) : "rig";
    if (p.home != "rig" && p.home != "live") errors.push_back("'home' must be \"rig\" or \"live\"");
    p.audioCards = strings(doc, "audioCards", errors);
    p.ignoreCards = strings(doc, "ignoreCards", errors);
    p.capabilities.networkInsert = flag("networkInsert");
    p.capabilities.display = flag("display");
    const auto sessions = doc.find("maxSessions");
    if (sessions == doc.end() || !sessions->is_number_unsigned() || *sessions == 0 || *sessions > kMaxSessions) {
        errors.push_back("'maxSessions' must be an integer from 1 to " + std::to_string(kMaxSessions));
    } else {
        p.capabilities.maxSessions = sessions->get<std::uint32_t>();
    }
    if (errors.size() != before) return std::nullopt;
    return p;
}

std::vector<UnitProfile> loadUnitProfiles(const fs::path& dir, std::vector<std::string>& errors) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    std::vector<UnitProfile> out;
    for (const auto& file : files) {
        if (fs::file_size(file, ec) > kMaxFileBytes) {
            errors.push_back(file.filename().string() + ": too large");
            continue;
        }
        std::ifstream in(file, std::ios::binary);
        std::string text(static_cast<std::size_t>(fs::file_size(file, ec)), '\0');
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        std::vector<std::string> own;
        if (auto p = parseUnitProfile(text, own)) {
            out.push_back(std::move(*p));
        } else {
            for (const auto& e : own) errors.push_back(file.filename().string() + ": " + e);
        }
    }
    return out;
}

UnitInfo detectUnit(const std::vector<UnitProfile>& profiles, const MachineFacts& machine) {
    const UnitProfile* best = nullptr;
    int bestScore = -1;
    for (const auto& p : profiles) {
        if (p.platform != "*" && p.platform != machine.platform) continue;
        if (!p.model.empty() && machine.model.find(p.model) == std::string::npos) continue;
        const int score = (p.platform != "*" ? 1 : 0) + (p.model.empty() ? 0 : 2);
        if (score > bestScore) {
            best = &p;
            bestScore = score;
        }
    }
    UnitInfo unit{{}, "generic", machine.platform, machine.model, machine.hostname, "rig", {}};
    if (best == nullptr) {
        unit.capabilities.localAudio = !machine.duplexCards.empty();
        return unit;
    }
    unit.profile = best->id;
    unit.edition = best->edition;
    unit.home = best->home;
    unit.capabilities = best->capabilities;
    unit.capabilities.localAudio = hasLocalAudio(machine.duplexCards, best->audioCards, best->ignoreCards);
    return unit;
}

std::string unitToJson(const UnitInfo& unit) {
    const auto& c = unit.capabilities;
    return json{{"unit",
                 {{"profile", unit.profile},
                  {"edition", unit.edition},
                  {"platform", unit.platform},
                  {"model", unit.model},
                  {"hostname", unit.hostname},
                  {"home", unit.home}}},
                {"capabilities",
                 {{"localAudio", c.localAudio},
                  {"networkInsert", c.networkInsert},
                  {"display", c.display},
                  {"maxSessions", c.maxSessions}}}}
        .dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace hep::control
