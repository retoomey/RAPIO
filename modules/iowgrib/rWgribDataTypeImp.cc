#include "rWgribDataTypeImp.h"
#include "rIOWgrib.h"

#include "rWgribMessageImp.h"

// Callbacks
#include "rCatalogCallback.h"
#include "rGridCallback.h"
#include "rArrayCallback.h"

#include <filesystem>
#include <fstream>
#include <limits>

// Cache includes
#include "rStrings.h"

using namespace rapio;

bool
GribCatalogCache::processLine(const std::string& line, GribCatalogCache::Field& f, size_t& offset, int& atMessage)
{
  atMessage = -1;
  try {
    // Split the line into parts on :
    std::vector<std::string> out;
    Strings::split(line, ':', &out);

    // Size should be at least 5...
    if (out.size() < 5) {
      fLogSevere("Parse Line is '{}'", line);
      fLogSevere("Found a line of size {}", out.size());
      for (size_t i = 0; i < out.size(); ++i) {
        fLogSevere("--> {} '{}'", i, out[i]);
      }
      return false;
    }

    // Handle the message field.. (105.1) [0]
    std::vector<std::string> message;
    Strings::split(out[0], '.', &message);
    if (((message.size() == 1) || (message.size() == 2)) && !message[0].empty()) {
      // We assume message ordering (might bite us later)
      size_t pos = 0;
      const long long msgNum = std::stoll(message[0], &pos);
      if ((pos != message[0].size()) || (msgNum < 1) || (msgNum > std::numeric_limits<int>::max())) {
        fLogSevere("Invalid GRIB message number in '{}'", line);
        return false;
      }

      long long fieldNum = 1;
      if (message.size() == 2) {
        if (message[1].empty()) {
          fLogSevere("Empty GRIB field number in '{}'", line);
          return false;
        }
        pos = 0;
        fieldNum = std::stoll(message[1], &pos);
        if ((pos != message[1].size()) || (fieldNum < 1)) {
          fLogSevere("Invalid GRIB field number in '{}'", line);
          return false;
        }
      }

      f.number  = static_cast<size_t>(fieldNum);
      atMessage = static_cast<int>(msgNum);
    } else {
      fLogSevere("Parse Line is '{}'", line);
      fLogSevere("Tried to split '{}' and failed.", out[0]);
      return false;
    }

    // Handle the offset field.. (3102971) [1]
    if (out[1].empty()) {
      fLogSevere("Empty GRIB offset in '{}'", line);
      atMessage = -1;
      return false;
    }
    size_t pos = 0;
    const long long off = std::stoll(out[1], &pos); // can throw
    if ((pos != out[1].size()) || (off < 0)) {
      fLogSevere("Invalid GRIB offset in '{}'", line);
      atMessage = -1;
      return false;
    }
    offset = static_cast<size_t>(off);

    // FIXME: Issue here is that wgrib2 seems to have many versions of this
    // in the field (see wgrib2/Sec1.c) So for now, we'll just store the
    // string.
    #if 0
    // One format I've see is d=YYYYMMDDHH
    std::vector<std::string> outdate;
    Strings::split(out[2], '=', &outdate);
    if ((outdate.size() == 2) && (outdate[0] == "d")) {
      // fLogDebug("DATE: {}", outdate[1]);
      const std::string convert = "%Y%m%d%H"; // One of the Grib formats it seems
      idx.myTime = Time(outdate[1], convert);
      // fLogDebug("Converted Time is {}", idx.myTime.getString(convert));
    } else {
      break;
      // bad date?
    }
    #endif // if 0

    // Handle the date field [2]
    f.datestring = out[2];

    // Handle the product and field names [3, 4]
    f.product = out[3];
    f.level   = out[4];
    f.type    = (out.size() > 5) ? out[5] : "";
  }catch (const std::exception& e)
  {
    fLogSevere("Parse Line is '{}'", line);
    fLogSevere("Exception parsing: {}", e.what());
    atMessage = -1;
    return false;
  }
  return true;
} // GribCatalogCache::processLine

