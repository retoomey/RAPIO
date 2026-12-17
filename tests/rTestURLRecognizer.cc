#include "rBOOSTTest.h"

#include "rURLRecognizer.h"
#include "rConfigIODataType.h"
#include "rIODataType.h"
#include "rMultiDataType.h"
#include "rPTreeData.h"
#include "config.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace rapio;

namespace {

struct RuleRestoreGuard {
  std::vector<URLRule> saved;

  RuleRestoreGuard() : saved(URLRecognizer::getRules()) { }

  ~RuleRestoreGuard()
  {
    URLRecognizer::clearRules();
    for (const auto& rule : saved) {
      URLRecognizer::addRule(rule);
    }
  }
};

std::shared_ptr<PTreeData>
parseXml(const std::string& xml)
{
  std::vector<char> buf(xml.begin(), xml.end());
  buf.push_back('\0');
  return IODataType::readBuffer<PTreeData>(buf, "xml");
}

} // namespace

BOOST_AUTO_TEST_SUITE(_URLRecognizer_)

BOOST_AUTO_TEST_CASE(_URLRecognizer_MDM)
{
  const URLInfo plain = URLRecognizer::recognize("KAKQ20200815_165737_V06_MDM");
  BOOST_CHECK_EQUAL(plain.builder, "mdm");
  BOOST_CHECK_EQUAL(plain.compression, "");
  BOOST_CHECK_EQUAL(plain.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(plain.matchedRule, "MDM");
  BOOST_REQUIRE(plain.hasTime);
  BOOST_CHECK(plain.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo gz = URLRecognizer::recognize("/data/archive/KAKQ20200815_165737_V06_MDM.gz");
  BOOST_CHECK_EQUAL(gz.builder, "mdm");
  BOOST_CHECK_EQUAL(gz.compression, "gz");
  BOOST_CHECK_EQUAL(gz.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(gz.matchedRule, "MDM");
  BOOST_REQUIRE(gz.hasTime);
  BOOST_CHECK(gz.time == Time(2020, 8, 15, 16, 57, 37));
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_NEXRAD_V06)
{
  const URLInfo v06 = URLRecognizer::recognize("KAKQ20200815_165737_V06");
  BOOST_CHECK_EQUAL(v06.builder, "ar2v");
  BOOST_CHECK_EQUAL(v06.compression, "");
  BOOST_CHECK_EQUAL(v06.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(v06.matchedRule, "NEXRAD_V06");
  BOOST_REQUIRE(v06.hasTime);
  BOOST_CHECK(v06.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo bz2 = URLRecognizer::recognize("/nexrad/KAKQ20200815_165737_V06.bz2");
  BOOST_CHECK_EQUAL(bz2.builder, "ar2v");
  BOOST_CHECK_EQUAL(bz2.compression, "bz2");
  BOOST_CHECK_EQUAL(bz2.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(bz2.matchedRule, "NEXRAD_V06");
  BOOST_REQUIRE(bz2.hasTime);
  BOOST_CHECK(bz2.time == Time(2020, 8, 15, 16, 57, 37));
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_HMRG)
{
  const URLInfo info = URLRecognizer::recognize("/mrms/REFL.20220202.222000.gz");
  BOOST_CHECK_EQUAL(info.builder, "hmrg");
  BOOST_CHECK_EQUAL(info.compression, "gz");
  BOOST_CHECK_EQUAL(info.matchedRule, "HMRG");
  BOOST_REQUIRE(info.hasTime);
  BOOST_CHECK(info.time == Time(2022, 2, 2, 22, 20, 0));
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_NetCDF_And_Fallbacks)
{
  const URLInfo nc = URLRecognizer::recognize("20200815-165737.netcdf.gz");
  BOOST_CHECK_EQUAL(nc.builder, "netcdf");
  BOOST_CHECK_EQUAL(nc.compression, "gz");
  BOOST_REQUIRE(nc.hasTime);
  BOOST_CHECK(nc.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo ncMs = URLRecognizer::recognize("20200815-165737.250.netcdf.gz");
  BOOST_CHECK_EQUAL(ncMs.builder, "netcdf");
  BOOST_CHECK_EQUAL(ncMs.compression, "gz");
  BOOST_REQUIRE(ncMs.hasTime);
  BOOST_CHECK(ncMs.time == Time(2020, 8, 15, 16, 57, 37, 0.250));

  const URLInfo under = URLRecognizer::recognize("KTLX_20200815_165737.nc");
  BOOST_CHECK_EQUAL(under.builder, "netcdf");
  BOOST_CHECK_EQUAL(under.compression, "");
  BOOST_REQUIRE(under.hasTime);
  BOOST_CHECK(under.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo fuzzy14 = URLRecognizer::recognize("data_19990503232153.raw");
  BOOST_CHECK_EQUAL(fuzzy14.builder, "raw");
  BOOST_REQUIRE(fuzzy14.hasTime);
  BOOST_CHECK(fuzzy14.time == Time(1999, 5, 3, 23, 21, 53));

  const URLInfo fuzzy17 = URLRecognizer::recognize("data_19990503232153893.raw");
  BOOST_CHECK_EQUAL(fuzzy17.builder, "raw");
  BOOST_REQUIRE(fuzzy17.hasTime);
  BOOST_CHECK(fuzzy17.time == Time(1999, 5, 3, 23, 21, 53, 0.893));
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_RAP_Grib2)
{
  const URLInfo info = URLRecognizer::recognize("rap_130_20200815_1600_000.grb2");
  BOOST_CHECK_EQUAL(info.builder, "wgrib");
  BOOST_CHECK_EQUAL(info.compression, "");
  BOOST_CHECK_EQUAL(info.matchedRule, "RAP");
  BOOST_REQUIRE(info.hasTime);
  BOOST_CHECK(info.time == Time(2020, 8, 15, 16, 0, 0));
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_URLs_Query_Fragment_And_Schemes)
{
  const URLInfo mdmUrl = URLRecognizer::recognize(
    "https://host/archive/KAKQ20200815_165737_V06_MDM.gz?token=abc#frag");
  BOOST_CHECK_EQUAL(mdmUrl.builder, "mdm");
  BOOST_CHECK_EQUAL(mdmUrl.compression, "gz");
  BOOST_CHECK_EQUAL(mdmUrl.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(mdmUrl.matchedRule, "MDM");
  BOOST_REQUIRE(mdmUrl.hasTime);
  BOOST_CHECK(mdmUrl.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo mdmSig = URLRecognizer::recognize(
    "https://host/archive/KAKQ20200815_165737_V06_MDM.gz?sig=xyz");
  BOOST_CHECK_EQUAL(mdmSig.builder, "mdm");
  BOOST_CHECK_EQUAL(mdmSig.compression, "gz");
  BOOST_CHECK_EQUAL(mdmSig.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(mdmSig.matchedRule, "MDM");
  BOOST_REQUIRE(mdmSig.hasTime);
  BOOST_CHECK(mdmSig.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo mdmUncompressed = URLRecognizer::recognize(
    "https://host/archive/KAKQ20200815_165737_V06_MDM?sig=xyz");
  BOOST_CHECK_EQUAL(mdmUncompressed.builder, "mdm");
  BOOST_CHECK_EQUAL(mdmUncompressed.compression, "");
  BOOST_CHECK_EQUAL(mdmUncompressed.siteId, "KAKQ");
  BOOST_CHECK_EQUAL(mdmUncompressed.matchedRule, "MDM");
  BOOST_REQUIRE(mdmUncompressed.hasTime);
  BOOST_CHECK(mdmUncompressed.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo ncUrl = URLRecognizer::recognize(
    "https://host/data/20200815-165737.nc.gz?token=123#top");
  BOOST_CHECK_EQUAL(ncUrl.builder, "netcdf");
  BOOST_CHECK_EQUAL(ncUrl.compression, "gz");
  BOOST_REQUIRE(ncUrl.hasTime);
  BOOST_CHECK(ncUrl.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo httpGz = URLRecognizer::recognize("http://host/data/file.nc.gz?foo=bar");
  BOOST_CHECK_EQUAL(httpGz.builder, "netcdf");
  BOOST_CHECK_EQUAL(httpGz.compression, "gz");
  BOOST_CHECK(!httpGz.hasTime);

  const URLInfo httpPlain = URLRecognizer::recognize("http://host/data/file.nc?foo=bar");
  BOOST_CHECK_EQUAL(httpPlain.builder, "netcdf");
  BOOST_CHECK_EQUAL(httpPlain.compression, "");
  BOOST_CHECK(!httpPlain.hasTime);

  const URLInfo fragOnly = URLRecognizer::recognize("https://host/data/file.nc.gz#top");
  BOOST_CHECK_EQUAL(fragOnly.builder, "netcdf");
  BOOST_CHECK_EQUAL(fragOnly.compression, "gz");

  const URLInfo hostOnly = URLRecognizer::recognize("https://example.nc?foo=bar");
  BOOST_CHECK_EQUAL(hostOnly.builder, "");
  BOOST_CHECK_EQUAL(hostOnly.compression, "");
  BOOST_CHECK(!hostOnly.hasTime);

  BOOST_CHECK_EQUAL(
    URLRecognizer::recognizeBuilder("https://host/data/file.nc.gz?token=123#top"),
    "netcdf");
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_CaseInsensitive_Regex)
{
  const URLInfo mdmLower = URLRecognizer::recognize("kakq20200815_165737_v06_mdm.gz");
  BOOST_CHECK_EQUAL(mdmLower.builder, "mdm");
  BOOST_CHECK_EQUAL(mdmLower.compression, "gz");
  BOOST_CHECK_EQUAL(mdmLower.siteId, "kakq");
  BOOST_CHECK_EQUAL(mdmLower.matchedRule, "MDM");
  BOOST_REQUIRE(mdmLower.hasTime);
  BOOST_CHECK(mdmLower.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo v06Lower = URLRecognizer::recognize("kakq20200815_165737_v06.bz2");
  BOOST_CHECK_EQUAL(v06Lower.builder, "ar2v");
  BOOST_CHECK_EQUAL(v06Lower.compression, "bz2");
  BOOST_CHECK_EQUAL(v06Lower.siteId, "kakq");
  BOOST_CHECK_EQUAL(v06Lower.matchedRule, "NEXRAD_V06");
  BOOST_REQUIRE(v06Lower.hasTime);
  BOOST_CHECK(v06Lower.time == Time(2020, 8, 15, 16, 57, 37));

  const URLInfo hmrgLower = URLRecognizer::recognize("/mrms/refl.20220202.222000.gz");
  BOOST_CHECK_EQUAL(hmrgLower.builder, "hmrg");
  BOOST_CHECK_EQUAL(hmrgLower.compression, "gz");
  BOOST_CHECK_EQUAL(hmrgLower.matchedRule, "HMRG");
  BOOST_REQUIRE(hmrgLower.hasTime);
  BOOST_CHECK(hmrgLower.time == Time(2022, 2, 2, 22, 20, 0));
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_BareExtensions_And_Delegation)
{
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("nc"), "netcdf");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("netcdf"), "netcdf");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("gb2"), "wgrib");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("json"), "yaml");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("mdm"), "mdm");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("unknown_ext"), "");

  BOOST_CHECK_EQUAL(ConfigIODataType::getIODataTypeFromSuffix("nc"), "netcdf");
  BOOST_CHECK_EQUAL(ConfigIODataType::getIODataTypeFromSuffix("grb2"), "wgrib");
  BOOST_CHECK_EQUAL(ConfigIODataType::getIODataTypeFromSuffix("unknown_ext"), "");
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_iPathParse_Overrides)
{
  std::string file;
  std::string builder;

  IODataType::iPathParse("webexample/KAKQ20200815_165737_V06_MDM", file, builder);
  BOOST_CHECK_EQUAL(file, "webexample/KAKQ20200815_165737_V06_MDM");
  BOOST_CHECK_EQUAL(builder, "mdm");

  IODataType::iPathParse("ar2v:webexample/KAKQ20200815_165737_V06_MDM", file, builder);
  BOOST_CHECK_EQUAL(file, "webexample/KAKQ20200815_165737_V06_MDM");
  BOOST_CHECK_EQUAL(builder, "ar2v");

  IODataType::iPathParse("/dir/hmrg:test.gz", file, builder);
  BOOST_CHECK_EQUAL(file, "/dir/test.gz");
  BOOST_CHECK_EQUAL(builder, "hmrg");
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_Stats_And_RecognizeBuilder_NoInflation)
{
  RuleRestoreGuard guard;

  URLRecognizer::resetStats();
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("KAKQ20200815_165737_V06_MDM"), "mdm");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("KAKQ20200815_165737_V06_MDM.gz"), "mdm");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("nc"), "netcdf");
  for (const auto& rule : URLRecognizer::getRules()) {
    BOOST_CHECK_EQUAL(rule.matchCount, 0u);
  }

  (void)URLRecognizer::recognize("KAKQ20200815_165737_V06_MDM");
  (void)URLRecognizer::recognize("KAKQ20200815_165737_V06_MDM.gz");
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("KAKQ20200815_165737_V06_MDM"), "mdm");

  bool foundMdmCount = false;
  for (const auto& rule : URLRecognizer::getRules()) {
    if (rule.name == "MDM") {
      BOOST_CHECK_EQUAL(rule.matchCount, 2u);
      foundMdmCount = true;
    }
  }
  BOOST_CHECK(foundMdmCount);
  URLRecognizer::printStats();

  URLRecognizer::resetStats();
  for (const auto& rule : URLRecognizer::getRules()) {
    BOOST_CHECK_EQUAL(rule.matchCount, 0u);
  }
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_Config_Idempotent_And_LegacySuffixes)
{
  RuleRestoreGuard guard;

  // Calling readSettings() twice on <rules> must not duplicate rules
  const std::string rulesXml =
    "<settings><datatype><rules>"
    "<rule name=\"R1\" pattern=\"*.r1\" io=\"io1\"/>"
    "<rule name=\"R2\" pattern=\"*.r2\" io=\"io2\"/>"
    "</rules></datatype></settings>";
  auto rulesTree = parseXml(rulesXml);
  BOOST_REQUIRE(rulesTree != nullptr);
  BOOST_REQUIRE(ConfigIODataType::readSettings(rulesTree));
  const size_t firstCount = URLRecognizer::getRules().size();
  BOOST_CHECK_EQUAL(firstCount, 2u);
  BOOST_REQUIRE(ConfigIODataType::readSettings(rulesTree));
  BOOST_CHECK_EQUAL(URLRecognizer::getRules().size(), firstCount);

  // Calling readSettings() without <rules> or <suffixes> must preserve existing rules
  const std::string sparseXml =
    "<settings><datatype><sparse mode=\"guess\" threshold=\"0.75\"/></datatype></settings>";
  auto sparseTree = parseXml(sparseXml);
  BOOST_REQUIRE(sparseTree != nullptr);
  BOOST_REQUIRE(ConfigIODataType::readSettings(sparseTree));
  BOOST_CHECK_EQUAL(URLRecognizer::getRules().size(), firstCount);

  // Calling readSettings() twice on legacy <suffixes> must not duplicate rules
  const std::string legacyXml =
    "<settings><datatype><suffixes>"
    "<file suffix=\"customext\" io=\"customio\"/>"
    "</suffixes></datatype></settings>";
  auto legacyTree = parseXml(legacyXml);
  BOOST_REQUIRE(legacyTree != nullptr);
  BOOST_REQUIRE(ConfigIODataType::readSettings(legacyTree));
  BOOST_CHECK_EQUAL(URLRecognizer::getRules().size(), 1u);
  BOOST_REQUIRE(ConfigIODataType::readSettings(legacyTree));
  BOOST_CHECK_EQUAL(URLRecognizer::getRules().size(), 1u);
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("foo/bar.customext.gz"), "customio");
  BOOST_CHECK_EQUAL(ConfigIODataType::getIODataTypeFromSuffix("customext"), "customio");
}

BOOST_AUTO_TEST_CASE(_URLRecognizer_AutoRead_MDM_File)
{
  std::string mdmPath = std::string(SOURCE_PATH) + "/webexample/KAKQ20200815_165737_V06_MDM";
  if (!std::filesystem::exists(mdmPath)) {
    mdmPath = "webexample/KAKQ20200815_165737_V06_MDM";
  }
  BOOST_REQUIRE_MESSAGE(std::filesystem::exists(mdmPath),
    "MDM test file not found: " << mdmPath);

  auto dt = IODataType::read<MultiDataType>(mdmPath);
  BOOST_REQUIRE_MESSAGE(dt != nullptr,
    "IODataType::read<MultiDataType>(mdmPath) without explicit builder returned nullptr");
  BOOST_CHECK_EQUAL(dt->size(), 6u);
}

BOOST_AUTO_TEST_SUITE_END()
