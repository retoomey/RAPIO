#include "rBOOSTTest.h"
#include "rIndexHistory.h"
#include "rConfigColorMap.h"
#include "rColor.h"
#include "rColorMap.h"
#include "rOS.h"
#include "rStrings.h"
#include "rURL.h"

#include <fstream>
#include <vector>

using namespace rapio;

namespace {

Record
makeRec(const Time& t, const std::string& prod, const std::string& sub)
{
  std::vector<std::string> params = { "netcdf", "/tmp/dummy.nc" };
  return Record(params, "netcdf", t, prod, sub);
}

} // namespace

BOOST_AUTO_TEST_SUITE(INDEX_HISTORY_TESTS)

BOOST_AUTO_TEST_CASE(TEST_SUBTYPE_ORDER_DEDUP_AND_AGEOFF)
{
  IndexHistory hist("KTLX");

  Time t0(2025, 5, 4, 0, 0, 0, 0.0);
  Time t1(2025, 5, 4, 0, 5, 0, 0.0);
  Time t2(2025, 5, 4, 0, 10, 0, 0.0);

  // Add out-of-order subtypes & times
  hist.addRecord(makeRec(t1, "Reflectivity", "10.00"));
  hist.addRecord(makeRec(t0, "Reflectivity", "00.50"));
  hist.addRecord(makeRec(t0, "Reflectivity", "02.40"));
  hist.addRecord(makeRec(t1, "Reflectivity", "01.45"));
  // Duplicate timestamp/product/subtype should replace, not duplicate
  hist.addRecord(makeRec(t0, "Reflectivity", "00.50"));
  hist.addRecord(makeRec(t2, "Reflectivity", "00.50"));

  BOOST_CHECK_EQUAL(hist.getTotalRecords(), 5u);
  auto subs = hist.getSubtypes("Reflectivity");
  BOOST_REQUIRE_EQUAL(subs.size(), 4u);
  BOOST_CHECK_EQUAL(subs[0], "00.50");
  BOOST_CHECK_EQUAL(subs[1], "01.45");
  BOOST_CHECK_EQUAL(subs[2], "02.40");
  BOOST_CHECK_EQUAL(subs[3], "10.00");

  // Age off records older than t1 (00:05:00)
  hist.ageOff(t1);
  BOOST_CHECK_EQUAL(hist.getTotalRecords(), 3u);
  subs = hist.getSubtypes("Reflectivity");
  BOOST_REQUIRE_EQUAL(subs.size(), 3u);
  BOOST_CHECK_EQUAL(subs[0], "00.50");
  BOOST_CHECK_EQUAL(subs[1], "01.45");
  BOOST_CHECK_EQUAL(subs[2], "10.00");

  // Regression: adding records with a finite maxHistory window where ageOff removes 0
  // records must still advance getRevision() and update getStatusText()/getTotalRecords().
  hist.setMaxHistory(TimeDuration::Minutes(30));
  const uint64_t revBefore = hist.getRevision();
  Time t3(2025, 5, 4, 0, 15, 0, 0.0);
  hist.addRecord(makeRec(t3, "Reflectivity", "00.50"));
  BOOST_CHECK_EQUAL(hist.getTotalRecords(), 4u);
  BOOST_CHECK(hist.getRevision() > revBefore);

  // Records strictly older than (myLatestTime - myMaxHistory) are rejected immediately
  const uint64_t revBeforeOld = hist.getRevision();
  Time tTooOld(2025, 5, 3, 23, 0, 0, 0.0);
  hist.addRecord(makeRec(tTooOld, "Reflectivity", "00.50"));
  BOOST_CHECK_EQUAL(hist.getTotalRecords(), 4u);
  BOOST_CHECK_EQUAL(hist.getRevision(), revBeforeOld);
}

