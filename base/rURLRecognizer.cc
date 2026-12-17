#include "rURLRecognizer.h"

#include "rDataFilter.h"
#include "rError.h"
#include "rFactory.h"
#include "rStrings.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <regex>
#include <sstream>

using namespace rapio;

namespace {
struct CompiledRule {
  URLRule          rule;
  std::regex       compiledRegex;
  bool             hasCompiledRegex = false;
  std::vector<int> parsedTimeGroups;
};

std::mutex&
recognizerMutex()
{
  static std::mutex m;

  return m;
}

std::vector<CompiledRule>&
recognizerRules()
{
  static std::vector<CompiledRule> rules;

  return rules;
}

std::string
ruleLabel(const URLRule& rule)
{
  if (!rule.name.empty()) {
    return rule.name;
  }
  if (!rule.pattern.empty()) {
    return rule.pattern;
  }
  return rule.regex;
}

bool
tryFuzzyDigitTime(const std::string& input, Time& outTime)
{
  std::string digits;

  digits.reserve(input.size());
  for (char c : input) {
    if (std::isdigit(static_cast<unsigned char>(c))) {
      digits.push_back(c);
    }
  }

  if (digits.size() == 17) {
    return outTime.putString(digits, "%Y%m%d%H%M%S%/ms");
  }
  if (digits.size() == 14) {
    return outTime.putString(digits, "%Y%m%d%H%M%S");
  }
  return false;
}

bool
tryFallbackTime(const std::string& stripped, Time& outTime)
{
  if (stripped.empty()) {
    return false;
  }

  static const std::regex dashRe(R"((\d{8})-(\d{6})(?:\.(\d{3}))?)");
  static const std::regex underRe(R"((\d{8})_(\d{6})(?:\.(\d{3}))?)");

  std::smatch m;

  if (std::regex_search(stripped, m, dashRe)) {
    if (m[3].matched) {
      if (outTime.putString(m[1].str() + m[2].str() + m[3].str(), "%Y%m%d%H%M%S%/ms")) {
        return true;
      }
    } else if (outTime.putString(m[1].str() + m[2].str(), "%Y%m%d%H%M%S")) {
      return true;
    }
  }

  if (std::regex_search(stripped, m, underRe)) {
    if (m[3].matched) {
      if (outTime.putString(m[1].str() + m[2].str() + m[3].str(), "%Y%m%d%H%M%S%/ms")) {
        return true;
      }
    } else if (outTime.putString(m[1].str() + m[2].str(), "%Y%m%d%H%M%S")) {
      return true;
    }
  }

  if (tryFuzzyDigitTime(stripped, outTime)) {
    return true;
  }

  const size_t dotPos = stripped.find_last_of('.');

  if ((dotPos != std::string::npos) && (dotPos > 0)) {
    if (tryFuzzyDigitTime(stripped.substr(0, dotPos), outTime)) {
      return true;
    }
  }

  return false;
} // tryFallbackTime
} // namespace

void
URLRecognizer::addRule(const URLRule& rule)
{
  if (rule.io.empty() || (rule.pattern.empty() && rule.regex.empty())) {
    return;
  }

  CompiledRule entry;

  entry.rule = rule;
  Strings::toLower(entry.rule.io);
  entry.rule.matchCount = 0;

  if (!entry.rule.regex.empty()) {
    try {
      entry.compiledRegex    = std::regex(entry.rule.regex, std::regex::ECMAScript | std::regex::icase);
      entry.hasCompiledRegex = true;
    } catch (const std::regex_error& e) {
      fLogSevere("Invalid regex '{}' in URLRule '{}': {}",
        entry.rule.regex, ruleLabel(entry.rule), e.what());
      return;
    }
  }

  if (!entry.rule.timeGroups.empty()) {
    std::vector<std::string> tokens;
    Strings::splitWithoutEnds(entry.rule.timeGroups, ',', &tokens);
    for (auto& tok : tokens) {
      Strings::trim(tok);
      if (tok.empty()) {
        continue;
      }
      try {
        size_t pos    = 0;
        const int idx = std::stoi(tok, &pos);
        if ((pos == tok.size()) && (idx >= 0)) {
          entry.parsedTimeGroups.push_back(idx);
        }
      } catch (const std::exception&) {
        fLogSevere("Invalid timeGroups token '{}' in URLRule '{}'",
          tok, ruleLabel(entry.rule));
      }
    }
  }

  std::lock_guard<std::mutex> lock(recognizerMutex());

  recognizerRules().push_back(std::move(entry));
} // URLRecognizer::addRule

void
URLRecognizer::clearRules()
{
  std::lock_guard<std::mutex> lock(recognizerMutex());

  recognizerRules().clear();
}

