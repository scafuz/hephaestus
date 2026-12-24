// AssetStore (ADR-0003): content-addressed IR and NAM files, validated before
// they are written, resolved for the graph compiler.
#include "hep/control/asset_categories.hpp"
#include "hep/control/asset_store.hpp"
#include "hep/control/encoding.hpp"
#include "hep/offline/wav_io.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

using namespace hep;
using namespace hep::control;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

fs::path freshDir(const std::string& name) {
    const fs::path dir = fs::path(HEP_TEST_TMP_DIR) / ("assets-" + name);
    fs::remove_all(dir);
    return dir;
}

Bytes readBytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

Bytes wavBytes(std::uint32_t channels, std::uint32_t frames, std::uint32_t rate = 44100, float value = 0.5f) {
    offline::AudioFile a;
    a.sampleRate = rate;
    a.channels.assign(channels, std::vector<float>(frames, 0.0f));
    for (auto& c : a.channels) {
        for (std::uint32_t i = 0; i < frames; ++i) c[i] = value * std::exp(-static_cast<float>(i) / 200.0f);
    }
    const fs::path tmp = fs::path(HEP_TEST_TMP_DIR) / "asset-src.wav";
    offline::writeWav(tmp.string(), a, offline::SampleFormat::Float32);
    return readBytes(tmp);
}

Bytes textBytes(const std::string& s) { return {s.begin(), s.end()}; }

// A real model (NAM core's tiny example, MIT, test-only) with our own metadata.
std::string namText() {
    std::ifstream f(std::string(HEP_SOURCE_DIR) + "/tests/fixtures/nam/wavenet.nam", std::ios::binary);
    auto doc = nlohmann::json::parse(f);
    doc["metadata"] = nlohmann::json::parse(R"({"name":"Stack crunch","modeled_by":"someone","gear_make":"Maker",
      "gear_model":"Model","gear_type":"amp","tone_type":"crunch","loudness":-18.5,"input_level_dbu":12.2,
      "extra":{"nested":true}})");
    return doc.dump();
}
const std::string kNam = namText();

} // namespace

