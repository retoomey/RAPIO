#include "rBOOSTTest.h"
#include "rWgribDataTypeImp.h"

#include <string>
#include <vector>

using namespace rapio;

BOOST_AUTO_TEST_SUITE(rTestWgribSuite)

BOOST_AUTO_TEST_CASE(TestGribCatalogProcessLineValidation)
{
  GribCatalogCache cache(URL("dummy.grib2"));
  GribCatalogCache::Field f;
  size_t offset = 0;
  int atMessage = 0;

  // Invalid message/field numbers and negative offsets must be rejected.
  // (0.2 triggers myMessages[SIZE_MAX] in unpatched GribCatalogCache::readCatalog.)
  BOOST_CHECK(!cache.processLine("0.2:0:d=2025010100:TMP:surface:", f, offset, atMessage));
  BOOST_CHECK(!cache.processLine("-1.1:0:d=2025010100:TMP:surface:", f, offset, atMessage));
  BOOST_CHECK(!cache.processLine("1.0:0:d=2025010100:TMP:surface:", f, offset, atMessage));
  BOOST_CHECK(!cache.processLine("1.1:-5:d=2025010100:TMP:surface:", f, offset, atMessage));

  // Valid lines must still parse cleanly.
  BOOST_REQUIRE(cache.processLine("1.1:100:d=2025010100:TMP:surface:anl", f, offset, atMessage));
  BOOST_CHECK_EQUAL(atMessage, 1);
  BOOST_CHECK_EQUAL(f.number, 1u);
  BOOST_CHECK_EQUAL(offset, 100u);
  BOOST_CHECK_EQUAL(f.product, "TMP");
  BOOST_CHECK_EQUAL(f.level, "surface");
  BOOST_CHECK_EQUAL(f.type, "anl");

  BOOST_REQUIRE(cache.processLine("2:2048:d=2025010100:RH:2 m:anl", f, offset, atMessage));
  BOOST_CHECK_EQUAL(atMessage, 2);
  BOOST_CHECK_EQUAL(f.number, 1u);
  BOOST_CHECK_EQUAL(offset, 2048u);
  BOOST_CHECK_EQUAL(f.product, "RH");
  BOOST_CHECK_EQUAL(f.level, "2 m");
  BOOST_CHECK_EQUAL(f.type, "anl");
}

BOOST_AUTO_TEST_CASE(TestGribCatalogParseLines)
{
  // Malformed leading line "0.2:..." (triggers myMessages[SIZE_MAX] in unpatched code)
  {
    GribCatalogCache cache(URL("dummy.grib2"));
    BOOST_CHECK(!cache.parseCatalogLines({ "0.2:0:d=2025010100:TMP:surface:" }, 1));
    BOOST_CHECK_EQUAL(cache.getFieldCount(1), 0u);
  }

  // Missing field 1 ("1.2:...")
  {
    GribCatalogCache cache(URL("dummy.grib2"));
    BOOST_CHECK(!cache.parseCatalogLines({ "1.2:0:d=2025010100:TMP:surface:" }, 1));
    BOOST_CHECK_EQUAL(cache.getFieldCount(1), 0u);
  }

  // Negative message number
  {
    GribCatalogCache cache(URL("dummy.grib2"));
    BOOST_CHECK(!cache.parseCatalogLines({ "-1.1:0:d=2025010100:TMP:surface:" }, 1));
  }

  // Non-contiguous message number gap (1 -> 5)
  {
    GribCatalogCache cache(URL("dummy.grib2"));
    BOOST_CHECK(!cache.parseCatalogLines({
      "1.1:0:d=2025010100:TMP:surface:anl",
      "5.1:100:d=2025010100:RH:2 m:anl"
    }, 2));
  }

  // Valid catalog with grouped submessages and single-field message
  {
    GribCatalogCache cache(URL("dummy.grib2"));
    BOOST_REQUIRE(cache.parseCatalogLines({
      "1.1:0:d=2025010100:UGRD:10 m:anl",
      "1.2:0:d=2025010100:VGRD:10 m:anl",
      "2:512:d=2025010100:TMP:2 m:anl"
    }, 3));
    BOOST_CHECK_EQUAL(cache.getFieldCount(0), 0u);
    BOOST_CHECK_EQUAL(cache.getFieldCount(1), 2u);
    BOOST_CHECK_EQUAL(cache.getFieldCount(2), 1u);
    BOOST_CHECK_EQUAL(cache.getFieldCount(3), 0u);

    std::string key;
    size_t msg = 0, fld = 0;
    BOOST_CHECK_EQUAL(cache.match("VGRD", "10 m", "", key, msg, fld), 1u);
    BOOST_CHECK_EQUAL(key, "1.2");
    BOOST_CHECK_EQUAL(msg, 1u);
    BOOST_CHECK_EQUAL(fld, 2u);
  }
}

BOOST_AUTO_TEST_SUITE_END()
