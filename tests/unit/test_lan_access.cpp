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

// A registry with pairing open for a day from t0, as after the owner opened it.
struct Open : ClientRegistry {
    explicit Open(const fs::path& file) : ClientRegistry(file) { openPairing(t0, std::chrono::hours(24)); }
};

} // namespace

TEST(LanPairing, ACodeBecomesALongLivedToken) {
    Open reg(freshFile("pair"));
    const auto code = reg.requestPairing("Phone", t0).code.value();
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
    Open reg(freshFile("once"));
    const auto code = reg.requestPairing("Mac", t0).code.value();
    ASSERT_TRUE(reg.confirm(code, t0).token);
    EXPECT_FALSE(reg.confirm(code, t0).token);
}

TEST(LanPairing, ACodeExpires) {
    Open reg(freshFile("expire"));
    const auto code = reg.requestPairing("Mac", t0).code.value();
    const auto r = reg.confirm(code, t0 + kPairingCodeLifetime + seconds(1));
    EXPECT_FALSE(r.token);
    EXPECT_EQ(r.error, "expired");
}

TEST(LanPairing, WrongCodesCloseThePairing) {
    Open reg(freshFile("wrong"));
    const auto code = reg.requestPairing("Mac", t0).code.value();
    const std::string wrong = code == "000000" ? "111111" : "000000";
    for (int i = 0; i < kMaxPairingAttempts; ++i) EXPECT_FALSE(reg.confirm(wrong, t0).token);
    EXPECT_FALSE(reg.confirm(code, t0).token); // even the right one, now
    EXPECT_FALSE(reg.pendingCode(t0).has_value());
}

TEST(LanPairing, ANewRequestWaitsForTheOldCodeToExpire) {
    Open reg(freshFile("replace"));
    const auto first = reg.requestPairing("A", t0).code.value();
    const auto later = t0 + kPairingCodeLifetime + seconds(1); // the first one expired
    const auto second = reg.requestPairing("B", later).code.value();
    ASSERT_EQ(reg.pendingCode(later), second);
    if (first != second) {
        EXPECT_FALSE(reg.confirm(first, later).token);
    }
    const auto r = reg.confirm(second, later);
    ASSERT_TRUE(r.token);
    EXPECT_EQ(reg.clients()[0].name, "B");
}

TEST(LanPairing, AValidCodeIsNeverReplaced) {
    Open reg(freshFile("often"));
    const auto code = reg.requestPairing("A", t0).code;
    ASSERT_TRUE(code);
    const auto again = reg.requestPairing("B", t0 + seconds(60)); // the code on screen stays
    EXPECT_FALSE(again.code);
    EXPECT_EQ(again.error, "busy");
    EXPECT_EQ(reg.pendingCode(t0 + seconds(60)), code);
}

TEST(LanPairing, PairingOnlyWhileTheOwnerOpenedIt) {
    ClientRegistry reg(freshFile("closed"));
    const auto shut = reg.requestPairing("A", t0);
    EXPECT_FALSE(shut.code);
    EXPECT_EQ(shut.error, "closed");
    reg.openPairing(t0, std::chrono::minutes(2));
    EXPECT_TRUE(reg.pairingOpen(t0 + seconds(30)));
    const auto code = reg.requestPairing("A", t0 + seconds(30)).code;
    ASSERT_TRUE(code);
    EXPECT_TRUE(reg.confirm(*code, t0 + seconds(40)).token);
    EXPECT_FALSE(reg.pairingOpen(t0 + std::chrono::minutes(3)));
    EXPECT_EQ(reg.requestPairing("B", t0 + std::chrono::minutes(3)).error, "closed");
}

TEST(LanPairing, AClientTokenNamesItsClient) {
    Open reg(freshFile("whose"));
    const auto token = *reg.confirm(reg.requestPairing("Phone", t0).code.value(), t0).token;
    EXPECT_EQ(reg.clientOf(token), reg.clients()[0].id);
    EXPECT_EQ(reg.clientOf("nope"), std::nullopt);
}

TEST(LanPairing, TooManyWrongCodesLockPairingForAWhile) {
    Open reg(freshFile("lock"));
    auto now = t0;
    int wrong = 0;
    while (wrong < kMaxPairingFailures) {
        const auto code = reg.requestPairing("x", now).code;
        ASSERT_TRUE(code) << wrong;
        const std::string bad = *code == "000000" ? "111111" : "000000";
        for (int i = 0; i < kMaxPairingAttempts && wrong < kMaxPairingFailures; ++i, ++wrong) reg.confirm(bad, now);
        now += kPairingCodeLifetime + seconds(1);
    }
    EXPECT_EQ(reg.requestPairing("x", now).error, "locked");
    EXPECT_EQ(reg.confirm("123456", now).error, "locked");
    EXPECT_TRUE(reg.requestPairing("x", now + kPairingLockout + seconds(1)).code);
}