TEST(Encoding, Sha256MatchesStandardVectors) {
    EXPECT_EQ(sha256Hex(textBytes("")), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(sha256Hex(textBytes("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(sha256Hex(textBytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    EXPECT_EQ(sha256Hex(Bytes(1000000, 'a')), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(Encoding, Base64DecodesStrictly) {
    EXPECT_EQ(base64Decode("TWFu"), textBytes("Man"));
    EXPECT_EQ(base64Decode("TWE="), textBytes("Ma"));
    EXPECT_EQ(base64Decode("TQ=="), textBytes("M"));
    EXPECT_EQ(base64Decode(""), Bytes{});
    EXPECT_FALSE(base64Decode("TW!u").has_value());
    EXPECT_FALSE(base64Decode("TWF").has_value());   // not a multiple of 4
    EXPECT_FALSE(base64Decode("T===").has_value());
    EXPECT_FALSE(base64Decode("TQ==TWFu").has_value()); // padding only at the end
}

TEST(AssetStore, ImportsAnIrOnceAndFindsIt) {
    AssetStore store(freshDir("ir"));
    const Bytes wav = wavBytes(1, 4410);
    const auto r = store.import("my cab.wav", wav);
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_FALSE(r.existed);
    EXPECT_EQ(r.info.id, "sha256:" + sha256Hex(wav));
    EXPECT_EQ(r.info.kind, AssetKind::ImpulseResponse);
    EXPECT_EQ(r.info.name, "my cab.wav");
    EXPECT_EQ(r.info.channels, 1u);
    EXPECT_DOUBLE_EQ(r.info.sampleRate, 44100.0);
    EXPECT_NEAR(r.info.seconds, 0.1, 1e-9);

    const auto again = store.import("copy.wav", wav);
    ASSERT_TRUE(again.ok);
    EXPECT_TRUE(again.existed);
    EXPECT_EQ(again.info.name, "my cab.wav"); // first name kept
    EXPECT_EQ(store.list().size(), 1u);

    const AssetRef a = store.find(r.info.id);
    ASSERT_TRUE(a);
    EXPECT_EQ(a->kind, AssetKind::ImpulseResponse);
    ASSERT_EQ(a->impulse.channels.size(), 1u);
    EXPECT_EQ(a->impulse.channels[0].size(), 4410u);
    EXPECT_FLOAT_EQ(a->impulse.channels[0][0], 0.5f);
    EXPECT_EQ(store.find(r.info.id), a); // cached while in use
}

TEST(AssetStore, IndexSurvivesARestart) {
    const fs::path dir = freshDir("restart");
    std::string id;
    {
        AssetStore store(dir);
        id = store.import("cab.wav", wavBytes(2, 1000)).info.id;
    }
    AssetStore reopened(dir);
    ASSERT_EQ(reopened.list().size(), 1u);
    EXPECT_EQ(reopened.list()[0].id, id);
    EXPECT_EQ(reopened.list()[0].channels, 2u);
    EXPECT_TRUE(reopened.find(id));
}

TEST(AssetStore, ImportsANamModelWithItsMetadata) {
    AssetStore store(freshDir("nam"));
    const auto r = store.import("crunch.nam", textBytes(kNam));
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_EQ(r.info.kind, AssetKind::NamModel);
    EXPECT_DOUBLE_EQ(r.info.sampleRate, 48000.0);
    const auto meta = nlohmann::json::parse(r.info.metadataJson);
    EXPECT_EQ(meta["architecture"], "WaveNet");
    EXPECT_EQ(meta["gear_make"], "Maker");
    EXPECT_DOUBLE_EQ(meta["loudness"].get<double>(), -18.5);
    EXPECT_FALSE(meta.contains("extra")); // only known scalar fields
    const AssetRef a = store.find(r.info.id);
    ASSERT_TRUE(a);
    EXPECT_EQ(a->nam.json, kNam);
}

TEST(AssetStore, RejectsWhatItCannotUse) {
    AssetStore store(freshDir("reject"));
    auto code = [&](const std::string& name, const Bytes& b) { return store.import(name, b).code; };
    EXPECT_EQ(code("x.wav", {}), "invalid_asset");
    EXPECT_EQ(code("x.wav", textBytes("RIFF not really")), "invalid_asset");
    EXPECT_EQ(code("x.wav", wavBytes(3, 1000)), "invalid_asset");                 // 1 or 2 channels
    EXPECT_EQ(code("x.wav", wavBytes(1, 1000, 44100, 0.0f)), "invalid_asset");    // silent
    EXPECT_EQ(code("x.wav", wavBytes(1, 44100 * 11)), "invalid_asset");           // longer than 10 s
    EXPECT_EQ(code("x.nam", textBytes("{not json")), "invalid_asset");
    EXPECT_EQ(code("x.nam", textBytes(R"({"architecture":"WaveNet","config":{}})")), "invalid_asset"); // no weights
    EXPECT_EQ(code("x.txt", textBytes("hello")), "invalid_asset");                // unknown kind
    EXPECT_EQ(code("x.nam", wavBytes(1, 100)), "invalid_asset");                  // extension says nam, bytes are a wav
    EXPECT_TRUE(store.list().empty());
}

TEST(AssetStore, RefusesFilesOverTheLimit) {
    AssetStore::Limits limits;
    limits.maxBytes = 1000;
    AssetStore store(freshDir("limit"), limits);
    EXPECT_EQ(store.import("big.wav", wavBytes(1, 4000)).code, "too_large");
}

TEST(AssetStore, NamesAreDisplayOnly) {
    const fs::path dir = freshDir("names");
    AssetStore store(dir);
    const Bytes wav = wavBytes(1, 500);
    const auto r = store.import("../../etc/\x01" "cab.wav", wav);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.info.name, "cab.wav");
    for (const auto& e : fs::directory_iterator(dir)) { // files are named by hash only
        const std::string f = e.path().filename().string();
        EXPECT_TRUE(f == "index.json" || f == sha256Hex(wav) + ".wav") << f;
    }
}

TEST(AssetStore, TamperedOrUnknownFilesAreNotServed) {
    const fs::path dir = freshDir("tamper");
    AssetStore store(dir);
    const Bytes wav = wavBytes(1, 800);
    const std::string id = store.import("cab.wav", wav).info.id;
    EXPECT_FALSE(store.find("sha256:" + std::string(64, '0')));
    EXPECT_FALSE(store.find("../index.json"));
    AssetStore other(dir);
    std::ofstream(dir / (sha256Hex(wav) + ".wav"), std::ios::binary | std::ios::app) << "x";
    EXPECT_FALSE(other.find(id));
}

TEST(AssetStore, AWavHeaderCannotAskForAHugeBuffer) {
    // 44-byte PCM header claiming 1 GB of data, followed by almost nothing.
    Bytes wav = wavBytes(1, 100);
    const std::uint32_t claimed = 0x40000000;
    for (std::size_t i = 12; i + 8 < wav.size(); ++i) {
        if (wav[i] == 'd' && wav[i + 1] == 'a' && wav[i + 2] == 't' && wav[i + 3] == 'a') {
            for (int b = 0; b < 4; ++b) wav[i + 4 + static_cast<std::size_t>(b)] = static_cast<std::uint8_t>(claimed >> (8 * b));
            break;
        }
    }
    AssetStore store(freshDir("huge"));
    const auto r = store.import("x.wav", wav);
    // Either refused or read for what the bytes really hold: never a 1 GB buffer.
    EXPECT_TRUE(!r.ok || r.info.seconds < 0.01) << r.code << " " << r.info.seconds;
}

// ---- hardening (security review of the store) ---------------------------------

TEST(AssetStore, DeeplyNestedNamIsRefusedBeforeParsing) {
    AssetStore store(freshDir("deep"));
    const std::string deep = std::string(100000, '[') + std::string(100000, ']');
    EXPECT_EQ(store.import("deep.nam", textBytes(deep)).code, "invalid_asset");
}

TEST(AssetStore, WavHeadersAreCheckedBeforeDecoding) {
    AssetStore store(freshDir("hdr"), {32u << 20, 1.0});
    EXPECT_EQ(store.import("six.wav", wavBytes(6, 100)).code, "invalid_asset");
    const auto longIr = store.import("long.wav", wavBytes(1, 44100 * 2));
    EXPECT_EQ(longIr.code, "invalid_asset");
    EXPECT_NE(longIr.message.find("longer"), std::string::npos) << longIr.message;
}

TEST(AssetStore, AMalformedIndexIsSkippedNotFatal) {
    const auto dir = freshDir("badindex");
    fs::create_directories(dir);
    {
        std::ofstream f(dir / "index.json");
        f << R"({"version":1,"assets":[{"id":"sha256:)" << std::string(64, 'a')
          << R"(","kind":"ir","name":5,"bytes":"x","channels":-3,"seconds":1e300}, 7, "x"]})";
    }
    AssetStore store(dir);
    const auto list = store.list();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].name, "untitled");
    EXPECT_EQ(list[0].bytes, 0u);
    EXPECT_EQ(list[0].channels, 0u);
    EXPECT_EQ(list[0].seconds, 0.0);
}

