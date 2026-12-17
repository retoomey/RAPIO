#pragma once

#include <rTime.h>

#include <cstddef>
#include <string>
#include <vector>

namespace rapio {
/** Result of path/URL-based recognition */
struct URLInfo {
  std::string builder;
  std::string compression;
  Time        time;
  bool        hasTime = false;
  std::string siteId;
  std::string matchedRule;
};

/** Data-driven rule for recognizing builder, site ID, and timestamp from a path or URL */
struct URLRule {
  std::string name;
  std::string pattern;
  std::string regex;
  std::string io;
  std::string timeFormat;
  std::string timeGroups;
  int         siteGroup  = -1;
  size_t      matchCount = 0;
};

/**
 * Unified, data-driven recognizer centralizing builder, compression,
 * timestamp, and site ID extraction across local file paths, URLs, and extensions.
 */
class URLRecognizer {
public:
  /** Register a recognition rule (evaluated in insertion order) */
  static void
  addRule(const URLRule& rule);

  /** Remove all registered rules */
  static void
  clearRules();

  /** Return a snapshot of all registered rules and their current match counts */
  static std::vector<URLRule>
  getRules();

  /** Reset matchCount on all registered rules to zero */
  static void
  resetStats();

  /** Log match statistics for registered rules */
  static void
  printStats();

  /** Recognize builder, compression, timestamp, and site ID from a path, URL, or extension */
  static URLInfo
  recognize(const std::string& input);

  /** Convenience wrapper returning only the recognized builder name (no timestamp extraction or stat tracking) */
  static std::string
  recognizeBuilder(const std::string& input);

private:
  static URLInfo
  recognizeImpl(const std::string& input, bool extractTime, bool trackStats);
};
} // namespace rapio
