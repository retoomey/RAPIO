#include "rMergerBinaryTable.h"

#include "rError.h"
#include "rBinaryIO.h"
#include "rStrings.h"

#include <iomanip>

using namespace rapio;
using namespace std;

constexpr size_t WObsBinaryTable::BLOCK_LEVEL;
constexpr size_t RObsBinaryTable::BLOCK_LEVEL;

// Weighted  ----------------------------------------
//
void
WObsBinaryTable::getBlockLevels(std::vector<std::string>& levels) const
{
  // Level stack
  BinaryTable::getBlockLevels(levels);
  levels.push_back("W");
}

bool
WObsBinaryTable::readBlock(const std::string& path, FILE * fp)
{
  auto resetWObs = [this]() {
      markedLines.clear();
      x.clear();
      y.clear();
      z.clear();
      newvalue.clear();
      scaled_dist.clear();
      elevWeightScaled.clear();
      typeName.clear();
      markedLinesCacheFile.clear();
      lat        = 0.0f;
      lon        = 0.0f;
      ht         = 0.0f;
      data_time  = 0;
      valid_time = 0;
    };

  resetWObs();

  // Blocks have to be ordered by magic string
  // If superclass was able to read its block, then...
  if (BinaryTable::readBlock(path, fp) &&
    matchBlockLevel(WObsBinaryTable::BLOCK_LEVEL))
  {
    // ----------------------------------------------------------
    // Read our data block if available (match with write below)
    std::string unit;
    if (!BinaryIO::read_string8(typeName, fp) ||
      !BinaryIO::read_string8(unit, fp) ||
      !BinaryIO::read_type<float>(lat, fp) ||
      !BinaryIO::read_type<float>(lon, fp) ||
      !BinaryIO::read_type<float>(ht, fp) ||
      !BinaryIO::read_type<time_t>(data_time, fp) ||
      !BinaryIO::read_type<time_t>(valid_time, fp) ||
      !BinaryIO::read_string8(markedLinesCacheFile, fp))
    {
      fLogSevere("WObsBinaryTable: truncated metadata header in {}", path);
      resetWObs();
      return false;
    }

    myTypeName = typeName;
    setUnits(unit);
    myLocation = LLH(lat, lon, ht / 1000.0f);
    setTime(Time(data_time, 0.0));

    fLogInfo("RAW INFO: {}/{},{},{},{},{},{}", typeName, unit, lat, lon, ht, data_time, valid_time);

    // Handle the marked lines reading in...
    if (markedLinesCacheFile.empty()) {
      if (!BinaryIO::read_vector(markedLines, fp)) {
        fLogSevere("WObsBinaryTable: failed reading markedLines vector in {}", path);
        resetWObs();
        return false;
      }
    } else {
      fLogSevere("RAWERROR: RAW File wants us to read a cached file, not supported.");
    }

    // Read the six default arrays that always read
    if (!BinaryIO::read_vector(x, fp) ||
      !BinaryIO::read_vector(y, fp) ||
      !BinaryIO::read_vector(z, fp) ||
      !BinaryIO::read_vector(newvalue, fp) ||
      !BinaryIO::read_vector(scaled_dist, fp) ||
      !BinaryIO::read_vector(elevWeightScaled, fp))
    {
      fLogSevere("WObsBinaryTable: failed reading observation vectors in {}", path);
      resetWObs();
      return false;
    }

    const size_t nObs = x.size();
    if ((y.size() != nObs) || (z.size() != nObs) ||
      (newvalue.size() != nObs) || (scaled_dist.size() != nObs) ||
      (elevWeightScaled.size() != nObs))
    {
      fLogSevere("WObsBinaryTable: observation column length mismatch in {}", path);
      resetWObs();
      return false;
    }

    // ----------------------------------------------------------
    return true;
  } else {
    fLogSevere("WObsBinaryTable Missing our data block in .raw file");
  }
  return false;
} // WObsBinaryTable::readBlock

bool
WObsBinaryTable::writeBlock(FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }

  const size_t nObs = x.size();

  if ((y.size() != nObs) || (z.size() != nObs) ||
    (newvalue.size() != nObs) || (scaled_dist.size() != nObs) ||
    (elevWeightScaled.size() != nObs))
  {
    fLogSevere("WObsBinaryTable: observation column length mismatch on write");
    return false;
  }

  if (BinaryTable::writeBlock(fp)) {
    // ----------------------------------------------------------
    // Write our data block if available (match with read above)
    std::string unit = getUnits();

    bool ok = true;
    ok = ok && BinaryIO::write_string8(typeName, fp);
    ok = ok && BinaryIO::write_string8(unit, fp);
    ok = ok && BinaryIO::write_type<float>(lat, fp);
    ok = ok && BinaryIO::write_type<float>(lon, fp);
    ok = ok && BinaryIO::write_type<float>(ht, fp);
    ok = ok && BinaryIO::write_type<time_t>(data_time, fp);
    ok = ok && BinaryIO::write_type<time_t>(valid_time, fp);
    ok = ok && BinaryIO::write_string8(markedLinesCacheFile, fp);

    if (ok && markedLinesCacheFile.empty()) {
      ok = BinaryIO::write_vector("Marked", markedLines, fp);
    }

    // Write the six default arrays that always write
    ok = ok && BinaryIO::write_vector("X", x, fp);
    ok = ok && BinaryIO::write_vector("Y", y, fp);
    ok = ok && BinaryIO::write_vector("Z", z, fp);
    ok = ok && BinaryIO::write_vector("V", newvalue, fp);
    ok = ok && BinaryIO::write_vector("Scaled", scaled_dist, fp);
    ok = ok && BinaryIO::write_vector("ElevScaled", elevWeightScaled, fp);

    if (!ok) {
      fLogSevere("WObsBinaryTable: I/O error writing block");
    }
    // ----------------------------------------------------------
    return ok;
  }
  return false;
} // WObsBinaryTable::writeBlock