BOOST_AUTO_TEST_CASE(TEST_NAV_AND_VOLUMES)
{
  IndexHistory hist("KTLX");

  // Build two full 3-tilt volumes: V1 at 00:00..00:02, V2 at 00:05..00:07
  Time v1_05(2025, 5, 4, 0, 0, 0, 0.0);
  Time v1_15(2025, 5, 4, 0, 1, 0, 0.0);
  Time v1_25(2025, 5, 4, 0, 2, 0, 0.0);

  Time v2_05(2025, 5, 4, 0, 5, 0, 0.0);
  Time v2_15(2025, 5, 4, 0, 6, 0, 0.0);
  Time v2_25(2025, 5, 4, 0, 7, 0, 0.0);

  hist.addRecord(makeRec(v1_05, "Reflectivity", "00.50"));
  hist.addRecord(makeRec(v1_15, "Reflectivity", "01.50"));
  hist.addRecord(makeRec(v1_25, "Reflectivity", "02.50"));
  hist.addRecord(makeRec(v2_05, "Reflectivity", "00.50"));
  hist.addRecord(makeRec(v2_15, "Reflectivity", "01.50"));
  // Partial V2 up to 01.50 first -> virtual volume should combine V2(00.50, 01.50) + V1(02.50)
  Record refPartial = makeRec(v2_15, "Reflectivity", "01.50");
  std::vector<Record> vvol;
  Time cutoff;
  BOOST_REQUIRE(hist.fetchVirtualVolume(refPartial, vvol, &cutoff));
  BOOST_REQUIRE_EQUAL(vvol.size(), 3u);
  BOOST_CHECK_EQUAL(vvol[0].getSubType(), "00.50");
  BOOST_CHECK(vvol[0].getTime() == v2_05);
  BOOST_CHECK_EQUAL(vvol[1].getSubType(), "01.50");
  BOOST_CHECK(vvol[1].getTime() == v2_15);
  BOOST_CHECK_EQUAL(vvol[2].getSubType(), "02.50");
  BOOST_CHECK(vvol[2].getTime() == v1_25);

  // Now complete V2
  hist.addRecord(makeRec(v2_25, "Reflectivity", "02.50"));

  std::vector<Record> tvol;
  BOOST_REQUIRE(hist.fetchTraditionalVolume(makeRec(v1_15, "Reflectivity", "01.50"), tvol));
  BOOST_REQUIRE_EQUAL(tvol.size(), 3u);
  BOOST_CHECK(tvol[0].getTime() == v1_05);
  BOOST_CHECK(tvol[1].getTime() == v1_15);
  BOOST_CHECK(tvol[2].getTime() == v1_25);

  // Navigation stepping
  Record out;
  BOOST_CHECK(hist.getNextRecord(makeRec(v1_05, "Reflectivity", "00.50"), NavDirection::NextTime, out));
  BOOST_CHECK(out.getTime() == v2_05);
  BOOST_CHECK(hist.getNextRecord(out, NavDirection::PrevTime, out));
  BOOST_CHECK(out.getTime() == v1_05);
  BOOST_CHECK(hist.getNextRecord(out, NavDirection::NextSubType, out));
  BOOST_CHECK_EQUAL(out.getSubType(), "01.50");
  BOOST_CHECK(hist.getNextRecord(out, NavDirection::LatestTime, out));
  BOOST_CHECK(out.getTime() == v2_15);
}

BOOST_AUTO_TEST_CASE(TEST_STRINGS_MATCHES_AND_COLOR_FROM_STRING)
{
  BOOST_CHECK(Strings::matches("*Reflectivity*", "MergedReflectivityQC"));
  BOOST_CHECK(Strings::matches("?elocity", "Velocity"));
  BOOST_CHECK(Strings::matches("*.netcdf*", "19990503.NETCDF.gz"));
  BOOST_CHECK(!Strings::matches("Velocity*", "Reflectivity"));

  Color c;
  BOOST_CHECK(Color::fromString("darkorange", c));
  BOOST_CHECK_EQUAL(c.r, 255);
  BOOST_CHECK_EQUAL(c.g, 140);
  BOOST_CHECK_EQUAL(c.b, 0);

  BOOST_CHECK(Color::fromString("#1A2B3C", c));
  BOOST_CHECK_EQUAL(c.r, 0x1A);
  BOOST_CHECK_EQUAL(c.g, 0x2B);
  BOOST_CHECK_EQUAL(c.b, 0x3C);
}

BOOST_AUTO_TEST_CASE(TEST_W2_COLORMAP_UNIT_AND_BINS)
{
  std::string tempW2File = OS::getCurrentDirectory() + "/test_w2_unit.xml";
  std::ofstream out(tempW2File);
  out << "<colorMap canInterpolateBetweenValues=\"false\">\n";
  out << "  <colorBin upperBound=\"10.0\">\n";
  out << "    <color r=\"0\" g=\"128\" b=\"255\" a=\"255\"/>\n";
  out << "  </colorBin>\n";
  out << "  <unit name=\"dBZ\"/>\n";
  out << "</colorMap>\n";
  out.close();

  auto cm = ConfigColorMap::readW2ColorMap(URL(tempW2File));
  BOOST_REQUIRE(cm != nullptr);
  BOOST_CHECK_EQUAL(cm->getUnit(), "dBZ");
  BOOST_CHECK(!cm->canInterpolateBetweenValues());
  BOOST_REQUIRE_EQUAL(cm->getBins().size(), 1u);
  BOOST_CHECK(!cm->getBins()[0].myLabel.empty());

  OS::deleteFile(tempW2File);
}

BOOST_AUTO_TEST_CASE(TEST_MAY3KTLX_XML_INDEX_IF_PRESENT)
{
  const std::string sampleXml = "/home/dyolf/DATA/MAY3KTLX/code_index.xml";
  if (!OS::isRegularFile(sampleXml)) {
    return;
  }

  IndexHistory hist("KTLX");
  BOOST_REQUIRE(hist.connect(sampleXml, TimeDuration(), true, true));
  BOOST_CHECK(hist.isConnected());
  BOOST_CHECK(hist.getTotalRecords() > 0);

  auto prods = hist.getProductNames();
  BOOST_CHECK(!prods.empty());

  Record initRec;
  BOOST_REQUIRE(hist.findInitialRecord("Reflectivity", "00.50", initRec));
  BOOST_CHECK_EQUAL(initRec.getDataType(), "Reflectivity");
  BOOST_CHECK_EQUAL(initRec.getSubType(), "00.50");

  std::vector<Record> vol;
  BOOST_REQUIRE(hist.fetchVirtualVolume(initRec, vol));
  BOOST_CHECK(vol.size() > 1);
}

BOOST_AUTO_TEST_SUITE_END()
