#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mcodex {

enum class AggMode {
    Max,
    Sum,
    SumCapped,
};

struct CalcRules {
    AggMode starsMode = AggMode::Max;
    AggMode termMode = AggMode::Max;
    AggMode fineMode = AggMode::Sum;
    int maxStars = 5;
    int maxTermMinutes = 50;
    int yearToMinutes = 10;
    int monthToMinutes = 1;
    int criminalRecordMinStars = 4;
    int bailPerStar = 30000;
    // Key = star count (1..5), value = bail amount or std::nullopt if bail is prohibited for that star level
    std::map<int, std::optional<int>> bailByStars;
};

struct ServerInfo {
    std::string id;
    std::string name;
    std::string updatedAt;
    CalcRules calcRules;
};

struct TimerPreset {
    std::string id;
    std::string label;
    int durationSec = 180;
    std::string group = "primary";  // "primary" or "secondary"
};

struct CodeInfo {
    std::string id;          // "UK", "AK", "DK", "PK"
    std::string shortName;   // "УК", "АК", "ДК", "ПК"
    std::string name;        // "Уголовный кодекс"
    bool hasJurisdiction = false;
    bool hasPunishments = true;
    std::string sourceUrl;
    std::string updatedAt;
};

struct Punishment {
    int stars = 0;
    int prisonYears = 0;
    int prisonMonths = 0;
    int fineMin = 0;
    int fineMax = 0;
    bool fineIsAlternative = false;
    std::optional<int> bail;
    bool bailAllowed = true;
    bool criminalRecord = false;
    std::string raw;

    bool HasPrison() const { return stars > 0 || prisonYears > 0 || prisonMonths > 0; }
    bool HasFine() const { return fineMax > 0; }
    bool HasStructuredSanction() const { return HasPrison() || HasFine(); }
};

struct ArticlePart {
    std::string part;          // "", "ч.1", "ч.2", "п.1"
    std::string jurisdiction;  // "", "R", "F", "R/F"
    std::string text;
    Punishment punishment;
    std::vector<std::string> notes;
    std::vector<std::string> exceptions;
};

struct Article {
    std::string id;       // "UK:12.8", "PK:III.9"
    std::string code;     // "UK"
    std::string number;   // "12.8", "Гл. III ст. 9"
    std::string chapter;  // "Глава 12. ..."
    std::string title;
    std::vector<std::string> keywords;
    std::vector<ArticlePart> parts;
};

struct Cheatsheet {
    std::string id;
    std::string title;
    bool copyable = false;
    std::string content;
};

struct LawDatabase {
    int schemaVersion = 0;
    ServerInfo server;
    std::vector<TimerPreset> timers;
    std::vector<CodeInfo> codes;
    std::vector<Article> articles;
    std::vector<Cheatsheet> cheatsheets;

    const CodeInfo* FindCode(const std::string& codeId) const;
    const Article* FindArticle(const std::string& articleId) const;
    bool IsValid() const { return schemaVersion == 1 && !server.id.empty() && !articles.empty(); }
};

bool ParseLawDatabaseFromMemory(const char* data, size_t size, LawDatabase& outDb, std::string* outError = nullptr);
bool LoadLawDatabaseFromFile(const std::filesystem::path& filePath, LawDatabase& outDb, std::string* outError = nullptr);
bool LoadEmbeddedFallbackDatabase(LawDatabase& outDb, std::string* outError = nullptr);

}  // namespace mcodex