// ------------------------------------------------------------------------
// WObsBinaryTable Introspection Implementation
// ------------------------------------------------------------------------

std::vector<BinaryTable::TableInfo>
WObsBinaryTable::getTableInfo()
{
  std::vector<TableInfo> info;

  TableInfo dataTable;

  dataTable.name        = "Data";
  dataTable.size        = x.size();
  dataTable.columnNames = { "X", "Y", "Z", "V", "ScaledDist", "ElevScaled" };
  dataTable.columnTypes = { "ushort", "ushort", "ushort", "float", "ushort", "char" };
  dataTable.columnUnits = { "index", "index", "index", "value", "w1", "w2" };
  info.push_back(dataTable);

  return info;
}

std::vector<float>
WObsBinaryTable::getFloatVector(const std::string& name)
{
  if (name == "V") { return newvalue; }
  return std::vector<float>();
}

std::vector<unsigned short>
WObsBinaryTable::getUShortVector(const std::string& name)
{
  if (name == "X") { return x; }
  if (name == "Y") { return y; }
  // Z is historically stored as unsigned short in this specific table
  if (name == "Z") { return z; }
  if (name == "ScaledDist") { return scaled_dist; }
  return std::vector<unsigned short>();
}

std::vector<char>
WObsBinaryTable::getCharVector(const std::string& name)
{
  if (name == "ElevScaled") { return elevWeightScaled; }
  return std::vector<char>();
}

void
RObsBinaryTable::getBlockLevels(std::vector<std::string>& levels) const
{
  // Level stack
  WObsBinaryTable::getBlockLevels(levels);
  levels.push_back("R");
}

bool
RObsBinaryTable::readBlock(const std::string& path, FILE * fp)
{
  auto resetRObs = [this]() {
      radarName.clear();
      vcp  = 0;
      elev = 0.0f;
      azimuth.clear();
      aztime.clear();
    };

  resetRObs();

  // Blocks have to be ordered by magic string
  // If superclass was able to read its block, then...
  if (WObsBinaryTable::readBlock(path, fp) &&
    matchBlockLevel(RObsBinaryTable::BLOCK_LEVEL))
  {
    // ----------------------------------------------------------
    // Read our data block if available (match with write below)
    if (!BinaryIO::read_string8(radarName, fp) ||
      !BinaryIO::read_type<int>(vcp, fp) ||
      !BinaryIO::read_type<float>(elev, fp) ||
      !BinaryIO::read_vector(azimuth, fp) ||
      !BinaryIO::read_vector<mrmstime>(aztime, fp))
    {
      fLogSevere("RObsBinaryTable: truncated or corrupt RObs block in {}", path);
      resetRObs();
      return false;
    }

    if ((azimuth.size() != x.size()) || (aztime.size() != x.size())) {
      fLogSevere("RObsBinaryTable: azimuth/aztime vector length mismatch against observations in {}", path);
      resetRObs();
      return false;
    }

    // ----------------------------------------------------------
    return true;
  } else {
    fLogSevere("RObsBinaryTable: Missing our data in .raw file");
  }
  return false;
} // RObsBinaryTable::readBlock

bool
RObsBinaryTable::writeBlock(FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }

  if ((azimuth.size() != x.size()) || (aztime.size() != x.size())) {
    fLogSevere("RObsBinaryTable: azimuth/aztime vector length mismatch on write");
    return false;
  }

  // Blocks have to be ordered by magic string
  if (WObsBinaryTable::writeBlock(fp)) {
    // ----------------------------------------------------------
    // Write our data block if available (match with read above)
    bool ok = true;
    ok = ok && BinaryIO::write_string8(radarName, fp);
    ok = ok && BinaryIO::write_type<int>(vcp, fp);
    ok = ok && BinaryIO::write_type<float>(elev, fp);
    ok = ok && BinaryIO::write_vector("Azimuth", azimuth, fp);
    ok = ok && BinaryIO::write_vector("Aztime", aztime, fp);

    if (!ok) {
      fLogSevere("RObsBinaryTable: I/O error writing RObs block");
    }
    // ----------------------------------------------------------
    return ok;
  }
  return false;
}

// ------------------------------------------------------------------------
// RObsBinaryTable Introspection Implementation
// ------------------------------------------------------------------------

std::vector<BinaryTable::TableInfo>
RObsBinaryTable::getTableInfo()
{
  // Grab the parent table definition
  std::vector<TableInfo> info = WObsBinaryTable::getTableInfo();

  if (info.size() > 0) {
    // Append the extra columns that RObs tracking adds
    info[0].columnNames.push_back("Azimuth");
    info[0].columnTypes.push_back("ushort");
    info[0].columnUnits.push_back("degrees");

    info[0].columnNames.push_back("Epoch");
    info[0].columnTypes.push_back("float");
    info[0].columnUnits.push_back("seconds");
  }

  return info;
}

std::vector<float>
RObsBinaryTable::getFloatVector(const std::string& name)
{
  // For standard visualization, convert the struct to a standard float vector
  if (name == "Epoch") {
    std::vector<float> times(aztime.size());
    for (size_t i = 0; i < aztime.size(); ++i) {
      times[i] = static_cast<float>(static_cast<double>(aztime[i].epoch_sec) + aztime[i].frac_sec);
    }
    return times;
  }
  return WObsBinaryTable::getFloatVector(name);
}

std::vector<unsigned short>
RObsBinaryTable::getUShortVector(const std::string& name)
{
  if (name == "Azimuth") { return azimuth; }
  return WObsBinaryTable::getUShortVector(name);
}
