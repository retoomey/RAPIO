#include "rIOText.h"
#include "rIOURL.h"

// Default built in DataType support
#include "rTextDataGrid.h"
#include "rTextBinaryTable.h"
#include "rTextTimeHeightGrid.h"
#include "rTextDataTable.h"
#include "rTextPTreeData.h"
#include "rTextMultiDataType.h"
#include "rTextGribData.h"

#include "rDataGrid.h"
#include "rGribDataType.h"
#include "rMultiDataType.h"

#include <fstream>

using namespace rapio;

std::ostream * IOText::theFile = nullptr;

// Library dynamic link to create this factory
extern "C"
{
void *
createRAPIOIO(void)
{
  auto * z = new IOText();

  z->initialize();
  return reinterpret_cast<void *>(z);
}
}

std::string
IOText::getHelpString(const std::string&)
{
  std::string help;

  help += "builder for outputting text of supported DataTypes.";
  return help;
}

void
IOText::initialize()
{
  TextDataGrid::introduceSelf(this);
  TextBinaryTable::introduceSelf(this);
  TextTimeHeightGrid::introduceSelf(this);
  TextDataTable::introduceSelf(this);
  TextPTreeData::introduceSelf(this);
  TextMultiDataType::introduceSelf(this);
  TextGribData::introduceSelf(this);
}

IOText::~IOText()
{ }

std::shared_ptr<DataType>
IOText::readRawDataType(const URL&)
{
  fLogSevere("Reading text with IOTEXT unsupported, at least at the moment.");
  return nullptr;
} // IOText::readRawDataType

std::shared_ptr<DataType>
IOText::createDataType(IOConfig& config)
{
  // virtual to static
  return (IOText::readRawDataType(config.getParamURL()));
}

std::shared_ptr<IOSpecializer>
IOText::findSpecializer(std::shared_ptr<DataType> dt)
{
  if (!dt) {
    return nullptr;
  }

  const std::string type = dt->getDataType();
  auto fmt = IOText::getIOSpecializer(type);

  if (fmt == nullptr) {
    if (std::dynamic_pointer_cast<MultiDataType>(dt) != nullptr) {
      fmt = IOText::getIOSpecializer("MultiDataType");
    } else if (std::dynamic_pointer_cast<GribDataType>(dt) != nullptr) {
      fmt = IOText::getIOSpecializer("GribData");
    } else if (std::dynamic_pointer_cast<DataGrid>(dt) != nullptr) {
      fmt = IOText::getIOSpecializer("DataGrid");
    }
  }

  return fmt;
}

void
IOText::writeSummaryLine(std::shared_ptr<DataType> dt, std::ostream& os)
{
  if (!dt) {
    os << "<null>\n";
    return;
  }

  const std::string& typeName = dt->getTypeName();
  const std::string subType   = dt->getSubType();
  const std::string dataType  = dt->getDataType();

  os << typeName;
  if (!subType.empty()) {
    os << " (" << subType << ")";
  }
  os << " [" << (dataType.empty() ? "unknown" : dataType) << "]";

  if (auto grid = std::dynamic_pointer_cast<DataGrid>(dt)) {
    const auto dims = grid->getDims();
    if (!dims.empty()) {
      os << " dims=[";
      for (size_t i = 0; i < dims.size(); ++i) {
        if (i > 0) {
          os << ", ";
        }
        os << dims[i].name() << "=" << dims[i].size();
      }
      os << "]";
    }
  }

  const std::string units = dt->getUnits();
  if (!units.empty() && (units != "dimensionless")) {
    os << " units=" << units;
  }

  os << " time=" << dt->getTime().getString("%Y-%m-%d %H:%M:%S UTC") << "\n";
}

bool
IOText::writeToStream(std::shared_ptr<DataType> dt, IOConfig& keys)
{
  if (!dt) {
    return false;
  }

  if (!keys.get("list").empty()) {
    if ((std::dynamic_pointer_cast<MultiDataType>(dt) != nullptr) ||
      (std::dynamic_pointer_cast<GribDataType>(dt) != nullptr))
    {
      auto fmt = findSpecializer(dt);
      if (fmt == nullptr) {
        fLogSevere("Can't create a text IO writer for datatype {}", dt->getDataType());
        return false;
      }
      return fmt->write(dt, keys);
    }

    writeSummaryLine(dt, *theFile);
    return true;
  }

  auto fmt = findSpecializer(dt);
  if (fmt == nullptr) {
    fLogSevere("Can't create a text IO writer for datatype {}", dt->getDataType());
    return false;
  }

  return fmt->write(dt, keys);
}

bool
IOText::encodeDataType(std::shared_ptr<DataType> dt,
  IOConfig                                       & keys
)
{
  if (!dt) {
    fLogSevere("Can't write null DataType to text.");
    return false;
  }

  const bool listOnly = !keys.get("list").empty();
  if (!listOnly && (findSpecializer(dt) == nullptr)) {
    fLogSevere("Can't create a text IO writer for datatype {}", dt->getDataType());
    return false;
  }

  // Check if console because it's a lot simplier...
  bool console = (!keys.get("console").empty());

  if (console) {
    theFile = &std::cout; // allowed
    return writeToStream(dt, keys);
  }

  // ----------------------------------------------------------
  // Get the filename we should write to
  std::string filename;

  if (!resolveFileName(keys, "text", "text-", filename)) {
    return false;
  }

  // ----------------------------------------------------------
  // Write Text

  bool successful = false;

  try{
    std::ofstream currentFile(filename, std::ofstream::out);
    if (currentFile.is_open()) {
      theFile    = &currentFile;
      successful = writeToStream(dt, keys);
      currentFile.close();
    } else {
      fLogSevere("Couldn't open {} for writing.", filename);
      successful = false;
    }
  }catch (const std::exception& e) {
    fLogSevere("Failed to write {}, reason: {}", filename, e.what());
  }

  // ----------------------------------------------------------
  // Post processing such as extra compression, ldm, etc.
  if (successful) {
    successful = postWriteProcess(filename, keys);
  }

  // Standard output
  if (successful) {
    showFileInfo("Text writer: ", keys);
  }

  return successful;
} // IOText::encodeDataType
