#include "core/SearchEngine.h"

#include "core/TextNormalizer.h"

#include <algorithm>
#include <cctype>

namespace mcodex {

namespace {

constexpr uint8_t kJurBitR = 1u << 0;
constexpr uint8_t kJurBitF = 1u << 1;

uint8_t ParseJurMask(std::string_view jur) {
    uint8_t mask = 0;
    if (jur.find('R') != std::string_view::npos || jur.find('r') != std::string_view::npos) {
        mask |= kJurBitR;
    }
    if (jur.find('F') != std::string_view::npos || jur.find('f') != std::string_view::npos) {
        mask |= kJurBitF;
    }
    return mask;
}

bool MatchesJurFilter(uint8_t mask, JurisdictionFilter filter) {
    switch (filter) {
        case JurisdictionFilter::Regional:
            return (mask & kJurBitR) != 0;
        case JurisdictionFilter::Federal:
            return (mask & kJurBitF) != 0;
        case JurisdictionFilter::All:
        default:
            return true;
    }
}

std::string ExtractDigitsAndDots(std::string_view s) {
    std::string out;
    for (char ch : s) {
        if ((ch >= '0' && ch <= '9') || ch == '.') {
            out.push_back(ch);
        }
    }
    while (!out.empty() && out.front() == '.') out.erase(out.begin());
    while (!out.empty() && out.back() == '.') out.pop_back();
    return out;
}

// Convert PK number like "гл. iii ст. 9" -> "3.9" for natural numeric queries
std::string BuildCompactNumberAlias(std::string_view numberNorm) {
    const auto tokens = TextNormalizer::Tokenize(numberNorm);
    if (tokens.size() == 1) {
        return ExtractDigitsAndDots(tokens[0]);
    }
    std::string chapNum;
    std::string artNum;
    for (size_t i = 0; i < tokens.size(); ++i) {
        std::string clean = tokens[i];
        while (!clean.empty() && (clean.back() == '.' || clean.back() == ',')) clean.pop_back();
        if (chapNum.empty()) {
            const std::string roman = TextNormalizer::RomanToArabic(clean);
            if (!roman.empty()) {
                chapNum = roman;
                continue;
            }
        }
        const std::string digits = ExtractDigitsAndDots(clean);
        if (!digits.empty()) {
            if (artNum.empty()) {
                artNum = digits;
            }
        }
    }
    if (!chapNum.empty() && !artNum.empty()) {
        return chapNum + "." + artNum;
    }
    if (!chapNum.empty()) {
        return chapNum;
    }
    return ExtractDigitsAndDots(numberNorm);
}

std::string MapCodeTokenToId(std::string_view tok) {
    if (tok == "ук" || tok == "uk") return "UK";
    if (tok == "ак" || tok == "ak") return "AK";
    if (tok == "дк" || tok == "dk") return "DK";
    if (tok == "пк" || tok == "pk") return "PK";
    return {};
}

bool LooksLikePartToken(std::string_view tok, std::string& outDigits) {
    // Matches "ч.2", "ч2", "ч.1.1", "п.1", "п1"
    // UTF-8: "ч" = \xD1\x87, "п" = \xD0\xBF
    std::string_view rest;
    if (tok.size() >= 3 && tok[0] == '\xD1' && tok[1] == '\x87') {
        rest = tok.substr(2);
    } else if (tok.size() >= 3 && tok[0] == '\xD0' && tok[1] == '\xBF') {
        rest = tok.substr(2);
    } else {
        return false;
    }
    if (!rest.empty() && rest.front() == '.') {
        rest.remove_prefix(1);
    }
    if (rest.empty()) return false;
    for (char c : rest) {
        if (!((c >= '0' && c <= '9') || c == '.')) return false;
    }
    outDigits = std::string(rest);
    return true;
}

bool IsMostlyNumericArticleToken(std::string_view tok) {
    if (tok.empty()) return false;
    bool hasDigit = false;
    for (char c : tok) {
        if (c >= '0' && c <= '9') {
            hasDigit = true;
        } else if (c != '.' && c != ',') {
            return false;
        }
    }
    return hasDigit;
}

// Strips 1 trailing UTF-8 codepoint from a >= 5-char word to match Russian case endings
// (e.g. "миранда" -> "миранд" matches "правило миранды", "взятка" -> "взятк").
std::string StripOneUtf8CharForStem(std::string_view word) {
    size_t cpCount = 0;
    size_t lastCpStart = 0;
    size_t i = 0;
    while (i < word.size()) {
        lastCpStart = i;
        const unsigned char c = static_cast<unsigned char>(word[i]);
        if (c < 0x80) i += 1;
        else if ((c & 0xE0) == 0xC0) i += 2;
        else if ((c & 0xF0) == 0xE0) i += 3;
        else i += 4;
        ++cpCount;
    }
    if (cpCount < 5 || lastCpStart == 0) return {};
    return std::string(word.substr(0, lastCpStart));
}

}  // namespace

void SearchEngine::BuildIndex(const LawDatabase& db) {
    entries_.clear();
    entries_.reserve(db.articles.size());

    for (size_t i = 0; i < db.articles.size(); ++i) {
        const Article& art = db.articles[i];
        IndexedArticle idx;
        idx.articleIndex = i;
        idx.codeId = art.code;
        if (const CodeInfo* ci = db.FindCode(art.code); ci != nullptr) {
            idx.codeShortNorm = TextNormalizer::Normalize(ci->shortName);
        } else {
            idx.codeShortNorm = TextNormalizer::Normalize(art.code);
        }

        idx.numberNorm = TextNormalizer::Normalize(art.number);
        idx.numberCompact = BuildCompactNumberAlias(idx.numberNorm);
        idx.chapterNorm = TextNormalizer::Normalize(art.chapter);
        idx.titleNorm = TextNormalizer::Normalize(art.title);

        idx.keywordsNorm.reserve(art.keywords.size());
        for (const auto& kw : art.keywords) {
            std::string n = TextNormalizer::Normalize(kw);
            if (!n.empty()) idx.keywordsNorm.push_back(std::move(n));
        }

        idx.parts.reserve(art.parts.size());
        for (const auto& part : art.parts) {
            IndexedPart ip;
            ip.partNorm = TextNormalizer::Normalize(part.part);
            ip.partDigits = ExtractDigitsAndDots(ip.partNorm);
            ip.textNorm = TextNormalizer::Normalize(part.text);
            ip.rawPunishmentNorm = TextNormalizer::Normalize(part.punishment.raw);
            ip.jurMask = ParseJurMask(part.jurisdiction);
            idx.jurMask |= ip.jurMask;
            if (part.punishment.HasStructuredSanction()) {
                idx.hasStructuredPunishment = true;
            }
            idx.maxStars = std::max(idx.maxStars, part.punishment.stars);

            std::string notesCat;
            for (const auto& n : part.notes) {
                if (!notesCat.empty()) notesCat.push_back(' ');
                notesCat += TextNormalizer::Normalize(n);
            }
            ip.notesNorm = std::move(notesCat);

            std::string excCat;
            for (const auto& e : part.exceptions) {
                if (!excCat.empty()) excCat.push_back(' ');
                excCat += TextNormalizer::Normalize(e);
            }
            ip.exceptionsNorm = std::move(excCat);

            idx.parts.push_back(std::move(ip));
        }

        entries_.push_back(std::move(idx));
    }
}

SearchEngine::ScoredResult SearchEngine::ScoreArticleAgainstQuery(
    const IndexedArticle& item, const std::string& normQuery) const {
    if (normQuery.empty()) return {1, -1};

    const std::string numQuery = TextNormalizer::NormalizeArticleQuery(normQuery);
    auto tokens = TextNormalizer::Tokenize(numQuery);
    if (tokens.empty()) return {0, -1};

    // Extract optional explicit code prefix ("ук 12.8") and part filter ("ч.2" / "ч2" / "часть 2")
    std::string explicitCodeId;
    std::string requestedPartDigits;
    std::vector<std::string> coreTokens;
    coreTokens.reserve(tokens.size());

    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::string& tok = tokens[i];
        if (explicitCodeId.empty()) {
            const std::string mapped = MapCodeTokenToId(tok);
            if (!mapped.empty()) {
                explicitCodeId = mapped;
                continue;
            }
        }
        // Skip filler words "ст", "ст.", "статья", "гл", "гл."
        if (tok == "ст" || tok == "ст." || tok == "статья" || tok == "гл" || tok == "гл.") {
            continue;
        }
        // "ч" or "ч." or "часть" followed by number
        if ((tok == "ч" || tok == "ч." || tok == "часть" || tok == "п" || tok == "п." || tok == "пункт") &&
            i + 1 < tokens.size() && IsMostlyNumericArticleToken(tokens[i + 1])) {
            requestedPartDigits = ExtractDigitsAndDots(tokens[i + 1]);
            ++i;
            continue;
        }
        std::string pd;
        if (LooksLikePartToken(tok, pd)) {
            requestedPartDigits = pd;
            continue;
        }
        coreTokens.push_back(tok);
    }

