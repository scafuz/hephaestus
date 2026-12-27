// LAN access of a device (ADR-0006 §3): pairing with a short code, long-lived
// client tokens kept as hashes, same-origin pages, the UI files served safely.

#include "hep/control/lan_access.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using namespace hep::control;
namespace fs = std::filesystem;
using std::chrono::seconds;

namespace {

fs::path freshFile(const std::string& name) {
    const fs::path dir = fs::path(HEP_TEST_TMP_DIR) / "lan";
    fs::create_directories(dir);
    const fs::path file = dir / (name + ".json");
    fs::remove(file);
    return file;
}

const LanClock::time_point t0{seconds(1000)};

} // namespace

TEST(LanPairing, ACodeBecomesALongLivedToken) {
    ClientRegistry reg(freshFile("pair"));
    const auto code = *reg.requestPairing("Phone", t0);
    ASSERT_EQ(code.size(), 6u);
    const auto r = reg.confirm(code, t0 + seconds(10));
    ASSERT_TRUE(r.token.has_value()) << r.error;
    EXPECT_GE(r.token->size(), 32u);
    EXPECT_TRUE(reg.isValid(*r.token));
    EXPECT_FALSE(reg.isValid("not-a-token"));
    ASSERT_EQ(reg.clients().size(), 1u);
    EXPECT_EQ(reg.clients()[0].name, "Phone");
}

TEST(LanPairing, ACodeWorksOnce) {
    ClientRegistry reg(freshFile("once"));
    const auto code = *reg.requestPairing("Mac", t0);
    ASSERT_TRUE(reg.confirm(code, t0).token);
    EXPECT_FALSE(reg.confirm(code, t0).token);
}

TEST(LanPairing, ACodeExpires) {
    ClientRegistry reg(freshFile("expire"));
    const auto code = *reg.requestPairing("Mac", t0);
    const auto r = reg.confirm(code, t0 + kPairingCodeLifetime + seconds(1));
    EXPECT_FALSE(r.token);
    EXPECT_EQ(r.error, "expired");
}

TEST(LanPairing, WrongCodesCloseThePairing) {
    ClientRegistry reg(freshFile("wrong"));
    const auto code = *reg.requestPairing("Mac", t0);
    const std::string wrong = code == "000000" ? "111111" : "000000";
    for (int i = 0; i < kMaxPairingAttempts; ++i) EXPECT_FALSE(reg.confirm(wrong, t0).token);
    EXPECT_FALSE(reg.confirm(code, t0).token); // even the right one, now
    EXPECT_FALSE(reg.pendingCode(t0).has_value());
}

TEST(LanPairing, ANewRequestReplacesTheOldCode) {
    ClientRegistry reg(freshFile("replace"));
    const auto first = *reg.requestPairing("A", t0);
    const auto later = t0 + kMinPairingInterval + seconds(1);
    const auto second = *reg.requestPairing("B", later);
    ASSERT_EQ(reg.pendingCode(later), second);
    if (first != second) {
        EXPECT_FALSE(reg.confirm(first, later).token);
    }
    const auto r = reg.confirm(second, later);
    ASSERT_TRUE(r.token);
    EXPECT_EQ(reg.clients()[0].name, "B");
}

TEST(LanPairing, RequestsCannotReplaceACodeTooOften) {
    ClientRegistry reg(freshFile("often"));
    const auto code = reg.requestPairing("A", t0);
    ASSERT_TRUE(code);
    EXPECT_FALSE(reg.requestPairing("B", t0 + seconds(1))); // the code on screen stays
    EXPECT_EQ(reg.pendingCode(t0 + seconds(1)), code);
}

TEST(LanPairing, TooManyWrongCodesLockPairingForAWhile) {
    ClientRegistry reg(freshFile("lock"));
    auto now = t0;
    int wrong = 0;
    while (wrong < kMaxPairingFailures) {
        const auto code = reg.requestPairing("x", now);
        ASSERT_TRUE(code) << wrong;
        const std::string bad = *code == "000000" ? "111111" : "000000";
        for (int i = 0; i < kMaxPairingAttempts && wrong < kMaxPairingFailures; ++i, ++wrong) reg.confirm(bad, now);
        now += kMinPairingInterval + seconds(1);
    }
    EXPECT_FALSE(reg.requestPairing("x", now));
    EXPECT_EQ(reg.confirm("123456", now).error, "locked");
    EXPECT_TRUE(reg.requestPairing("x", now + kPairingLockout + seconds(1)));
}

TEST(LanPairing, NamesAreTrimmedAndBounded) {
    ClientRegistry reg(freshFile("names"));
    ASSERT_TRUE(reg.confirm(*reg.requestPairing(std::string(500, 'x'), t0), t0).token);
    EXPECT_LE(reg.clients()[0].name.size(), kMaxClientNameBytes);
    ASSERT_TRUE(reg.confirm(*reg.requestPairing("", t0), t0).token);
    EXPECT_FALSE(reg.clients()[1].name.empty());
}

