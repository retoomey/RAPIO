#include "rDataType.h"

#include "rError.h"
#include "rTimeDuration.h"
#include "rTime.h"
#include "rUnit.h"
#include "rLLH.h"
#include "rStrings.h"
#include "rColorMap.h"
#include "rDataProjection.h"
#include "rRecord.h"
#include "rOS.h"

using namespace rapio;

// Example: dirName/Reflectivity/00.50/TIMESTRING plus writer suffix such as .netcdf
std::string DataType::DATATYPE_PREFIX = "{source}/{datatype}{/subtype}/{time}";

// Example: dirName/TIMESTRING_Reflectivity_00.50 plus writer suffix (the subdirs flat flag from WDSS2)
std::string DataType::DATATYPE_PREFIX_FLAT = "{time}_{source}_{datatype}{_subtype}";

DataType::DataType() : myTime(Time::CurrentTime()), myReadFactory(
    "default"), myTypeName("not set")
{ }

void
DataType::deep_copy(std::shared_ptr<DataType> nsp) const
{
  AttributeDataType::deep_copy(nsp);

  // Push in our fields
  auto & n = *nsp;

  n.myTime        = myTime;
  n.myLocation    = myLocation;
  n.myReadFactory = myReadFactory;
  n.myDataType    = myDataType;
  n.myID             = myID;
  n.myTypeName       = myTypeName;
  n.myDataProjection = nullptr; // Force regeneration?
}

URL
DataType::generateFileName(
  std::string_view rootFolder,
  std::string_view basepatternin)
{
  const std::string_view basepattern =
    basepatternin.empty() ? std::string_view(DataType::DATATYPE_PREFIX) : basepatternin;
  const rapio::Time rsTime   = getTime();
  const std::string dataType = getTypeName();
  const std::string subType  = getSubType();

  // Get absolute path in input, make sure it's in directory format
  // This might break for non-existent paths need to check
  URL forFull = URL(std::string(rootFolder) + "/up");

  std::string dirbase = forFull.getDirName();

  // Allow a source in the datatype attributes to prevent data overwrite
  // stomping from multiple sources
  std::string sourcename = "";

  getString("Sourcename", sourcename);
  if (sourcename.empty()) {
    getString("radarName-value", sourcename); // Some have this
  }

  // Example: dirName/Reflectivity/00.50/TIMESTRING.netcdf

  // Should be able to keep constant
  const std::vector<std::string> tokens =
  { "{datatype}", "{/subtype}", "{_subtype}", "{subtype}", "{time}", "{source}", "{/source}" };
  const std::string sub1       = subType.empty() ? ("") : ('/' + subType);
  const std::string sub2       = subType.empty() ? ("") : ('_' + subType);
  const std::string time       = rsTime.getString(Message::RECORD_TIMESTAMP);
  const std::string source2    = sourcename.empty() ? ("") : ('/' + sourcename);
  std::vector<std::string> tos =
  { dataType, sub1, sub2, subType, time, sourcename, source2 };
  std::string p = Strings::replaceGroup(basepattern, tokens, tos);

  // dirbase is always at front of course
  std::string finalPath = OS::validatePathCharacters(dirbase + "/" + p);
  URL path = URL(finalPath);

  return path;
} // DataType::generateFileName

void
DataType::generateRecord(
  const URL           & pathin,
  std::string_view    factory,
  std::vector<Record> & records
)
{
  std::string dirpath   = pathin.getDirName();
  std::string filepath  = pathin.toString();
  std::string sfilepath = pathin.getBaseName();

  const rapio::Time rsTime      = getTime();
  const std::string time_string = rsTime.getString(Message::RECORD_TIMESTAMP);
  const std::string dataType    = getTypeName();
  const std::string subType     = getSubType();

  // Create record params
  std::vector<std::string> params;

  // Always add the builder/factory
  params.emplace_back(factory);

  // MRMS breaks it up with '/' but I don't think we actually need to do that
  // I think I'll modify MRMS to handle our records as one line if needed,
  // this simplifies the design and records for future non-file destinations.
  // FIXME: We need absolute path here, or the indexlocation thing.
  params.push_back(filepath);

  Record rec(params, factory, rsTime, dataType, subType);

  std::string source;

  if (getString("Sourcename", source)) {
    rec.setSourceName(source);
  } else if (getString("radarName-value", source)) {
    rec.setSourceName(source);
  }

  records.push_back(rec);
} // DataType::generateRecord

std::string
DataType::formatString(float spec, size_t tot, size_t prec)
{
  // Handle the near-zero negative case (prevents "-0.00" edge cases)
  float val = (std::fabs(spec) < 0.0001) ? std::fabs(spec) : spec;

  if (prec > 0) {
    // Single pass: dynamically applies 'tot' to width and 'prec' to precision
    return fmt::format("{:0{}.{}f}", val, tot, prec);
  } else {
    // Default fixed-point formatting
    return fmt::format("{:f}", val);
  }
}