    if (!explicitCodeId.empty() && item.codeId != explicitCodeId) {
        return {0, -1};
    }

    // Check if query was solely a code name (e.g. "ук" or "дк")
    if (coreTokens.empty()) {
        return {!explicitCodeId.empty() ? 500 : 0, -1};
    }

    int score = 0;
    int matchedPart = -1;

    // 1. Direct article number match (highest priority)
    if (coreTokens.size() == 1 && IsMostlyNumericArticleToken(coreTokens[0])) {
        const std::string targetNum = ExtractDigitsAndDots(coreTokens[0]);
        if (!targetNum.empty()) {
            if (item.numberCompact == targetNum || item.numberNorm == targetNum) {
                score = 1000;
            } else if (item.numberCompact.rfind(targetNum + ".", 0) == 0 ||
                       item.numberCompact.rfind(targetNum, 0) == 0) {
                score = 760;
            }
        }
    }

    // 2. Multi-token or keyword/title/body search
    if (score == 0) {
        // Exact full phrase against keywords
        std::string joinedCore;
        for (size_t i = 0; i < coreTokens.size(); ++i) {
            if (i > 0) joinedCore.push_back(' ');
            joinedCore += coreTokens[i];
        }

        for (size_t ki = 0; ki < item.keywordsNorm.size(); ++ki) {
            const auto& kw = item.keywordsNorm[ki];
            if (kw == joinedCore) {
                score = std::max(score, (ki == 0) ? 655 : 640);
            } else if (kw.find(joinedCore) != std::string::npos) {
                score = std::max(score, 520);
            }
        }

        if (item.titleNorm.find(joinedCore) != std::string::npos) {
            score = (score > 0) ? (score + 100) : 560;
        } else if (coreTokens.size() == 1) {
            const std::string stem = StripOneUtf8CharForStem(coreTokens[0]);
            if (!stem.empty() && item.titleNorm.find(stem) != std::string::npos) {
                score = (score > 0) ? (score + 95) : 510;
            }
        }

        // Token-by-token AND matching across all fields
        bool allMatchedSomewhere = true;
        bool allInTitleKwOrNum = true;
        int tokenBonus = 0;

        for (const auto& tok : coreTokens) {
            const std::string romanConv = TextNormalizer::RomanToArabic(tok);
            bool inNum = (item.numberNorm.find(tok) != std::string::npos) ||
                         (!item.numberCompact.empty() && item.numberCompact.find(tok) != std::string::npos) ||
                         (!romanConv.empty() && item.numberCompact.rfind(romanConv + ".", 0) == 0);
            bool inTitle = (item.titleNorm.find(tok) != std::string::npos);
            bool inChapter = (item.chapterNorm.find(tok) != std::string::npos);
            bool inKw = false;
            for (const auto& kw : item.keywordsNorm) {
                if (kw == tok) {
                    inKw = true;
                    tokenBonus += 45;
                    break;
                }
                if (kw.find(tok) != std::string::npos) {
                    inKw = true;
                    tokenBonus += 25;
                    break;
                }
            }

            if (inNum) tokenBonus += 50;
            if (inTitle) tokenBonus += 35;
            if (inChapter) tokenBonus += 15;

            if (inNum || inTitle || inKw || inChapter) {
                continue;
            }

            allInTitleKwOrNum = false;
            bool inPartBody = false;
            for (size_t pi = 0; pi < item.parts.size(); ++pi) {
                const auto& p = item.parts[pi];
                if (p.textNorm.find(tok) != std::string::npos ||
                    p.notesNorm.find(tok) != std::string::npos ||
                    p.exceptionsNorm.find(tok) != std::string::npos ||
                    p.rawPunishmentNorm.find(tok) != std::string::npos) {
                    inPartBody = true;
                    if (matchedPart < 0) matchedPart = static_cast<int>(pi);
                    tokenBonus += 10;
                    break;
                }
            }

            if (!inPartBody) {
                allMatchedSomewhere = false;
                break;
            }
        }

        if (allMatchedSomewhere) {
            const int base = allInTitleKwOrNum ? 380 : 220;
            score = std::max(score, base + std::min(tokenBonus, 160));
        }

        // Priority boost during word/keyword search for Special Part articles with real
        // structured punishments (UK/AK/DK) so actionable offences (e.g. UK 12.8) rank
        // cleanly above General Part informational articles (e.g. UK 4.13).
        if (score > 0 && item.hasStructuredPunishment) {
            score += 110 + std::clamp(item.maxStars, 0, 5) * 4;
        }
    }