TEST(AssetStore, NamesLoseHiddenMarksAndInvalidBytes) {
    AssetStore store(freshDir("bidi"));
    const auto r = store.import("evil\xE2\x80\xAE" "vaw.wav", wavBytes(1, 100));
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_EQ(r.info.name, "evilvaw.wav");
    const auto bad = store.import("caf\xC3" "x\xFF.wav", wavBytes(1, 101));
    ASSERT_TRUE(bad.ok) << bad.message;
    EXPECT_EQ(bad.info.name, "cafx.wav");
    EXPECT_NE(assetInfoJson(bad.info).find("cafx.wav"), std::string::npos);
}

TEST(AssetStore, ReimportRepairsAMissingFile) {
    const auto dir = freshDir("repair");
    AssetStore store(dir);
    const Bytes wav = wavBytes(1, 200);
    const auto first = store.import("a.wav", wav);
    ASSERT_TRUE(first.ok);
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() == ".wav") fs::remove(e.path());
    }
    AssetStore reopened(dir);
    EXPECT_EQ(reopened.find(first.info.id), nullptr);
    EXPECT_TRUE(reopened.import("a.wav", wav).existed);
    EXPECT_NE(reopened.find(first.info.id), nullptr);
}

TEST(AssetStore, ErrorsDoNotRevealPaths) {
#ifdef _WIN32
    GTEST_SKIP() << "Windows has no read-only folders in the POSIX sense";
#else
    if (geteuid() == 0) GTEST_SKIP() << "root ignores the read-only folder this test needs";
#endif
    const auto dir = freshDir("ro");
    AssetStore store(dir);
    fs::permissions(dir, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace);
    const auto r = store.import("a.wav", wavBytes(1, 300));
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace);
    EXPECT_EQ(r.code, "io_error");
    EXPECT_EQ(r.message.find(dir.string()), std::string::npos) << r.message;
}

