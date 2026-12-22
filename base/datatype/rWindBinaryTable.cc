#include "rWindBinaryTable.h"
#include "rError.h"
#include "rBinaryIO.h"

#include <algorithm>

using namespace rapio;
using namespace std;

constexpr size_t WindBinaryTable::BLOCK_LEVEL;

WindBinaryTable::WindBinaryTable()
  : myVersionID(Version), myMissingMode(0), myValueSize(0), myMissingSize(0)
{
  myDataType = "WindBinaryTable";
  setReadFactory("raw");
}

WindBinaryTable::~WindBinaryTable(){ }

void
WindBinaryTable::getBlockLevels(std::vector<std::string>& levels) const
{
  BinaryTable::getBlockLevels(levels);
  levels.push_back("WIND");
}

bool
WindBinaryTable::writeBlock(FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }

  if (BinaryTable::writeBlock(fp)) {
    std::string radarName, typeName, units;
    getString("Radarname", radarName);
    getString("Typename", typeName);
    units = getUnits();

    long xBase = 0, yBase = 0;
    getLong("xBase", xBase);
    getLong("yBase", yBase);

    LLH center = getLocation();
    Time t     = getTime();

    myValueSize = std::min({
      myXs.size(), myYs.size(), myZs.size(),
      myM11.size(), myM22.size(), myM12.size(), myP1.size(), myP2.size()
    });
    myMissingSize = std::min({
      myXMissings.size(), myYMissings.size(), myZMissings.size(), myLMissings.size()
    });

    if ((myXs.size() != myValueSize) || (myYs.size() != myValueSize) || (myZs.size() != myValueSize) ||
      (myM11.size() != myValueSize) || (myM22.size() != myValueSize) || (myM12.size() != myValueSize) ||
      (myP1.size() != myValueSize) || (myP2.size() != myValueSize) ||
      (myXMissings.size() != myMissingSize) || (myYMissings.size() != myMissingSize) ||
      (myZMissings.size() != myMissingSize) || (myLMissings.size() != myMissingSize))
    {
      fLogSevere("WindBinaryTable: column vectors have mismatched lengths on write");
      return false;
    }

    bool ok = true;
    ok = ok && BinaryIO::write_type<size_t>(myVersionID, fp);
    ok = ok && BinaryIO::write_type<char>(myMissingMode, fp);

    // Write standard header info
    ok = ok && BinaryIO::write_string8(radarName, fp);
    ok = ok && BinaryIO::write_string8(typeName, fp);
    ok = ok && BinaryIO::write_string8(units, fp);
    ok = ok && BinaryIO::write_type<long>(xBase, fp);
    ok = ok && BinaryIO::write_type<long>(yBase, fp);

    ok = ok && BinaryIO::write_type<double>(center.getLatitudeDeg(), fp);
    ok = ok && BinaryIO::write_type<double>(center.getLongitudeDeg(), fp);
    ok = ok && BinaryIO::write_type<float>(center.getHeightKM(), fp); // Passed as KM matching LLH standard

    ok = ok && BinaryIO::write_type<time_t>(t.getSecondsSinceEpoch(), fp);
    ok = ok && BinaryIO::write_type<double>(t.getFractional(), fp);

    ok = ok && BinaryIO::write_type<size_t>(myValueSize, fp);
    ok = ok && BinaryIO::write_type<size_t>(myMissingSize, fp);

    // Write the coordinates (ZLIB compressed)
    ok = ok && BinaryIO::write_vector("X", myXs, fp);
    ok = ok && BinaryIO::write_vector("Y", myYs, fp);
    ok = ok && BinaryIO::write_vector("Z", myZs, fp);

    // Write the 5 Matrix/Vector components
    ok = ok && BinaryIO::write_vector("M11", myM11, fp);
    ok = ok && BinaryIO::write_vector("M22", myM22, fp);
    ok = ok && BinaryIO::write_vector("M12", myM12, fp);
    ok = ok && BinaryIO::write_vector("P1", myP1, fp);
    ok = ok && BinaryIO::write_vector("P2", myP2, fp);

    // Write Missing RLE
    ok = ok && BinaryIO::write_vector("Xm", myXMissings, fp);
    ok = ok && BinaryIO::write_vector("Ym", myYMissings, fp);
    ok = ok && BinaryIO::write_vector("Zm", myZMissings, fp);
    ok = ok && BinaryIO::write_vector("Lm", myLMissings, fp);

    if (!ok) {
      fLogSevere("WindBinaryTable: I/O error writing block");
    }
    return ok;
  }
  return false;
} // WindBinaryTable::writeBlock

