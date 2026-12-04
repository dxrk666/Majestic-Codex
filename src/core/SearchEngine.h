#pragma once

#include "core/LawDatabase.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mcodex {

enum class JurisdictionFilter {
    All,
    Regional,  // R or R/F
    Federal,   // F or R/F
};

struct SearchHit {
    size_t articleIndex = 0;
    int matchedPartIndex = -1;  // >= 0 when a specific part matched best
    int score = 0;
};

struct SearchResponse {
    std::vector<SearchHit> hits;
    size_t totalMatches = 0;
    bool usedLayoutConversion = false;
    std::string convertedQuery;
};

class SearchEngine {
public:
    void BuildIndex(const LawDatabase& db);

    // maxResults == 0 returns all matching articles without truncation
    SearchResponse Search(
        std::string_view rawQuery,
        std::string_view codeIdFilter = {},
        JurisdictionFilter jurFilter = JurisdictionFilter::All,
        size_t maxResults = 0) const;

    size_t IndexedArticleCount() const { return entries_.size(); }

private:
    struct IndexedPart {
        std::string partNorm;
        std::string partDigits;
        std::string textNorm;
        std::string notesNorm;
        std::string exceptionsNorm;
        std::string rawPunishmentNorm;
        uint8_t jurMask = 0;  // bit 0 = R, bit 1 = F
    };

    struct IndexedArticle {
        size_t articleIndex = 0;
        std::string codeId;
        std::string codeShortNorm;
        std::string numberNorm;
        std::string numberCompact;       // digits & dots only (e.g. "12.8" or "3.9" for PK Гл. III ст. 9)
        std::string chapterNorm;
        std::string titleNorm;
        std::vector<std::string> keywordsNorm;
        std::vector<IndexedPart> parts;
        uint8_t jurMask = 0;
        bool hasStructuredPunishment = false;
        int maxStars = 0;
    };

    struct ScoredResult {
        int score = 0;
        int matchedPart = -1;
    };

    ScoredResult ScoreArticleAgainstQuery(const IndexedArticle& item, const std::string& normQuery) const;

    std::vector<IndexedArticle> entries_;
};

}  // namespace mcodex