std::string
DataType::getSubType() const
{
  std::string subtype;

  getString("SubType-value", subtype);

  if (!subtype.empty()) {
    if (subtype != "NoPRI") { // Special case
      return subtype;
    }
  }

  return (getGeneratedSubtype());
}

void
DataType::setSubType(std::string_view s)
{
  if ((s.empty()) || (s == "file")) { // From file index
    setDataAttributeValue("SubType", getGeneratedSubtype());
  } else {
    setDataAttributeValue("SubType", s);
  }
}

bool
DataType::initFromGlobalAttributes()
{
  // These are optional at the DataType level
  // since DataGrid might be general, etc. But we can
  // use them generically if we see them.
  getString(Constants::TypeName, myTypeName);

  // This is set by object creation, so override now to handle
  // variations.  For example, making a DataGrid object set the DataType
  // to DataGrid, but attributes might have Stage2Ingest or a custom one
  getString(Constants::sDataType, myDataType);

  // -------------------------------------------------------
  // Location
  float latDegs  = 0;
  float lonDegs  = 0;
  float htMeters = 0;

  bool success = true;

  success &= getFloat(Constants::Latitude, latDegs);
  success &= getFloat(Constants::Longitude, lonDegs);
  success &= getFloat(Constants::Height, htMeters);
  if (success) {
    myLocation = LLH(latDegs, lonDegs, htMeters / 1000.0);
  }

  // -------------------------------------------------------
  // Time
  long timesecs = 0;

  if (getLong(Constants::Time, timesecs)) {
    // optional
    double f = 0.0;
    getDouble(Constants::FractionalTime, f);
    // Cast long to time_t..hummm
    myTime = Time(timesecs, f);
  }

  return true;
} // DataType::initFromGlobalAttributes

void
DataType::updateGlobalAttributes(std::string_view encoded_type)
{
  setString(Constants::TypeName, getTypeName());

  // This 'could' be placed by encoders, but we pass it in
  setString(Constants::sDataType, encoded_type);

  // Location
  LLH aLocation = getLocation();

  setDouble(Constants::Latitude, aLocation.getLatitudeDeg());
  setDouble(Constants::Longitude, aLocation.getLongitudeDeg());
  setDouble(Constants::Height, aLocation.getHeightKM() * 1000.0);

  // Time
  Time aTime = getTime();

  setLong(Constants::Time, aTime.getSecondsSinceEpoch());
  setDouble(Constants::FractionalTime, aTime.getFractional());

  // Standard missing/range
  setFloat("MissingData", Constants::MissingData);
  setFloat("RangeFolded", Constants::RangeFolded);

  // Regenerate attributes global attribute string, representing
  // all the -unit -value pairs.  This is used by netcdf, etc...legacy storage
  std::string attributes;

  for (auto& a:*myAttributes) {
    auto name = a.getName();
    if (Strings::removeSuffix(name, "-value")) {
      auto unit = name + "-unit";
      if (myAttributes->index(unit) > -1) {
        // Found the pair, add to attribute string
        attributes += (" " + name);
      }
    }
  }
  setString("attributes", attributes);
} // DataType::updateGlobalAttributes

std::string
DataType::getColorMapName() const
{
  // First try the ColorMap-value attribute...Some MRMS netcdf files have this
  // if not found use the type name such as Reflectivity
  std::string colormap = "";

  if (!getString("ColorMap-value", colormap)) {
    colormap = getTypeName();
  }
  return colormap;
}

std::shared_ptr<ColorMap>
DataType::getColorMap()
{
  return ColorMap::getColorMap(getColorMapName());
}

TimeDuration
DataType::getExpiryInterval() const
{
  double val = 0.0;

  if (getDouble(Constants::ExpiryInterval, val) && (val > 0.0)) {
    std::string unitStr;
    if (myAttributes) {
      myAttributes->getString(std::string(Constants::ExpiryInterval) + "-unit", unitStr);
    }
    const std::string lower = Strings::makeLower(unitStr);
    if ((lower.find("hour") != std::string::npos) || (lower == "h") || (lower == "hr")) {
      return TimeDuration::Hours(val);
    }
    if ((lower.find("min") != std::string::npos) || (lower == "m")) {
      return TimeDuration::Minutes(val);
    }
    return TimeDuration::Seconds(val);
  }
  return TimeDuration::Minutes(15);
}

void
DataType::setColorMapName(std::string_view name)
{
  setDataAttributeValue(Constants::ColorMap, name);
}

std::string
DataType::getUnits(std::string_view /*name*/)
{
  // We don't care about names for global units
  std::string units;

  if (getString("Unit-value", units)) {
    return units;
  }
  return "dimensionless";
}

void
DataType::setUnits(std::string_view units, std::string_view /*name*/)
{
  // We don't care about names for global units
  setString("Unit-value", units);
  setString("Unit-unit", "dimensionless");
}