bool
WindBinaryTable::readBlock(const std::string& path, FILE * fp)
{
  auto resetData = [this]() {
      myXs.clear();
      myYs.clear();
      myZs.clear();
      myM11.clear();
      myM22.clear();
      myM12.clear();
      myP1.clear();
      myP2.clear();
      myXMissings.clear();
      myYMissings.clear();
      myZMissings.clear();
      myLMissings.clear();
      myValueSize   = 0;
      myMissingSize = 0;
    };

  resetData();
  myVersionID = 0;

  if (BinaryTable::readBlock(path, fp) && matchBlockLevel(WindBinaryTable::BLOCK_LEVEL)) {
    if (!BinaryIO::read_type<size_t>(myVersionID, fp)) {
      fLogSevere("WindBinaryTable: truncated header reading version in {}", path);
      return false;
    }
    if (myVersionID != Version) {
      fLogSevere("Error reading raw file. Version is unknown {}", myVersionID);
      return false;
    }

    std::string radarName, typeName, units;
    long xBase = 0, yBase = 0;
    if (!BinaryIO::read_type<char>(myMissingMode, fp) ||
      !BinaryIO::read_string8(radarName, fp) ||
      !BinaryIO::read_string8(typeName, fp) ||
      !BinaryIO::read_string8(units, fp) ||
      !BinaryIO::read_type<long>(xBase, fp) ||
      !BinaryIO::read_type<long>(yBase, fp))
    {
      fLogSevere("WindBinaryTable: truncated metadata header in {}", path);
      return false;
    }
    setString("Radarname", radarName);
    setString("Typename", typeName);
    setUnits(units);
    setLong("xBase", xBase);
    setLong("yBase", yBase);

    double lat = 0.0, lon = 0.0;
    float ht = 0.0f;
    if (!BinaryIO::read_type<double>(lat, fp) ||
      !BinaryIO::read_type<double>(lon, fp) ||
      !BinaryIO::read_type<float>(ht, fp))
    {
      fLogSevere("WindBinaryTable: truncated location header in {}", path);
      return false;
    }
    setLocation(LLH(lat, lon, ht)); // Center.getHeightKM() was saved directly as float

    time_t t = 0;
    double f = 0.0;
    if (!BinaryIO::read_type<time_t>(t, fp) ||
      !BinaryIO::read_type<double>(f, fp))
    {
      fLogSevere("WindBinaryTable: truncated timestamp header in {}", path);
      return false;
    }
    setTime(Time(t, f));

    size_t expectedValueSize   = 0;
    size_t expectedMissingSize = 0;
    if (!BinaryIO::read_type<size_t>(expectedValueSize, fp) ||
      !BinaryIO::read_type<size_t>(expectedMissingSize, fp))
    {
      fLogSevere("WindBinaryTable: truncated size header in {}", path);
      return false;
    }

    // Read vectors directly without pre-resizing from untrusted header counts;
    // BinaryIO::read_vector validates sizes, bounds, and remaining file bytes.
    if (!BinaryIO::read_vector(myXs, fp) ||
      !BinaryIO::read_vector(myYs, fp) ||
      !BinaryIO::read_vector(myZs, fp) ||
      !BinaryIO::read_vector(myM11, fp) ||
      !BinaryIO::read_vector(myM22, fp) ||
      !BinaryIO::read_vector(myM12, fp) ||
      !BinaryIO::read_vector(myP1, fp) ||
      !BinaryIO::read_vector(myP2, fp) ||
      !BinaryIO::read_vector(myXMissings, fp) ||
      !BinaryIO::read_vector(myYMissings, fp) ||
      !BinaryIO::read_vector(myZMissings, fp) ||
      !BinaryIO::read_vector(myLMissings, fp))
    {
      fLogSevere("WindBinaryTable: failed reading data vectors in {}", path);
      resetData();
      return false;
    }

    if ((myXs.size() != expectedValueSize) ||
      (myYs.size() != expectedValueSize) ||
      (myZs.size() != expectedValueSize) ||
      (myM11.size() != expectedValueSize) ||
      (myM22.size() != expectedValueSize) ||
      (myM12.size() != expectedValueSize) ||
      (myP1.size() != expectedValueSize) ||
      (myP2.size() != expectedValueSize) ||
      (myXMissings.size() != expectedMissingSize) ||
      (myYMissings.size() != expectedMissingSize) ||
      (myZMissings.size() != expectedMissingSize) ||
      (myLMissings.size() != expectedMissingSize))
    {
      fLogSevere("WindBinaryTable: vector length mismatch against header (expected values={}, missings={}) in {}",
        expectedValueSize, expectedMissingSize, path);
      resetData();
      return false;
    }

    myValueSize   = expectedValueSize;
    myMissingSize = expectedMissingSize;
    return true;
  }
  return false;
} // WindBinaryTable::readBlock

// ------------------------------------------------------------------------
// Introspection Implementation
// ------------------------------------------------------------------------

std::vector<BinaryTable::TableInfo>
WindBinaryTable::getTableInfo()
{
  std::vector<TableInfo> info;

  // Table 1: Valid Data
  TableInfo dataTable;

  dataTable.name        = "Data";
  dataTable.size        = myXs.size();
  dataTable.columnNames = { "X", "Y", "Z", "M11", "M22", "M12", "P1", "P2" };
  dataTable.columnTypes = { "short", "short", "char", "float", "float", "float", "float", "float" };
  dataTable.columnUnits = { "index", "index", "index", "dimless", "dimless", "dimless", "m/s", "m/s" };
  info.push_back(dataTable);

  // Table 2: Missing Data (RLE)
  TableInfo missingTable;

  missingTable.name        = "MissingData";
  missingTable.size        = myXMissings.size();
  missingTable.columnNames = { "Xm", "Ym", "Zm", "Lm" };
  missingTable.columnTypes = { "short", "short", "char", "short" };
  missingTable.columnUnits = { "index", "index", "index", "run_length" };
  info.push_back(missingTable);

  return info;
}

std::vector<float>
WindBinaryTable::getFloatVector(const std::string& name)
{
  if (name == "M11") { return myM11; }
  if (name == "M22") { return myM22; }
  if (name == "M12") { return myM12; }
  if (name == "P1") { return myP1; }
  if (name == "P2") { return myP2; }
  return std::vector<float>();
}

std::vector<short>
WindBinaryTable::getShortVector(const std::string& name)
{
  if (name == "X") { return myXs; }
  if (name == "Y") { return myYs; }
  if (name == "Xm") { return myXMissings; }
  if (name == "Ym") { return myYMissings; }
  if (name == "Lm") { return myLMissings; }
  return std::vector<short>();
}

std::vector<char>
WindBinaryTable::getCharVector(const std::string& name)
{
  if (name == "Z") { return myZs; }
  if (name == "Zm") { return myZMissings; }
  return std::vector<char>();
}
