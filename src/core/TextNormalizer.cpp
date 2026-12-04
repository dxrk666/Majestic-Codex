#include "core/TextNormalizer.h"

#include <cstdint>

namespace mcodex {

namespace {

// Decode one UTF-8 codepoint starting at pos, advancing pos.
uint32_t DecodeUtf8(std::string_view s, size_t& pos) {
    const unsigned char c0 = static_cast<unsigned char>(s[pos]);
    if (c0 < 0x80) {
        pos += 1;
        return c0;
    }
    if ((c0 & 0xE0) == 0xC0 && pos + 1 < s.size()) {
        const unsigned char c1 = static_cast<unsigned char>(s[pos + 1]);
        if ((c1 & 0xC0) == 0x80) {
            pos += 2;
            return ((c0 & 0x1Fu) << 6) | (c1 & 0x3Fu);
        }
    }
    if ((c0 & 0xF0) == 0xE0 && pos + 2 < s.size()) {
        const unsigned char c1 = static_cast<unsigned char>(s[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(s[pos + 2]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            pos += 3;
            return ((c0 & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
        }
    }
    if ((c0 & 0xF8) == 0xF0 && pos + 3 < s.size()) {
        const unsigned char c1 = static_cast<unsigned char>(s[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(s[pos + 2]);
        const unsigned char c3 = static_cast<unsigned char>(s[pos + 3]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
            pos += 4;
            return ((c0 & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
        }
    }
    pos += 1;
    return 0xFFFD;
}

void EncodeUtf8(uint32_t cp, std::string& out) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

uint32_t FoldLower(uint32_t cp) {
    // ASCII A-Z -> a-z
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    // Cyrillic А-Я (0x0410..0x042F) -> а-я (0x0430..0x044F)
    if (cp >= 0x0410 && cp <= 0x042F) return cp + 0x20;
    // Ё (0x0401) and ё (0x0451) -> е (0x0435)
    if (cp == 0x0401 || cp == 0x0451) return 0x0435;
    return cp;
}

// Standard Windows EN QWERTY -> RU ЙЦУКЕН mapping (normalized with ё->е)
uint32_t MapEnCharToRu(char ch) {
    switch (ch) {
        case 'q': case 'Q': return 0x0439;  // й
        case 'w': case 'W': return 0x0446;  // ц
        case 'e': case 'E': return 0x0443;  // у
        case 'r': case 'R': return 0x043A;  // к
        case 't': case 'T': return 0x0435;  // е
        case 'y': case 'Y': return 0x043D;  // н
        case 'u': case 'U': return 0x0433;  // г
        case 'i': case 'I': return 0x0448;  // ш
        case 'o': case 'O': return 0x0449;  // щ
        case 'p': case 'P': return 0x0437;  // з
        case '[': case '{': return 0x0445;  // х
        case ']': case '}': return 0x044A;  // ъ
        case 'a': case 'A': return 0x0444;  // ф
        case 's': case 'S': return 0x044B;  // ы
        case 'd': case 'D': return 0x0432;  // в
        case 'f': case 'F': return 0x0430;  // а
        case 'g': case 'G': return 0x043F;  // п
        case 'h': case 'H': return 0x0440;  // р
        case 'j': case 'J': return 0x043E;  // о
        case 'k': case 'K': return 0x043B;  // л
        case 'l': case 'L': return 0x0434;  // д
        case ';': case ':': return 0x0436;  // ж
        case '\'': case '"': return 0x044D; // э
        case 'z': case 'Z': return 0x044F;  // я
        case 'x': case 'X': return 0x0447;  // ч
        case 'c': case 'C': return 0x0441;  // с
        case 'v': case 'V': return 0x043C;  // м
        case 'b': case 'B': return 0x0438;  // и
        case 'n': case 'N': return 0x0442;  // т
        case 'm': case 'M': return 0x044C;  // ь
        case ',': case '<': return 0x0431;  // б
        case '.': case '>': return 0x044E;  // ю
        case '`': case '~': return 0x0435;  // ё -> е
        default: return 0;
    }
}

bool IsWhitespace(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x00A0;
}

}  // namespace

std::string TextNormalizer::Normalize(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());

    bool prevSpace = true;
    size_t pos = 0;
    while (pos < utf8.size()) {
        const uint32_t cp = FoldLower(DecodeUtf8(utf8, pos));
        if (IsWhitespace(cp)) {
            if (!prevSpace) {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        EncodeUtf8(cp, out);
        prevSpace = false;
    }

    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string TextNormalizer::ConvertEnLayoutToRu(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size() * 2);

    bool hasLatinLetter = false;
    bool prevSpace = true;
    size_t pos = 0;
    while (pos < utf8.size()) {
        const size_t start = pos;
        const uint32_t cp = DecodeUtf8(utf8, pos);
        if (IsWhitespace(cp)) {
            if (!prevSpace) {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }

        if (cp < 0x80) {
            const char ch = static_cast<char>(cp);
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) {
                hasLatinLetter = true;
            }
            const uint32_t mapped = MapEnCharToRu(ch);
            if (mapped != 0) {
                EncodeUtf8(mapped, out);
                prevSpace = false;
                continue;
            }
        }

        // Preserve digits, already-Cyrillic chars, and unmapped symbols
        const uint32_t folded = FoldLower(cp);
        EncodeUtf8(folded, out);
        prevSpace = false;
        (void)start;
    }

    if (!hasLatinLetter) {
        return {};
    }
    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string TextNormalizer::NormalizeArticleQuery(std::string_view utf8) {
    const std::string norm = Normalize(utf8);
    if (norm.empty()) return {};

    // Convert commas between digits into dots ("12,8" -> "12.8")
    // and spaces between digits into dots ("12 8" -> "12.8") when looking like an article number.
    std::string out;
    out.reserve(norm.size());
    for (size_t i = 0; i < norm.size(); ++i) {
        const char ch = norm[i];
        const bool prevDigit = (i > 0 && norm[i - 1] >= '0' && norm[i - 1] <= '9');
        const bool nextDigit = (i + 1 < norm.size() && norm[i + 1] >= '0' && norm[i + 1] <= '9');
        if ((ch == ',' || ch == ' ') && prevDigit && nextDigit) {
            out.push_back('.');
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

std::vector<std::string> TextNormalizer::Tokenize(std::string_view normalizedUtf8) {
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < normalizedUtf8.size()) {
        while (i < normalizedUtf8.size() && normalizedUtf8[i] == ' ') ++i;
        const size_t start = i;
        while (i < normalizedUtf8.size() && normalizedUtf8[i] != ' ') ++i;
        if (i > start) {
            tokens.emplace_back(normalizedUtf8.substr(start, i - start));
        }
    }
    return tokens;
}

std::string TextNormalizer::RomanToArabic(std::string_view token) {
    if (token == "i") return "1";
    if (token == "ii") return "2";
    if (token == "iii") return "3";
    if (token == "iv") return "4";
    if (token == "v") return "5";
    if (token == "vi") return "6";
    if (token == "vii") return "7";
    if (token == "viii") return "8";
    if (token == "ix") return "9";
    if (token == "x") return "10";
    if (token == "xi") return "11";
    if (token == "xii") return "12";
    if (token == "xiii") return "13";
    if (token == "xiv") return "14";
    if (token == "xv") return "15";
    if (token == "xvi") return "16";
    if (token == "xvii") return "17";
    if (token == "xviii") return "18";
    if (token == "xix") return "19";
    if (token == "xx") return "20";
    return {};
}

}  // namespace mcodex
