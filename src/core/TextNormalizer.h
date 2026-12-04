#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mcodex {

// UTF-8 Cyrillic & Latin normalization utilities for < 5 ms Spotlight search
class TextNormalizer {
public:
    // Lowercases UTF-8 ASCII + Cyrillic (А-Я -> а-я), folds Ё/ё -> е, collapses whitespace.
    static std::string Normalize(std::string_view utf8);

    // Converts mistakenly typed EN QWERTY characters to RU ЙЦУКЕН lowercase (e.g. "jhe;bt" -> "оружие").
    // Returns empty string if input contains no mappable Latin layout chars.
    static std::string ConvertEnLayoutToRu(std::string_view utf8);

    // Normalizes article number strings for flexible matching ("12 8 ч2" -> "12.8 ч.2", "12,8" -> "12.8").
    static std::string NormalizeArticleQuery(std::string_view utf8);

    // Splits a normalized string into whitespace-delimited search tokens.
    static std::vector<std::string> Tokenize(std::string_view normalizedUtf8);

    // Converts a Roman numeral (I..XX) to Arabic ("III" -> "3") for PK chapter search, or empty if not Roman.
    static std::string RomanToArabic(std::string_view token);
};

}  // namespace mcodex
