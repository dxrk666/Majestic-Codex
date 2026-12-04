#include "core/LawDatabase.h"

#include "resource_ids.h"

#include <Windows.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>

namespace mcodex {

namespace {

AggMode ParseAggMode(const std::string& s, AggMode fallback) {
    if (s == "max") return AggMode::Max;
    if (s == "sum") return AggMode::Sum;
    if (s == "sum_capped") return AggMode::SumCapped;
    return fallback;
}

}  // namespace

const CodeInfo* LawDatabase::FindCode(const std::string& codeId) const {
    for (const auto& c : codes) {
        if (c.id == codeId) return &c;
    }
    return nullptr;
}

const Article* LawDatabase::FindArticle(const std::string& articleId) const {
    for (const auto& a : articles) {
        if (a.id == articleId) return &a;
    }
    return nullptr;
}

bool ParseLawDatabaseFromMemory(const char* data, size_t size, LawDatabase& outDb, std::string* outError) {
    if (data == nullptr || size == 0) {
        if (outError) *outError = "Пустой буфер JSON-базы.";
        return false;
    }

    try {
        const nlohmann::json root = nlohmann::json::parse(data, data + size);
        LawDatabase db;
        db.schemaVersion = root.value("schema_version", 0);
        if (db.schemaVersion != 1) {
            if (outError) *outError = "Неподдерживаемая версия схемы JSON.";
            return false;
        }

        if (!root.contains("server") || !root["server"].is_object()) {
            if (outError) *outError = "Отсутствует блок server.";
            return false;
        }

        const auto& js = root["server"];
        db.server.id = js.value("id", "");
        db.server.name = js.value("name", "");
        db.server.updatedAt = js.value("updated_at", "");

        if (js.contains("calc_rules") && js["calc_rules"].is_object()) {
            const auto& jc = js["calc_rules"];
            CalcRules& r = db.server.calcRules;
            r.starsMode = ParseAggMode(jc.value("stars_mode", "max"), AggMode::Max);
            r.termMode = ParseAggMode(jc.value("term_mode", "max"), AggMode::Max);
            r.fineMode = ParseAggMode(jc.value("fine_mode", "sum"), AggMode::Sum);
            r.maxStars = jc.value("max_stars", 5);
            r.maxTermMinutes = jc.value("max_term_minutes", 50);
            r.yearToMinutes = jc.value("year_to_minutes", 10);
            r.monthToMinutes = jc.value("month_to_minutes", 1);
            r.criminalRecordMinStars = jc.value("criminal_record_min_stars", 4);
            r.bailPerStar = jc.value("bail_per_star", 30000);

            if (jc.contains("bail_by_stars") && jc["bail_by_stars"].is_object()) {
                for (auto it = jc["bail_by_stars"].begin(); it != jc["bail_by_stars"].end(); ++it) {
                    try {
                        const int starKey = std::stoi(it.key());
                        if (it.value().is_null()) {
                            r.bailByStars[starKey] = std::nullopt;
                        } else if (it.value().is_number_integer()) {
                            r.bailByStars[starKey] = it.value().get<int>();
                        }
                    } catch (...) {
                    }
                }
            }
        }

        if (root.contains("timers") && root["timers"].is_array()) {
            for (const auto& jt : root["timers"]) {
                TimerPreset tp;
                tp.id = jt.value("id", "");
                tp.label = jt.value("label", "");
                tp.durationSec = jt.value("duration_sec", 180);
                tp.group = jt.value("group", "primary");
                if (!tp.label.empty() && tp.durationSec > 0) {
                    db.timers.push_back(std::move(tp));
                }
            }
        }

        if (root.contains("codes") && root["codes"].is_array()) {
            for (const auto& jc : root["codes"]) {
                CodeInfo ci;
                ci.id = jc.value("id", "");
                ci.shortName = jc.value("short_name", ci.id);
                ci.name = jc.value("name", ci.shortName);
                ci.hasJurisdiction = jc.value("has_jurisdiction", false);
                ci.hasPunishments = jc.value("has_punishments", true);
                ci.sourceUrl = jc.value("source_url", "");
                ci.updatedAt = jc.value("updated_at", "");
                if (!ci.id.empty()) {
                    db.codes.push_back(std::move(ci));
                }
            }
        }

        if (root.contains("articles") && root["articles"].is_array()) {
            db.articles.reserve(root["articles"].size());
            for (const auto& ja : root["articles"]) {
                Article art;
                art.id = ja.value("id", "");
                art.code = ja.value("code", "");
                art.number = ja.value("number", "");
                art.chapter = ja.value("chapter", "");
                art.title = ja.value("title", "");

                if (ja.contains("keywords") && ja["keywords"].is_array()) {
                    for (const auto& jk : ja["keywords"]) {
                        if (jk.is_string()) art.keywords.push_back(jk.get<std::string>());
                    }
                }

                if (ja.contains("parts") && ja["parts"].is_array()) {
                    for (const auto& jp : ja["parts"]) {
                        ArticlePart part;
                        part.part = jp.value("part", "");
                        part.jurisdiction = jp.value("jurisdiction", "");
                        part.text = jp.value("text", "");

                        if (jp.contains("punishment") && jp["punishment"].is_object()) {
                            const auto& jpun = jp["punishment"];
                            Punishment& p = part.punishment;
                            p.stars = jpun.value("stars", 0);
                            p.prisonYears = jpun.value("prison_years", 0);
                            p.prisonMonths = jpun.value("prison_months", 0);
                            p.fineMin = jpun.value("fine_min", 0);
                            p.fineMax = jpun.value("fine_max", 0);
                            p.fineIsAlternative = jpun.value("fine_is_alternative", false);
                            if (jpun.contains("bail") && jpun["bail"].is_number_integer()) {
                                p.bail = jpun["bail"].get<int>();
                            }
                            p.bailAllowed = jpun.value("bail_allowed", true);
                            p.criminalRecord = jpun.value("criminal_record", false);
                            p.raw = jpun.value("raw", "");
                        }

                        if (jp.contains("notes") && jp["notes"].is_array()) {
                            for (const auto& jn : jp["notes"]) {
                                if (jn.is_string()) part.notes.push_back(jn.get<std::string>());
                            }
                        }
                        if (jp.contains("exceptions") && jp["exceptions"].is_array()) {
                            for (const auto& je : jp["exceptions"]) {
                                if (je.is_string()) part.exceptions.push_back(je.get<std::string>());
                            }
                        }

                        art.parts.push_back(std::move(part));
                    }
                }

                if (!art.id.empty() && !art.parts.empty()) {
                    db.articles.push_back(std::move(art));
                }
            }
        }

        if (root.contains("cheatsheets") && root["cheatsheets"].is_array()) {
            for (const auto& jcs : root["cheatsheets"]) {
                Cheatsheet cs;
                cs.id = jcs.value("id", "");
                cs.title = jcs.value("title", "");
                cs.copyable = jcs.value("copyable", false);
                cs.content = jcs.value("content", "");
                if (!cs.title.empty()) {
                    db.cheatsheets.push_back(std::move(cs));
                }
            }
        }

        if (!db.IsValid()) {
            if (outError) *outError = "База не содержит статей или идентификатора сервера.";
            return false;
        }

        outDb = std::move(db);
        return true;
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

bool LoadLawDatabaseFromFile(const std::filesystem::path& filePath, LawDatabase& outDb, std::string* outError) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) {
        if (outError) *outError = "Не удалось открыть файл базы.";
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string bytes = oss.str();
    return ParseLawDatabaseFromMemory(bytes.data(), bytes.size(), outDb, outError);
}

bool LoadEmbeddedFallbackDatabase(LawDatabase& outDb, std::string* outError) {
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(mod, MAKEINTRESOURCEW(IDR_FALLBACK_DB_JSON), RT_RCDATA);
    if (res == nullptr) {
        if (outError) *outError = "Встроенный ресурс базы не найден.";
        return false;
    }
    HGLOBAL loaded = LoadResource(mod, res);
    if (loaded == nullptr) {
        if (outError) *outError = "Не удалось загрузить ресурс базы.";
        return false;
    }
    const char* raw = static_cast<const char*>(LockResource(loaded));
    const DWORD sz = SizeofResource(mod, res);
    return ParseLawDatabaseFromMemory(raw, static_cast<size_t>(sz), outDb, outError);
}

}  // namespace mcodex
