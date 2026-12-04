#include "core/Calculator.h"

#include <algorithm>
#include <sstream>

namespace mcodex {

namespace {

int AggregateValue(int current, int incoming, AggMode mode, int cap) {
    switch (mode) {
        case AggMode::Max:
            return std::max(current, incoming);
        case AggMode::Sum:
            return current + incoming;
        case AggMode::SumCapped:
            return std::min(cap, current + incoming);
    }
    return std::max(current, incoming);
}

std::string FormatArticlesList(const std::vector<CalculatorItem>& items) {
    if (items.empty()) return {};

    // Group items by codeShortName preserving first-seen code order:
    // e.g. [UK 17.1, UK 12.8 ч.2, AK 2.2] -> "17.1, 12.8 ч.2 УК, 2.2 АК"
    struct CodeGroup {
        std::string codeShort;
        std::vector<std::string> refs;
    };
    std::vector<CodeGroup> groups;

    for (const auto& item : items) {
        std::string ref = item.articleNumber;
        if (!item.partLabel.empty()) {
            ref += " " + item.partLabel;
        }
        auto it = std::find_if(groups.begin(), groups.end(), [&](const CodeGroup& g) {
            return g.codeShort == item.codeShortName;
        });
        if (it == groups.end()) {
            groups.push_back(CodeGroup{item.codeShortName, {std::move(ref)}});
        } else {
            it->refs.push_back(std::move(ref));
        }
    }

    std::string out;
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        if (gi > 0) out += ", ";
        for (size_t ri = 0; ri < groups[gi].refs.size(); ++ri) {
            if (ri > 0) out += ", ";
            out += groups[gi].refs[ri];
        }
        if (!groups[gi].codeShort.empty()) {
            out += " " + groups[gi].codeShort;
        }
    }
    return out;
}

}  // namespace

std::string DetentionCalculator::FormatMoneyUsd(int amount) {
    const bool neg = amount < 0;
    const std::string digits = std::to_string(neg ? -amount : amount);
    std::string grouped;
    grouped.reserve(digits.size() + digits.size() / 3 + 2);
    const size_t n = digits.size();
    for (size_t i = 0; i < n; ++i) {
        if (i > 0 && ((n - i) % 3 == 0)) {
            grouped.push_back(',');
        }
        grouped.push_back(digits[i]);
    }
    return (neg ? "-$" : "$") + grouped;
}

int DetentionCalculator::AddItem(const LawDatabase& db, const Article& article, size_t partIndex) {
    if (partIndex >= article.parts.size()) {
        return -1;
    }

    const ArticlePart& part = article.parts[partIndex];
    std::string codeShort = article.code;
    if (const CodeInfo* ci = db.FindCode(article.code); ci != nullptr) {
        codeShort = ci->shortName;
    }

    CalculatorItem item;
    item.entryId = nextEntryId_++;
    item.articleId = article.id;
    item.codeId = article.code;
    item.codeShortName = std::move(codeShort);
    item.articleNumber = article.number;
    item.partLabel = part.part;
    item.title = article.title;
    item.punishment = part.punishment;
    item.useAlternativeFine = false;  // Default to prison term per SPEC.md

    items_.push_back(std::move(item));
    return items_.back().entryId;
}

bool DetentionCalculator::RemoveItem(int entryId) {
    const auto oldSize = items_.size();
    items_.erase(
        std::remove_if(items_.begin(), items_.end(), [&](const CalculatorItem& it) {
            return it.entryId == entryId;
        }),
        items_.end());
    return items_.size() != oldSize;
}

bool DetentionCalculator::SetUseAlternativeFine(int entryId, bool useFine) {
    for (auto& it : items_) {
        if (it.entryId == entryId && it.punishment.fineIsAlternative) {
            it.useAlternativeFine = useFine;
            return true;
        }
    }
    return false;
}

void DetentionCalculator::Clear() {
    items_.clear();
}