std::vector<URLRule>
URLRecognizer::getRules()
{
  std::lock_guard<std::mutex> lock(recognizerMutex());
  std::vector<URLRule> result;
  const auto& rules = recognizerRules();

  result.reserve(rules.size());
  for (const auto& entry : rules) {
    result.push_back(entry.rule);
  }
  return result;
}

void
URLRecognizer::resetStats()
{
  std::lock_guard<std::mutex> lock(recognizerMutex());

  for (auto& entry : recognizerRules()) {
    entry.rule.matchCount = 0;
  }
}

void
URLRecognizer::printStats()
{
  std::lock_guard<std::mutex> lock(recognizerMutex());
  size_t totalMatches = 0;

  for (const auto& entry : recognizerRules()) {
    if (entry.rule.matchCount > 0) {
      fLogInfo("URLRule '{}' ({}) matched {} items",
        ruleLabel(entry.rule), entry.rule.io, entry.rule.matchCount);
      totalMatches += entry.rule.matchCount;
    }
  }
  if (totalMatches == 0) {
    fLogInfo("URLRecognizer matched 0 items");
  }
}

URLInfo
URLRecognizer::recognizeImpl(const std::string& input, bool extractTime, bool trackStats)
{
  URLInfo info;

  if (input.empty()) {
    return info;
  }

  std::string clean  = input;
  const size_t qfPos = clean.find_first_of("?#");

  if (qfPos != std::string::npos) {
    clean.erase(qfPos);
  }

  const size_t schemePos = clean.find("://");
  const bool isUrl       = (schemePos != std::string::npos);

  if (isUrl) {
    const size_t pathStart = clean.find('/', schemePos + 3);
    if (pathStart == std::string::npos) {
      return info;
    }
    clean = clean.substr(pathStart);
  }

  const size_t slashPos      = clean.find_last_of("/\\");
  const std::string basename = (slashPos == std::string::npos) ? clean : clean.substr(slashPos + 1);

  if (basename.empty()) {
    return info;
  }

  // Strip known compression extension (e.g. .gz, .bz2, .z, .xz, .lzma, .sz)
  std::string stripped = basename;
  const size_t dotPos  = basename.find_last_of('.');

  if ((dotPos != std::string::npos) && (dotPos > 0)) {
    const std::string extLower = Strings::makeLower(basename.substr(dotPos + 1));
    if (!extLower.empty() && Factory<DataFilter>::exists(extLower)) {
      info.compression = extLower;
      stripped         = basename.substr(0, dotPos);
    }
  }

  auto tryMatchRules = [&](const std::string& candidate) -> bool {
      std::lock_guard<std::mutex> lock(recognizerMutex());

      for (auto& entry : recognizerRules()) {
        if (!entry.rule.pattern.empty() && !Strings::matches(entry.rule.pattern, candidate)) {
          continue;
        }

        std::smatch match;
        if (entry.hasCompiledRegex) {
          const bool regexOk = extractTime ?
            std::regex_search(candidate, match, entry.compiledRegex) :
            std::regex_search(candidate, entry.compiledRegex);
          if (!regexOk) {
            continue;
          }
        }

        if (trackStats) {
          entry.rule.matchCount++;
        }
        info.builder     = entry.rule.io;
        info.matchedRule = ruleLabel(entry.rule);

        if (extractTime && entry.hasCompiledRegex) {
          if ((entry.rule.siteGroup >= 0) &&
            (static_cast<size_t>(entry.rule.siteGroup) < match.size()))
          {
            info.siteId = match[static_cast<size_t>(entry.rule.siteGroup)].str();
          }

          if (!entry.rule.timeFormat.empty()) {
            std::string timeStr;
            if (!entry.parsedTimeGroups.empty()) {
              for (int idx : entry.parsedTimeGroups) {
                if ((idx >= 0) && (static_cast<size_t>(idx) < match.size())) {
                  timeStr += match[static_cast<size_t>(idx)].str();
                }
              }
            } else {
              timeStr = (match.size() > 1) ? match[1].str() : match[0].str();
            }

            if (!timeStr.empty()) {
              Time parsed;
              if (parsed.putString(timeStr, entry.rule.timeFormat)) {
                info.time    = parsed;
                info.hasTime = true;
              }
            }
          }
        }

        return true;
      }
      return false;
    };

  bool matched = tryMatchRules(stripped);

  if (!matched && !isUrl && (input.find_first_of("/\\.?#") == std::string::npos)) {
    tryMatchRules("." + stripped);
  }

  if (extractTime && !info.hasTime) {
    Time fallbackTime;
    if (tryFallbackTime(stripped, fallbackTime)) {
      info.time    = fallbackTime;
      info.hasTime = true;
    }
  }

  return info;
} // URLRecognizer::recognizeImpl

URLInfo
URLRecognizer::recognize(const std::string& input)
{
  return recognizeImpl(input, true, true);
}

std::string
URLRecognizer::recognizeBuilder(const std::string& input)
{
  return recognizeImpl(input, false, false).builder;
}