TEST(AssetStore, AnIrCarriesItsMagnitudeResponse) {
    const auto dir = freshDir("response");
    AssetStore store(dir);
    // value · e^(−n/200): a one-pole low-pass at ≈35 Hz, falling 6 dB/oct above.
    const auto r = store.import("lp.wav", wavBytes(2, 4410));
    ASSERT_TRUE(r.ok) << r.message;
    const auto meta = nlohmann::json::parse(r.info.metadataJson);
    const auto& db = meta["response"]["db"];
    ASSERT_EQ(db.size(), 96u);
    EXPECT_DOUBLE_EQ(meta["response"]["minHz"].get<double>(), 20.0);
    EXPECT_DOUBLE_EQ(meta["response"]["maxHz"].get<double>(), 0.45 * 44100.0);
    EXPECT_GT(db.front().get<double>() - db.back().get<double>(), 40.0);
    for (std::size_t i = 1; i < db.size(); ++i) EXPECT_LE(db[i].get<double>(), db[i - 1].get<double>() + 0.5) << i;
    AssetStore reopened(dir); // kept in the index
    EXPECT_EQ(reopened.info(r.info.id)->metadataJson, r.info.metadataJson);
}

// ---- library organisation: categories, collections, rename, move, remove ------

TEST(AssetCategories, TheStandardTreeIsKnown) {
    const auto& all = irCategories();
    EXPECT_NE(std::find(all.begin(), all.end(), "cabinets/guitar/4x12"), all.end());
    EXPECT_NE(std::find(all.begin(), all.end(), "reverbs/springs"), all.end());
    EXPECT_NE(std::find(all.begin(), all.end(), "experimental"), all.end());
    EXPECT_TRUE(isValidCategory(AssetKind::ImpulseResponse, ""));
    EXPECT_TRUE(isValidCategory(AssetKind::ImpulseResponse, "cabinets/bass/8x10"));
    EXPECT_FALSE(isValidCategory(AssetKind::ImpulseResponse, "cabinets/bass/9x10"));
    EXPECT_FALSE(isValidCategory(AssetKind::ImpulseResponse, "../etc"));
    EXPECT_FALSE(isValidCategory(AssetKind::NamModel, "cabinets/guitar/4x12"));
}

TEST(AssetStore, ImportsIntoACategoryAndCollection) {
    const auto dir = freshDir("cat");
    AssetStore store(dir);
    const auto r = store.import("v30.wav", wavBytes(1, 300), {"cabinets/guitar/4x12", "Test pack", {}});
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_EQ(r.info.category, "cabinets/guitar/4x12");
    EXPECT_EQ(r.info.collection, "Test pack");
    EXPECT_EQ(store.import("x.wav", wavBytes(1, 301), {"nowhere", "", {}}).code, "invalid_category");
    AssetStore reopened(dir);
    EXPECT_EQ(reopened.info(r.info.id)->category, "cabinets/guitar/4x12");
    EXPECT_NE(assetInfoJson(r.info).find("\"collection\":\"Test pack\""), std::string::npos);
}

TEST(AssetStore, RenamesAndMovesWithoutTouchingTheFile) {
    const auto dir = freshDir("update");
    AssetStore store(dir);
    const auto r = store.import("a.wav", wavBytes(1, 302));
    ASSERT_TRUE(r.ok);
    AssetStore::Update u;
    u.name = "  Greenback\u202E SM57 ";
    u.category = "cabinets/guitar/2x12";
    u.collection = "Mine";
    const auto moved = store.update(r.info.id, u);
    ASSERT_TRUE(moved.ok) << moved.message;
    EXPECT_EQ(moved.info.name, "Greenback SM57");
    EXPECT_EQ(moved.info.category, "cabinets/guitar/2x12");
    EXPECT_EQ(moved.info.id, r.info.id);
    EXPECT_NE(store.find(r.info.id), nullptr);
    AssetStore::Update bad;
    bad.category = "nope";
    EXPECT_EQ(store.update(r.info.id, bad).code, "invalid_category");
    EXPECT_EQ(store.update("sha256:" + std::string(64, '0'), u).code, "not_found");
    AssetStore reopened(dir);
    EXPECT_EQ(reopened.info(r.info.id)->name, "Greenback SM57");
}