TEST(LanPairing, NamesAreTrimmedAndBounded) {
    Open reg(freshFile("names"));
    ASSERT_TRUE(reg.confirm(reg.requestPairing(std::string(500, 'x'), t0).code.value(), t0).token);
    EXPECT_LE(reg.clients()[0].name.size(), kMaxClientNameBytes);
    ASSERT_TRUE(reg.confirm(reg.requestPairing("", t0).code.value(), t0).token);
    EXPECT_FALSE(reg.clients()[1].name.empty());
}

TEST(LanPairing, TokensSurviveARestartAndAreStoredHashed) {
    const auto file = freshFile("persist");
    std::string token;
    {
        Open reg(file);
        token = *reg.confirm(reg.requestPairing("Phone", t0).code.value(), t0).token;
    }
    std::ifstream in(file);
    const std::string stored((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(stored.find(token), std::string::npos); // only its hash
    const ClientRegistry again(file);
    EXPECT_TRUE(again.isValid(token));
}

TEST(LanPairing, ARevokedClientIsRefused) {
    const auto file = freshFile("revoke");
    Open reg(file);
    const auto token = *reg.confirm(reg.requestPairing("Phone", t0).code.value(), t0).token;
    const auto id = reg.clients()[0].id;
    EXPECT_TRUE(reg.revoke(id));
    EXPECT_FALSE(reg.isValid(token));
    EXPECT_FALSE(reg.revoke(id));
    const ClientRegistry again(file);
    EXPECT_FALSE(again.isValid(token));
}

TEST(LanPairing, ADamagedFileStartsEmpty) {
    const auto file = freshFile("damaged");
    std::ofstream(file) << "{ not json";
    Open reg(file);
    EXPECT_TRUE(reg.clients().empty());
}

TEST(LanPairing, TheNumberOfClientsIsBounded) {
    Open reg(freshFile("bounded"));
    for (std::size_t i = 0; i < kMaxClients; ++i) ASSERT_TRUE(reg.confirm(reg.requestPairing("c", t0).code.value(), t0).token);
    const auto r = reg.confirm(reg.requestPairing("one more", t0).code.value(), t0);
    EXPECT_FALSE(r.token);
    EXPECT_EQ(r.error, "too_many_clients");
}

TEST(LanPairing, NamesLoseControlAndBidiCharacters) {
    Open reg(freshFile("controls"));
    ASSERT_TRUE(reg.confirm(reg.requestPairing("A\x1b[2Jb\x7f" "\u202E" "c\xc2\x9b" "d", t0).code.value(), t0).token);
    EXPECT_EQ(reg.clients()[0].name, "A[2Jbcd");
}

#ifndef _WIN32
TEST(LanPairing, TheClientsFileIsPrivate) {
    const auto file = freshFile("private");
    Open reg(file);
    ASSERT_TRUE(reg.confirm(reg.requestPairing("Phone", t0).code.value(), t0).token);
    const auto perms = fs::status(file).permissions();
    EXPECT_EQ(perms & (fs::perms::group_all | fs::perms::others_all), fs::perms::none);
}
#endif

TEST(LanHost, OnlyNamesARebindingPageCannotUse) {
    EXPECT_TRUE(isTrustedHost("192.168.1.20:8787", {}));
    EXPECT_TRUE(isTrustedHost("10.0.0.1", {}));
    EXPECT_TRUE(isTrustedHost("[fe80::1]:8787", {}));
    EXPECT_TRUE(isTrustedHost("localhost:8787", {}));
    EXPECT_TRUE(isTrustedHost("Hephaestus.LOCAL:8787", {}));
    EXPECT_TRUE(isTrustedHost("studio.example:8787", {"studio.example"}));
    EXPECT_FALSE(isTrustedHost("evil.example:8787", {}));
    EXPECT_FALSE(isTrustedHost("192.168.1.20.evil.example", {}));
    EXPECT_FALSE(isTrustedHost("local:8787", {}));
    EXPECT_FALSE(isTrustedHost("", {}));
    EXPECT_FALSE(isTrustedHost("999.1.1.1", {}));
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
    std::ofstream(root / ".hidden.js") << "x";
    std::ofstream(root / "notes.txt") << "x";
    EXPECT_FALSE(resolveStaticPath(root, "/.hidden.js"));   // dotfiles
    EXPECT_FALSE(resolveStaticPath(root, "/notes.txt"));    // not a UI file type
    EXPECT_FALSE(resolveStaticPath(root, "/C:index.html")); // drive-relative on Windows
}

TEST(LanStatic, ContentTypes) {
    EXPECT_EQ(contentTypeFor("a.html"), "text/html; charset=utf-8");
    EXPECT_EQ(contentTypeFor("a.js"), "text/javascript; charset=utf-8");
    EXPECT_EQ(contentTypeFor("a.css"), "text/css; charset=utf-8");
    EXPECT_EQ(contentTypeFor("a.json"), "application/json");
    EXPECT_EQ(contentTypeFor("a.svg"), "image/svg+xml");
    EXPECT_EQ(contentTypeFor("a.woff2"), "font/woff2");
    EXPECT_EQ(contentTypeFor("a.unknown"), "");
}