TEST(LanPairing, TokensSurviveARestartAndAreStoredHashed) {
    const auto file = freshFile("persist");
    std::string token;
    {
        ClientRegistry reg(file);
        token = *reg.confirm(*reg.requestPairing("Phone", t0), t0).token;
    }
    std::ifstream in(file);
    const std::string stored((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(stored.find(token), std::string::npos); // only its hash
    ClientRegistry again(file);
    EXPECT_TRUE(again.isValid(token));
}

TEST(LanPairing, ARevokedClientIsRefused) {
    const auto file = freshFile("revoke");
    ClientRegistry reg(file);
    const auto token = *reg.confirm(*reg.requestPairing("Phone", t0), t0).token;
    const auto id = reg.clients()[0].id;
    EXPECT_TRUE(reg.revoke(id));
    EXPECT_FALSE(reg.isValid(token));
    EXPECT_FALSE(reg.revoke(id));
    ClientRegistry again(file);
    EXPECT_FALSE(again.isValid(token));
}

TEST(LanPairing, ADamagedFileStartsEmpty) {
    const auto file = freshFile("damaged");
    std::ofstream(file) << "{ not json";
    ClientRegistry reg(file);
    EXPECT_TRUE(reg.clients().empty());
}

TEST(LanPairing, TheNumberOfClientsIsBounded) {
    ClientRegistry reg(freshFile("bounded"));
    for (std::size_t i = 0; i < kMaxClients; ++i) ASSERT_TRUE(reg.confirm(*reg.requestPairing("c", t0), t0).token);
    const auto r = reg.confirm(*reg.requestPairing("one more", t0), t0);
    EXPECT_FALSE(r.token);
    EXPECT_EQ(r.error, "too_many_clients");
}

TEST(LanOrigin, OnlyTheDevicesOwnPagesAreSameOrigin) {
    EXPECT_TRUE(isSameOrigin("http://hephaestus.local:8787", "hephaestus.local:8787"));
    EXPECT_TRUE(isSameOrigin("http://192.168.1.20:8787", "192.168.1.20:8787"));
    EXPECT_TRUE(isSameOrigin("HTTP://Hephaestus.LOCAL:8787", "hephaestus.local:8787"));
    EXPECT_TRUE(isSameOrigin("http://hephaestus.local", "hephaestus.local:80"));
    EXPECT_FALSE(isSameOrigin("http://evil.example:8787", "hephaestus.local:8787"));
    EXPECT_FALSE(isSameOrigin("http://hephaestus.local:9999", "hephaestus.local:8787"));
    EXPECT_FALSE(isSameOrigin("", "hephaestus.local:8787"));
    EXPECT_FALSE(isSameOrigin("http://hephaestus.local:8787", ""));
    EXPECT_FALSE(isSameOrigin("http://a.local:8787/path", "a.local:8787"));
}

TEST(LanStatic, PathsStayInsideTheUiFolder) {
    const fs::path root = fs::path(HEP_TEST_TMP_DIR) / "lan-ui";
    fs::create_directories(root / "editor");
    std::ofstream(root / "editor" / "index.html") << "<!DOCTYPE html>";
    std::ofstream(root / "index.html") << "<!DOCTYPE html>";
    EXPECT_EQ(resolveStaticPath(root, "/"), fs::weakly_canonical(root / "index.html"));
    EXPECT_EQ(resolveStaticPath(root, "/editor/index.html?ws=x"), fs::weakly_canonical(root / "editor/index.html"));
    EXPECT_EQ(resolveStaticPath(root, "/editor/"), fs::weakly_canonical(root / "editor/index.html"));
    EXPECT_FALSE(resolveStaticPath(root, "/../secret"));
    EXPECT_FALSE(resolveStaticPath(root, "/editor/%2e%2e/%2e%2e/etc/passwd"));
    EXPECT_FALSE(resolveStaticPath(root, "/missing.js"));
    EXPECT_FALSE(resolveStaticPath(root, "relative"));
    EXPECT_FALSE(resolveStaticPath(root, "/a\\..\\b"));
}

TEST(LanStatic, ContentTypes) {
    EXPECT_EQ(contentTypeFor("a.html"), "text/html; charset=utf-8");
    EXPECT_EQ(contentTypeFor("a.js"), "text/javascript; charset=utf-8");
    EXPECT_EQ(contentTypeFor("a.css"), "text/css; charset=utf-8");
    EXPECT_EQ(contentTypeFor("a.json"), "application/json");
    EXPECT_EQ(contentTypeFor("a.svg"), "image/svg+xml");
    EXPECT_EQ(contentTypeFor("a.woff2"), "font/woff2");
    EXPECT_EQ(contentTypeFor("a.unknown"), "application/octet-stream");
}