bool
GribCatalogCache::parseCatalogLines(const std::vector<std::string>& lines, size_t expectedCount)
{
  myMessages.clear();

  bool success = true;
  Field buffer;
  size_t count = 0;
  size_t offset = 0;
  int atMessage = 1; // Parser found message

  for (const auto& l : lines) {
    // Read next field. Any error we assume catalog or wgrib2 bad
    if (!processLine(l, buffer, offset, atMessage) || (atMessage <= 0) || (buffer.number == 0)) {
      success = false;
      continue; // try to recover from any bad lines in stream
    }

    // On first field, add a new message
    if (buffer.number == 1) {
      if (static_cast<size_t>(atMessage) != (myMessages.size() + 1)) {
        fLogSevere("Mismatched message number {}, expected {}", atMessage, myMessages.size() + 1);
        success = false;
        break;
      }
      myMessages.emplace_back();
    }

    if (!myMessages.empty() && (myMessages.size() == static_cast<size_t>(atMessage))) {
      // Add field to the latest message
      myMessages.back().offset = offset;
      myMessages.back().addField(buffer);
      count++;
    } else {
      fLogSevere("Mismatched message number {}, expected {}", atMessage, myMessages.size());
      success = false;
      break;
    }
  }

  // Our parser should match the wgrib2 count
  if (expectedCount != count) {
    fLogSevere("Mismatch wgrib2 count vs c {}, {}", count, expectedCount);
    success = false;
  }

  if (!success) {
    fLogSevere("Error trying to read/parse catalog information");
  }

  myLoaded = true;
  return success;
} // GribCatalogCache::parseCatalogLines

void
GribCatalogCache::readCatalog()
{
  // Already loaded, skip out
  if (myLoaded) { return; }

  std::shared_ptr<CatalogCallback> action = std::make_shared<CatalogCallback>(myURL, "", "");
  auto v = action->execute(false);
  auto c = action->getMatchCount();

  parseCatalogLines(v, c);
} // GribCatalogCache::readCatalog

size_t
GribCatalogCache::match(const std::string& product,
  const std::string& level, const std::string& type,
  std::string& key, size_t& message, size_t& field)
{
  // Make sure catalog cached.
  readCatalog();

  size_t count = 0;
  std::stringstream ss;
  bool useLevel = !level.empty();
  bool useType  = !type.empty();

  for (size_t i = 0; i < myMessages.size(); i++) {
    const auto& m = myMessages[i];
    for (size_t j = 0; j < m.myFields.size(); j++) {
      const auto& f = m.myFields[j];
      if (f.product != product) {
        continue;
      }
      if (useLevel && (f.level != level)) {
        continue;
      }
      if (useType && (f.type != type)) {
        continue;
      }
      // Only one match allowed
      if (count > 1) { break; }

      ss.str(""); // Clear
      ss.clear(); // Clear state flags
      // Note, wgrib2 can handle a .1 even for single fields
      ss << i + 1 << "." << j + 1;
      message = i + 1;
      field   = j + 1;
      key     = ss.str();
      count++;
    }
  }
  return count;
} // GribCatalogCache::match

std::vector<std::string>
GribCatalogCache::match3D(const std::string& product,
  const std::vector<std::string>           & zLevels)
{
  // Make sure catalog cached.
  readCatalog();

  // We need to keep the order of the zLevels, even if the fields
  // are out of order in the file
  std::vector<std::string> keys(zLevels.size());

  // Scan for the product and levels
  size_t count = 0;
  std::stringstream ss;

  for (size_t i = 0; i < myMessages.size(); i++) {
    const auto& m = myMessages[i];
    for (size_t j = 0; j < m.myFields.size(); j++) {
      const auto& f = m.myFields[j];

      if (f.product == product) {
        for (size_t k = 0; k < zLevels.size(); k++) {
          if (f.level == zLevels[k]) {
            ss.str(""); // Clear
            ss.clear(); // Clear state flags
            // Note, wgrib2 can handle a .1 even for single fields
            ss << i + 1 << "." << j + 1;
            keys[k] = ss.str();
            count++;
          }
        }
      }
    }
  }

  // If we didn't find all the fields, clear it so caller can know
  if (count != keys.size()) {
    keys.clear();
  }
  return keys;
} // GribCatalogCache::match3D

WgribDataTypeImp::WgribDataTypeImp(const URL& url) : myURL(url), myCatalog(url)
{
  myDataType = "GribData";
  myTime     = Time(); // Clear DataType's CurrentTime() default until read from file

  const std::string path = myURL.toString();
  std::error_code ec;
  if (!path.empty() && std::filesystem::is_regular_file(path, ec)) {
    CatalogCallback probe(myURL, "", "1");
    probe.execute(false, true);
    if ((probe.getMatchCount() > 0) && (probe.getTime().getSecondsSinceEpoch() > 0)) {
      myTime = probe.getTime();
    }
  }
}