    if (score == 0) {
        return {0, -1};
    }

    // Explicit code bonus
    if (!explicitCodeId.empty()) {
        score += 80;
    }

    // Requested part match ("12.8 ч2")
    if (!requestedPartDigits.empty()) {
        bool foundPart = false;
        for (size_t pi = 0; pi < item.parts.size(); ++pi) {
            if (item.parts[pi].partDigits == requestedPartDigits) {
                matchedPart = static_cast<int>(pi);
                foundPart = true;
                score += 60;
                break;
            }
        }
        if (!foundPart) {
            score = std::max(1, score - 120);
        }
    }

    return {score, matchedPart};
}

SearchResponse SearchEngine::Search(
    std::string_view rawQuery,
    std::string_view codeIdFilter,
    JurisdictionFilter jurFilter,
    size_t maxResults) const {
    SearchResponse response;

    const std::string primaryQuery = TextNormalizer::Normalize(rawQuery);
    const std::string convertedQuery = TextNormalizer::ConvertEnLayoutToRu(rawQuery);
    const bool tryConverted = !convertedQuery.empty() && (convertedQuery != primaryQuery);

    if (primaryQuery.empty()) {
        const size_t reserveCount = (maxResults == 0) ? entries_.size() : std::min(entries_.size(), maxResults);
        response.hits.reserve(reserveCount);
        for (const auto& item : entries_) {
            if (!codeIdFilter.empty() && item.codeId != codeIdFilter) continue;
            if (jurFilter != JurisdictionFilter::All && !MatchesJurFilter(item.jurMask, jurFilter)) continue;
            ++response.totalMatches;
            if (maxResults == 0 || response.hits.size() < maxResults) {
                response.hits.push_back(SearchHit{item.articleIndex, -1, 1});
            }
        }
        return response;
    }

    int bestPrimaryScore = 0;
    int bestConvertedScore = 0;

    std::vector<SearchHit> candidates;
    candidates.reserve(64);

    for (const auto& item : entries_) {
        if (!codeIdFilter.empty() && item.codeId != codeIdFilter) continue;
        if (jurFilter != JurisdictionFilter::All && !MatchesJurFilter(item.jurMask, jurFilter)) continue;

        const ScoredResult r1 = ScoreArticleAgainstQuery(item, primaryQuery);
        bestPrimaryScore = std::max(bestPrimaryScore, r1.score);

        ScoredResult best = r1;
        if (tryConverted) {
            const ScoredResult r2 = ScoreArticleAgainstQuery(item, convertedQuery);
            bestConvertedScore = std::max(bestConvertedScore, r2.score);
            // Prefer primary query on tie so real English terms (Green, White, EMS, Stop) stay exact
            if (r2.score > best.score + 5) {
                best = r2;
            }
        }

        if (best.score > 0) {
            candidates.push_back(SearchHit{item.articleIndex, best.matchedPart, best.score});
        }
    }

    std::stable_sort(candidates.begin(), candidates.end(), [](const SearchHit& a, const SearchHit& b) {
        return a.score > b.score;
    });

    response.totalMatches = candidates.size();
    if (maxResults > 0 && candidates.size() > maxResults) {
        candidates.resize(maxResults);
    }

    response.hits = std::move(candidates);
    if (tryConverted && bestConvertedScore > bestPrimaryScore + 5 && !response.hits.empty()) {
        response.usedLayoutConversion = true;
        response.convertedQuery = convertedQuery;
    }
    return response;
}

}  // namespace mcodex
