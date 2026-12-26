#include "desktop_resources.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace hep::desktop {
namespace {

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::optional<std::string> percentDecode(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] != '%') {
            out += in[i];
            continue;
        }
        if (i + 2 >= in.size()) return std::nullopt;
        const int hi = hexValue(in[i + 1]);
        const int lo = hexValue(in[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return out;
}

} // namespace

std::optional<std::filesystem::path> resourceFile(const std::filesystem::path& root, std::string_view urlPath) {
    urlPath = urlPath.substr(0, urlPath.find_first_of("?#"));
    if (urlPath.size() < 2 || urlPath.front() != '/' || urlPath[1] == '/') return std::nullopt;
    const auto decoded = percentDecode(urlPath.substr(1));
    if (!decoded || decoded->find('\0') != std::string::npos || decoded->find('\\') != std::string::npos) {
        return std::nullopt;
    }
    std::filesystem::path relative;
    std::size_t start = 0;
    while (start <= decoded->size()) {
        const std::size_t end = std::min(decoded->find('/', start), decoded->size());
        const std::string part = decoded->substr(start, end - start);
        if (part == ".." || part == "." || part.empty()) return std::nullopt;
        relative /= part;
        start = end + 1;
    }
    return root / relative;
}

std::string mimeType(const std::filesystem::path& file) {
    std::string ext = file.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static constexpr std::array<std::pair<const char*, const char*>, 12> kTypes{{
        {".html", "text/html"}, {".js", "text/javascript"}, {".css", "text/css"}, {".svg", "image/svg+xml"},
        {".png", "image/png"}, {".jpg", "image/jpeg"}, {".json", "application/json"}, {".woff2", "font/woff2"},
        {".woff", "font/woff"}, {".ttf", "font/ttf"}, {".wav", "audio/wav"}, {".ico", "image/x-icon"},
    }};
    for (const auto& [e, type] : kTypes) {
        if (ext == e) return type;
    }
    return "application/octet-stream";
}

EditionInfo editionInfo(Edition edition) {
    if (edition == Edition::Live) return {"Hephaestus LIVE", "live/index.html", "live-start.json", "shows", "midi-live.json", "audio-live.json"};
    return {"Hephaestus Rig", "editor/index.html", "guitar-rig.json", "rigs", "midi.json", "audio.json"};
}

std::string startPage(int port, const std::string& token, const std::string& page) {
    const std::string target = "/" + page + "?ws=127.0.0.1:" + std::to_string(port) + "&token=" + token;
    return "<!DOCTYPE html><meta charset=\"utf-8\"><title>Hephaestus</title>"
           "<body style=\"background:#141518\"><script>location.replace(\"" + target + "\")</script>";
}

} // namespace hep::desktop