void
WgribDataTypeImp::printCatalog()
{
  myCatalog.readCatalog();
  myCatalog.print();
}

void
WgribDataTypeImp::printCatalog(std::ostream& os)
{
  myCatalog.readCatalog();
  myCatalog.print(os);
}

std::shared_ptr<CatalogCallback>
WgribDataTypeImp::haveSingleMatch(const std::string& match)
{
  // Run a catalog and make sure we have a single match.  Any more and we warn and fail.
  // For example, we don't want a bad match field to decode the entire file for example,
  // which could decode too much stuff and hang/freeze our realtime alg.
  std::shared_ptr<CatalogCallback> catalog = std::make_shared<CatalogCallback>(myURL, match, "");

  catalog->execute();
  auto c = catalog->getMatchCount();

  if (c != 1) {
    fLogSevere("\"{}\" matches {} field(s). You need an exact match", match, c);
    return nullptr;
  }
  return catalog;
}

std::shared_ptr<GribMessage>
WgribDataTypeImp::getMessage(const std::string& key, const std::string& levelstr, const std::string& subtypestr)
{
  // ---------------------------------------------------
  // Find the keys "message.field" for the requested field
  std::string keystr;
  size_t message, field;
  auto c = myCatalog.match(key, levelstr, subtypestr, keystr, message, field);

  if (c != 1) {
    fLogSevere("getFloat2D keys match {} items.  Needs to be 1 unique match.", c);
    return nullptr;
  }

  // Running the catalog and matching one gives us the info section in catalog
  // Note, so far no decoding/etc. has taken place. We do that later
  auto fieldCount = myCatalog.getFieldCount(message);
  std::shared_ptr<CatalogCallback> cc = std::make_shared<CatalogCallback>(myURL, "", keystr);

  cc->execute();

  auto m = std::make_shared<WgribMessageImp>(myURL, message, fieldCount,
      cc->getFilePosition(), cc->getSection0(), cc->getSection1());

  return m;
} // WgribDataTypeImp::getMessage

std::shared_ptr<Array<float, 2> >
WgribDataTypeImp::getFloat2D(const std::string& key, const std::string& levelstr, const std::string& subtypestr)
{
  // ---------------------------------------------------
  // Find the keys "message.field" for the requested field
  std::string keystr;
  size_t message, field;
  auto c = myCatalog.match(key, levelstr, subtypestr, keystr, message, field);

  if (c != 1) {
    fLogSevere("getFloat2D keys match {} items.  Needs to be 1 unique match.", c);
    return nullptr;
  }

  // Run array now on single match
  std::shared_ptr<Array2DCallback> action = std::make_shared<Array2DCallback>(myURL, "", keystr);

  action->execute();

  return Array2DCallback::pull2DArray();
} // WgribDataTypeImp::getFloat2D

std::shared_ptr<Array<float, 3> >
WgribDataTypeImp::getFloat3D(const std::string& key, std::vector<std::string> zLevels)
{
  // ---------------------------------------------------
  // Find the keys "message.field" numbers for each level
  //
  auto keys = myCatalog.match3D(key, zLevels);

  if (keys.size() != zLevels.size()) {
    fLogSevere("Didn't find all requested 3D levels.");
    return nullptr;
  }

  // ---------------------------------------------------
  // Create a 3D callback and fill the layers
  //
  std::shared_ptr<Array3DCallback> action =
    std::make_shared<Array3DCallback>(myURL, key, keys);

  for (size_t i = 0; i < zLevels.size(); ++i) {
    action->executeLayer(i);
  }

  return Array3DCallback::pull3DArray();
} // WgribDataTypeImp::getFloat3D

std::shared_ptr<LatLonGrid>
WgribDataTypeImp::getLatLonGrid(const std::string& key, const std::string& levelstr, const std::string& subtypestr)
{
  // ---------------------------------------------------
  // Find the keys "message.field" for the requested field
  std::string keystr;
  size_t message, field;
  auto c = myCatalog.match(key, levelstr, subtypestr, keystr, message, field);

  if (c != 1) {
    fLogSevere("getLatLonGrid keys match {} items.  Needs to be 1 unique match.", c);
    return nullptr;
  }

  std::shared_ptr<GridCallback> action = std::make_shared<GridCallback>(myURL, "", keystr);

  action->execute();

  return GridCallback::pullLatLonGrid();
}
