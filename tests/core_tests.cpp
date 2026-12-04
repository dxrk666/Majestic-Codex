#include "core/Calculator.h"
#include "core/DatabaseUpdater.h"
#include "core/LawDatabase.h"
#include "core/SearchEngine.h"
#include "core/TextNormalizer.h"
#include "core/TimerManager.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int gPassed = 0;
int gFailed = 0;

void Check(bool cond, const char* expr, int line) {
    if (cond) {
        ++gPassed;
    } else {
        ++gFailed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define EXPECT_TRUE(x) Check((x), #x, __LINE__)
#define EXPECT_EQ(a, b) Check(((a) == (b)), #a " == " #b, __LINE__)

void TestTextNormalizer() {
    using mcodex::TextNormalizer;

    EXPECT_EQ(TextNormalizer::Normalize("  ЁЖИК   и  РУЖЬЁ "), "ежик и ружье");
    EXPECT_EQ(TextNormalizer::Normalize("Статья 12.8 (R/F)"), "статья 12.8 (r/f)");
    EXPECT_EQ(TextNormalizer::NormalizeArticleQuery("12 8 ч.2"), "12.8 ч.2");
    EXPECT_EQ(TextNormalizer::NormalizeArticleQuery("12,8"), "12.8");

    // EN -> RU layout auto-conversion for GTA V
    EXPECT_EQ(TextNormalizer::ConvertEnLayoutToRu("jhe;bt"), "оружие");
    EXPECT_EQ(TextNormalizer::ConvertEnLayoutToRu("lhfrf"), "драка");
    EXPECT_EQ(TextNormalizer::ConvertEnLayoutToRu("jcr"), "оск");
    EXPECT_EQ(TextNormalizer::ConvertEnLayoutToRu("dt[br"), "вехик");
    EXPECT_EQ(TextNormalizer::ConvertEnLayoutToRu("ltabr"), "дефик");
    EXPECT_EQ(TextNormalizer::ConvertEnLayoutToRu("12.8"), "");
    EXPECT_EQ(TextNormalizer::RomanToArabic("iii"), "3");
    EXPECT_EQ(TextNormalizer::RomanToArabic("xiii"), "13");
}

void TestRealLosAngelesDatabaseAndSearch(const mcodex::LawDatabase& db) {
    EXPECT_TRUE(db.IsValid());
    EXPECT_EQ(db.server.id, "los-angeles");
    EXPECT_EQ(db.codes.size(), 4u);
    EXPECT_EQ(db.timers.size(), 7u);
    EXPECT_TRUE(db.articles.size() >= 400u);
    EXPECT_TRUE(db.cheatsheets.size() >= 2u);

    // Verify exact UK 5.5 bail table loaded
    const auto& bailMap = db.server.calcRules.bailByStars;
    EXPECT_EQ(bailMap.at(1).value(), 30000);
    EXPECT_EQ(bailMap.at(2).value(), 60000);
    EXPECT_EQ(bailMap.at(3).value(), 90000);
    EXPECT_EQ(bailMap.at(4).value(), 125000);
    EXPECT_TRUE(!bailMap.at(5).has_value());

    mcodex::SearchEngine engine;
    engine.BuildIndex(db);
    EXPECT_EQ(engine.IndexedArticleCount(), db.articles.size());

    // 0. Empty query returns full article count (no silent 150 cap) & preserves totalMatches when capped
    {
        const auto allRes = engine.Search("", "", mcodex::JurisdictionFilter::All, 0);
        EXPECT_EQ(allRes.hits.size(), db.articles.size());
        EXPECT_EQ(allRes.totalMatches, db.articles.size());

        const auto cappedRes = engine.Search("", "", mcodex::JurisdictionFilter::All, 50);
        EXPECT_EQ(cappedRes.hits.size(), 50u);
        EXPECT_EQ(cappedRes.totalMatches, db.articles.size());
    }

    // 1. Exact article number match
    {
        const auto res = engine.Search("17.1");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:17.1");
        EXPECT_TRUE(!res.usedLayoutConversion);
    }

    // 2. Flexible article + part query ("12 8 ч2")
    {
        const auto res = engine.Search("12 8 ч2");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:12.8");
        EXPECT_EQ(res.hits[0].matchedPartIndex, 1);  // ч.2
    }

    // 3. Colloquial keyword ("дефик")
    {
        const auto res = engine.Search("дефик");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:12.8");
    }

    // 4. EN->RU wrong-layout query ("jhe;bt" -> "оружие", "ltabr" -> "дефик")
    //    AND Special Part ranking priority: UK 12.8 (structured punishment) MUST rank above UK 4.13 (General Part)
    {
        const auto res = engine.Search("ltabr");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_TRUE(res.usedLayoutConversion);
        EXPECT_EQ(res.convertedQuery, "дефик");
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:12.8");
    }
    auto findRank = [&](const mcodex::SearchResponse& r, const std::string& id) -> int {
        for (size_t i = 0; i < r.hits.size(); ++i) {
            if (db.articles[r.hits[i].articleIndex].id == id) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    {
        const auto res = engine.Search("оружие");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:12.8");
        const int rank128 = findRank(res, "UK:12.8");
        const int rank413 = findRank(res, "UK:4.13");
        EXPECT_TRUE(rank128 >= 0 && rank413 >= 0 && rank128 < rank413);
    }
    {
        const auto res = engine.Search("jhe;bt");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_TRUE(res.usedLayoutConversion);
        EXPECT_EQ(res.convertedQuery, "оружие");
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:12.8");
        const int rank128 = findRank(res, "UK:12.8");
        const int rank413 = findRank(res, "UK:4.13");
        EXPECT_TRUE(rank128 >= 0 && rank413 >= 0 && rank128 < rank413);
    }
    // Direct numeric lookup for "4.13" must still return UK:4.13 at #1
    {
        const auto res = engine.Search("4.13");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "UK:4.13");
    }

    // 5. Real English term in text ("Green") must match directly without layout hijack
    {
        const auto res = engine.Search("Green", "UK");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_TRUE(!res.usedLayoutConversion);
    }

    // 6. Jurisdiction filter (R vs F)
    {
        const auto regOnly = engine.Search("14.1", "UK", mcodex::JurisdictionFilter::Regional);
        EXPECT_TRUE(regOnly.hits.empty());  // UK 14.1 is strictly (F)

        const auto fedOnly = engine.Search("14.1", "UK", mcodex::JurisdictionFilter::Federal);
        EXPECT_TRUE(!fedOnly.hits.empty());
        EXPECT_EQ(db.articles[fedOnly.hits[0].articleIndex].id, "UK:14.1");
    }

    // 7. PK chapter-scoped search ("миранда" and "пк 3.9")
    {
        const auto res = engine.Search("миранда", "PK");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "PK:IV.1");
    }
    {
        const auto res = engine.Search("пк 3.9");
        EXPECT_TRUE(!res.hits.empty());
        EXPECT_EQ(db.articles[res.hits[0].articleIndex].id, "PK:III.9");
    }

    // 8. Performance budget: Spotlight search MUST be < 5 ms
    {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) {
            volatile size_t n = engine.Search("оружие").hits.size();
            (void)n;
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double avgMs =
            std::chrono::duration<double, std::milli>(t1 - t0).count() / 20.0;
        std::cout << "[BENCH] Spotlight search avg: " << avgMs << " ms (budget < 5.0 ms)\n";
        EXPECT_TRUE(avgMs < 5.0);
    }
}

void TestCalculatorRules(const mcodex::LawDatabase& db) {
    const mcodex::CalcRules& rules = db.server.calcRules;

    const auto* uk171 = db.FindArticle("UK:17.1");
    const auto* uk128 = db.FindArticle("UK:12.8");
    const auto* uk101 = db.FindArticle("UK:10.1");
    const auto* ak22 = db.FindArticle("AK:2.2");
    const auto* ak23 = db.FindArticle("AK:2.3");
    const auto* dk31 = db.FindArticle("DK:31");
    EXPECT_TRUE(uk171 && uk128 && uk101 && ak22 && ak23 && dk31);
    if (!(uk171 && uk128 && uk101 && ak22 && ak23 && dk31)) return;

    // 1. Absorption (UK 17.1 5★ + UK 12.8 ч.3 3★ -> MAX = 5★, 50 min, bail denied per 5★ table, CR=true)
    {
        mcodex::DetentionCalculator calc;
        calc.AddItem(db, *uk171, 0);
        calc.AddItem(db, *uk128, 2);  // ч.3: 3★ / 3y or $30k
        const auto s = calc.Compute(rules);
        EXPECT_EQ(s.totalStars, 5);
        EXPECT_EQ(s.totalMinutes, 50);
        EXPECT_EQ(s.fineMax, 0);  // ч.3 defaults to prison term, not alt fine
        EXPECT_TRUE(s.criminalRecord);
        EXPECT_TRUE(s.hasBail);
        EXPECT_TRUE(!s.bailAllowed);  // 5★ bail prohibited by UK 5.5
        EXPECT_EQ(s.articlesText, "17.1, 12.8 ч.3 УК");
        EXPECT_TRUE(s.fullSummaryText.find("50 мин") != std::string::npos);
        EXPECT_TRUE(s.fullSummaryText.find("Судимость: Да") != std::string::npos);
        EXPECT_TRUE(s.fullSummaryText.find("Залог: Запрещён") != std::string::npos);
    }

    // 2. Alternative fine toggle on UK 12.8 ч.1 (4★ / 4y OR $40,000)
    {
        mcodex::DetentionCalculator calc;
        const int id = calc.AddItem(db, *uk128, 0);  // ч.1: 4★ / 4y or $40,000

        // Default = Prison term -> 4★, 40 min, $125,000 bail, CR=true, fine=$0
        const auto sPrison = calc.Compute(rules);
        EXPECT_EQ(sPrison.totalStars, 4);
        EXPECT_EQ(sPrison.totalMinutes, 40);
        EXPECT_EQ(sPrison.fineMax, 0);
        EXPECT_TRUE(sPrison.criminalRecord);
        EXPECT_TRUE(sPrison.bailAllowed);
        EXPECT_EQ(sPrison.bailAmount, 125000);

        // Toggle to Fine -> 0★, 0 min, $40,000 fine, CR=false, no bail
        EXPECT_TRUE(calc.SetUseAlternativeFine(id, true));
        const auto sFine = calc.Compute(rules);
        EXPECT_EQ(sFine.totalStars, 0);
        EXPECT_EQ(sFine.totalMinutes, 0);
        EXPECT_EQ(sFine.fineMin, 40000);
        EXPECT_EQ(sFine.fineMax, 40000);
        EXPECT_TRUE(!sFine.criminalRecord);
        EXPECT_TRUE(!sFine.hasBail);
    }

    // 3. Mixed UK + AK + DK: UK 10.1 ч.1 (1★, $30k bail, CR=false) + AK 2.2 ($3k-$7k) + DK 31 (up to $15k)
    {
        mcodex::DetentionCalculator calc;
        calc.AddItem(db, *uk101, 0);  // ч.1: 1★ / 1y or $25k (default prison)
        calc.AddItem(db, *ak22, 0);   // $3,000 - $7,000
        calc.AddItem(db, *dk31, 0);   // up to $15,000 (0 - 15,000)
        const auto s = calc.Compute(rules);
        EXPECT_EQ(s.totalStars, 1);
        EXPECT_EQ(s.totalMinutes, 10);
        EXPECT_EQ(s.fineMin, 3000);
        EXPECT_EQ(s.fineMax, 22000);
        EXPECT_TRUE(!s.criminalRecord);
        EXPECT_TRUE(s.bailAllowed);
        EXPECT_EQ(s.bailAmount, 30000);
        EXPECT_EQ(s.articlesText, "10.1 ч.1 УК, 2.2 АК, 31 ДК");
    }

    // 4. Months conversion (AK 2.3 ч.1: $20k OR up to 20 months arrest -> 20 min)
    {
        mcodex::DetentionCalculator calc;
        calc.AddItem(db, *ak23, 0);
        const auto s = calc.Compute(rules);
        EXPECT_EQ(s.totalStars, 0);
        EXPECT_EQ(s.totalMinutes, 20);
        EXPECT_EQ(s.displayYears, 2);
        EXPECT_EQ(s.displayMonths, 0);
    }
}

void TestTimerManager() {
    mcodex::TimerManager tm;
    const int id1 = tm.StartCustom("Адвокат", 10);
    const int id2 = tm.StartCustom("Звонок", 5);
    EXPECT_TRUE(tm.HasRunningTimers());
    EXPECT_EQ(tm.Timers().size(), 2u);

    auto r1 = tm.TickDeltaSeconds(3);
    EXPECT_TRUE(r1.anyChanged);
    EXPECT_TRUE(!r1.anyJustExpired);
    EXPECT_EQ(tm.Timers()[0].remainingSec, 7);
    EXPECT_EQ(tm.Timers()[1].remainingSec, 2);

    EXPECT_TRUE(tm.TogglePause(id1));
    auto r2 = tm.TickDeltaSeconds(2);
    EXPECT_TRUE(r2.anyChanged);
    EXPECT_TRUE(r2.anyJustExpired);
    EXPECT_EQ(tm.Timers()[0].remainingSec, 7);  // paused
    EXPECT_TRUE(tm.Timers()[1].expired);
    EXPECT_EQ(tm.Timers()[1].remainingSec, 0);
    EXPECT_TRUE(!tm.HasRunningTimers());

    EXPECT_TRUE(tm.Reset(id2));
    EXPECT_EQ(tm.Timers()[1].remainingSec, 5);
    EXPECT_TRUE(!tm.Timers()[1].expired);
    EXPECT_TRUE(tm.HasRunningTimers());

    EXPECT_TRUE(tm.Remove(id1));
    EXPECT_EQ(tm.Timers().size(), 1u);
    tm.Clear();
    EXPECT_TRUE(!tm.HasAnyTimers());
}

void TestBCryptSha256AndSemVer(const std::filesystem::path& dataDir) {
    // Standard SHA-256 test vector ("abc")
    const std::string abc = "abc";
    EXPECT_EQ(
        mcodex::ComputeSha256Hex(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // Cross-check C++ BCrypt SHA-256 against Python-generated data/manifest.json!
    const auto manifestPath = dataDir / "manifest.json";
    const auto serverPath = dataDir / "servers" / "los-angeles.json";
    std::ifstream ifs(manifestPath, std::ios::binary);
    EXPECT_TRUE(ifs.is_open());
    if (ifs.is_open()) {
        const auto mf = nlohmann::json::parse(ifs);
        const std::string expectedSha = mf["servers"][0]["sha256"].get<std::string>();
        const std::string actualSha = mcodex::ComputeFileSha256Hex(serverPath);
        EXPECT_EQ(actualSha, expectedSha);
    }

    // SemVer comparison
    EXPECT_TRUE(mcodex::IsNewerSemVer("1.0.0", "1.0.1"));
    EXPECT_TRUE(mcodex::IsNewerSemVer("1.0.9", "1.0.10"));
    EXPECT_TRUE(mcodex::IsNewerSemVer("1.0.0", "v1.1.0"));
    EXPECT_TRUE(!mcodex::IsNewerSemVer("1.0.0", "1.0.0"));
    EXPECT_TRUE(!mcodex::IsNewerSemVer("1.2.0", "1.1.9"));
}

void TestFontGlyphCoverage(const std::filesystem::path& dbPath) {
    // Mirror exact Unicode codepoint ranges loaded by DCompRenderer::BuildGlyphRanges + Segoe UI Symbol
    auto isCovered = [](uint32_t cp) -> bool {
        if (cp == 0x09 || cp == 0x0A || cp == 0x0D) return true;
        if (cp >= 0x0020 && cp <= 0x00FF) return true;  // Basic Latin + Latin-1 (« » §)
        if (cp >= 0x0400 && cp <= 0x052F) return true;  // Cyrillic + Supplement
        if (cp >= 0x2DE0 && cp <= 0x2DFF) return true;  // Cyrillic Extended-A
        if (cp >= 0xA640 && cp <= 0xA69F) return true;  // Cyrillic Extended-B
        if (cp >= 0x2010 && cp <= 0x2027) return true;  // General Punctuation (– — ‘ ’ “ ” „ • …)
        if (cp == 0x20BD || cp == 0x2116) return true;  // ₽ №
        if (cp >= 0x2190 && cp <= 0x21BA) return true;  // Arrows
        if (cp >= 0x25B6 && cp <= 0x25CF) return true;  // Geometric indicators
        if (cp >= 0x2605 && cp <= 0x2606) return true;  // ★ ☆
        if (cp >= 0x2713 && cp <= 0x2715) return true;  // ✓ ✔ ✕
        return false;
    };

    std::ifstream ifs(dbPath, std::ios::binary);
    EXPECT_TRUE(ifs.is_open());
    if (!ifs.is_open()) return;
    const std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

    size_t missingCount = 0;
    size_t i = 0;
    while (i < raw.size()) {
        const unsigned char b0 = static_cast<unsigned char>(raw[i]);
        uint32_t cp = 0;
        if (b0 < 0x80) {
            cp = b0;
            i += 1;
        } else if ((b0 & 0xE0) == 0xC0 && i + 1 < raw.size()) {
            cp = ((b0 & 0x1Fu) << 6) | (static_cast<unsigned char>(raw[i + 1]) & 0x3Fu);
            i += 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < raw.size()) {
            cp = ((b0 & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(raw[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(raw[i + 2]) & 0x3Fu);
            i += 3;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < raw.size()) {
            cp = ((b0 & 0x07u) << 18) |
                 ((static_cast<unsigned char>(raw[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(raw[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(raw[i + 3]) & 0x3Fu);
            i += 4;
        } else {
            ++missingCount;
            i += 1;
            continue;
        }
        if (!isCovered(cp)) {
            ++missingCount;
        }
    }
    EXPECT_EQ(missingCount, 0u);
}

}  // namespace

int main() {
    const std::filesystem::path dataDir = MCODEX_DATA_DIR;
    const auto dbPath = dataDir / "servers" / "los-angeles.json";

    TestTextNormalizer();

    mcodex::LawDatabase db;
    std::string err;
    EXPECT_TRUE(mcodex::LoadLawDatabaseFromFile(dbPath, db, &err));
    if (!err.empty()) {
        std::cerr << "DB load error: " << err << "\n";
    }

    TestRealLosAngelesDatabaseAndSearch(db);
    TestCalculatorRules(db);
    TestTimerManager();
    TestBCryptSha256AndSemVer(dataDir);
    TestFontGlyphCoverage(dbPath);

    std::cout << "=== mcodex_core_tests: " << gPassed << " passed, " << gFailed << " failed ===\n";
    return (gFailed == 0) ? 0 : 1;
}