CalculatorSummary DetentionCalculator::Compute(const CalcRules& rules) const {
    CalculatorSummary s;
    if (items_.empty()) {
        return s;
    }

    s.isEmpty = false;
    bool anyPrison = false;
    bool anyExplicitCriminalRecord = false;
    bool anyBailDenied = false;
    bool hasExplicitBail = false;
    int maxExplicitBail = 0;

    for (const auto& item : items_) {
        const Punishment& p = item.punishment;
        const bool applyPrison = p.HasPrison() && !(p.fineIsAlternative && item.useAlternativeFine);
        const bool applyFine = p.HasFine() && (!p.fineIsAlternative || item.useAlternativeFine);

        if (applyPrison) {
            anyPrison = true;
            s.totalStars = AggregateValue(s.totalStars, p.stars, rules.starsMode, rules.maxStars);

            int itemMin = p.prisonYears * rules.yearToMinutes + p.prisonMonths * rules.monthToMinutes;
            if (itemMin == 0 && p.stars > 0) {
                itemMin = p.stars * rules.yearToMinutes;
            }
            s.totalMinutes = AggregateValue(s.totalMinutes, itemMin, rules.termMode, rules.maxTermMinutes);

            if (p.criminalRecord) {
                anyExplicitCriminalRecord = true;
            }
            if (!p.bailAllowed) {
                anyBailDenied = true;
            } else if (p.bail.has_value()) {
                hasExplicitBail = true;
                maxExplicitBail = std::max(maxExplicitBail, *p.bail);
            }
        }

        if (applyFine) {
            s.fineMin = AggregateValue(s.fineMin, p.fineMin, rules.fineMode, INT_MAX);
            s.fineMax = AggregateValue(s.fineMax, p.fineMax, rules.fineMode, INT_MAX);
        }
    }

    s.hasPrisonTerm = anyPrison;

    // Display RP years/months derived from totalMinutes
    if (s.totalMinutes > 0) {
        if (rules.yearToMinutes > 0 && s.totalMinutes >= rules.yearToMinutes) {
            s.displayYears = s.totalMinutes / rules.yearToMinutes;
            const int remMin = s.totalMinutes % rules.yearToMinutes;
            s.displayMonths = (rules.monthToMinutes > 0) ? (remMin / rules.monthToMinutes) : 0;
        } else if (rules.monthToMinutes > 0) {
            s.displayMonths = s.totalMinutes / rules.monthToMinutes;
        }
    }

    // Criminal record rule (UK 2.10: >= 4 stars OR explicit article flag)
    if (anyPrison) {
        s.criminalRecord = anyExplicitCriminalRecord || (s.totalStars >= rules.criminalRecordMinStars);

        // Bail rule (UK 5.5 Los Angeles bail_by_stars + per-article overrides)
        s.hasBail = true;
        if (anyBailDenied) {
            s.bailAllowed = false;
            s.bailAmount = 0;
        } else if (hasExplicitBail) {
            s.bailAllowed = true;
            s.bailAmount = maxExplicitBail;
        } else if (s.totalStars > 0) {
            const auto it = rules.bailByStars.find(s.totalStars);
            if (it != rules.bailByStars.end()) {
                if (!it->second.has_value()) {
                    s.bailAllowed = false;
                    s.bailAmount = 0;
                } else {
                    s.bailAllowed = true;
                    s.bailAmount = *it->second;
                }
            } else {
                s.bailAllowed = true;
                s.bailAmount = s.totalStars * rules.bailPerStar;
            }
        } else {
            // Administrative arrest (0 stars, months only): no criminal bail table applies
            s.hasBail = false;
        }
    }

    // Build formatted strings for both copy buttons
    s.articlesText = FormatArticlesList(items_);

    std::ostringstream oss;
    oss << s.articlesText;
    if (s.totalStars > 0) {
        oss << " | " << s.totalStars << "\xE2\x98\x85";  // ★
    }
    if (s.totalMinutes > 0) {
        oss << " | " << s.totalMinutes << " мин";
    }
    if (s.fineMax > 0) {
        oss << " | Штраф: ";
        if (s.fineMin > 0 && s.fineMin != s.fineMax) {
            oss << FormatMoneyUsd(s.fineMin) << "–" << FormatMoneyUsd(s.fineMax);
        } else if (s.fineMin == 0) {
            oss << "до " << FormatMoneyUsd(s.fineMax);
        } else {
            oss << FormatMoneyUsd(s.fineMax);
        }
    }
    if (anyPrison) {
        oss << " | Судимость: " << (s.criminalRecord ? "Да" : "Нет");
        if (s.hasBail) {
            oss << " | Залог: ";
            if (!s.bailAllowed) {
                oss << "Запрещён";
            } else {
                oss << FormatMoneyUsd(s.bailAmount);
            }
        }
    }
    s.fullSummaryText = oss.str();

    return s;
}

}  // namespace mcodex
