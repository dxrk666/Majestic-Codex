#pragma once

#include "core/LawDatabase.h"

#include <string>
#include <vector>

namespace mcodex {

struct CalculatorItem {
    int entryId = 0;
    std::string articleId;
    std::string codeId;
    std::string codeShortName;
    std::string articleNumber;
    std::string partLabel;
    std::string title;
    Punishment punishment;
    // Active only when punishment.fineIsAlternative == true (false = Prison term, true = Alternative fine)
    bool useAlternativeFine = false;
};

struct CalculatorSummary {
    bool isEmpty = true;
    bool hasPrisonTerm = false;
    int totalStars = 0;
    int totalMinutes = 0;
    int displayYears = 0;
    int displayMonths = 0;

    int fineMin = 0;
    int fineMax = 0;

    bool criminalRecord = false;
    bool hasBail = false;
    bool bailAllowed = true;
    int bailAmount = 0;

    std::string articlesText;     // "17.1, 12.8 ч.2 УК"
    std::string fullSummaryText;  // "17.1, 12.8 ч.2 УК | 5★ | 50 мин | Судимость: Да | Залог: Запрещён"
};

class DetentionCalculator {
public:
    int AddItem(const LawDatabase& db, const Article& article, size_t partIndex);
    bool RemoveItem(int entryId);
    bool SetUseAlternativeFine(int entryId, bool useFine);
    void Clear();

    const std::vector<CalculatorItem>& Items() const { return items_; }
    bool Empty() const { return items_.empty(); }

    CalculatorSummary Compute(const CalcRules& rules) const;

    static std::string FormatMoneyUsd(int amount);

private:
    std::vector<CalculatorItem> items_;
    int nextEntryId_ = 1;
};

}  // namespace mcodex