TEST(AssetStore, RemovesAFileAndItsEntry) {
    const auto dir = freshDir("remove");
    AssetStore store(dir);
    const auto r = store.import("a.wav", wavBytes(1, 303));
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(store.remove(r.info.id).ok);
    EXPECT_FALSE(store.info(r.info.id));
    EXPECT_EQ(store.find(r.info.id), nullptr);
    EXPECT_EQ(store.remove(r.info.id).code, "not_found");
    std::size_t wavs = 0;
    for (const auto& e : fs::directory_iterator(dir)) wavs += e.path().extension() == ".wav";
    EXPECT_EQ(wavs, 0u);
    EXPECT_TRUE(AssetStore(dir).list().empty());
}

TEST(AssetCategories, NamModelsHaveTheirOwnTree) {
    EXPECT_TRUE(isValidCategory(AssetKind::NamModel, "amps/high-gain"));
    EXPECT_TRUE(isValidCategory(AssetKind::NamModel, "pedals/fuzz"));
    EXPECT_TRUE(isValidCategory(AssetKind::NamModel, "full-rigs"));
    EXPECT_FALSE(isValidCategory(AssetKind::NamModel, "cabinets/guitar/4x12"));
    EXPECT_FALSE(isValidCategory(AssetKind::ImpulseResponse, "amps/clean"));
    EXPECT_EQ(namCategories().front(), "amps");
}

TEST(AssetStore, KeepsTheOriginOfADownloadedFile) {
    const auto dir = freshDir("origin");
    AssetStore store(dir);
    AssetStore::Placement place{"cabinets/guitar/4x12", "Some tone", {}};
    place.origin = {{"source", "tone3000"}, {"url", "https://www.tone3000.com/tones/x-1"}, {"creator", "Some\u202E One"},
                    {"license", "cc-by"}, {"title", "Some tone"}, {"evil", "dropped"}};
    const auto r = store.import("a.wav", wavBytes(1, 304), place);
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_EQ(r.info.origin.at("creator"), "Some One");
    EXPECT_EQ(r.info.origin.count("evil"), 0u);
    EXPECT_NE(assetInfoJson(r.info).find("\"license\":\"cc-by\""), std::string::npos);
    EXPECT_EQ(AssetStore(dir).info(r.info.id)->origin.at("source"), "tone3000");

    AssetStore::Placement bad;
    bad.origin = {{"url", "javascript:alert(1)"}};
    const auto r2 = store.import("b.wav", wavBytes(1, 305), bad);
    ASSERT_TRUE(r2.ok);
    EXPECT_EQ(r2.info.origin.count("url"), 0u) << "only https links are kept";
}

namespace {
std::string fixtureText(const char* name) {
    std::ifstream f(std::string(HEP_SOURCE_DIR) + "/tests/fixtures/nam/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
} // namespace

TEST(AssetStore, ImportsA2SlimmableModels) {
    AssetStore store(freshDir("a2"));
    const std::string a2 = fixtureText("A2.nam");
    ASSERT_FALSE(a2.empty());
    const auto r = store.import("a2.nam", textBytes(a2));
    ASSERT_TRUE(r.ok) << r.message;
    EXPECT_NE(r.info.metadataJson.find("SlimmableContainer"), std::string::npos);
    EXPECT_NE(store.find(r.info.id), nullptr);
}

TEST(AssetStore, RefusesAContainerWithoutUsableSubmodels) {
    AssetStore store(freshDir("a2bad"));
    auto doc = nlohmann::json::parse(fixtureText("A2.nam"));
    doc["config"]["submodels"] = nlohmann::json::array();
    EXPECT_EQ(store.import("x.nam", textBytes(doc.dump())).code, "invalid_asset");
    doc = nlohmann::json::parse(fixtureText("A2.nam"));
    doc["config"]["submodels"][0]["model"]["weights"] = "nope";
    EXPECT_EQ(store.import("y.nam", textBytes(doc.dump())).code, "invalid_asset");
}
