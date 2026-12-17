#include "rTextGribData.h"

#include "rError.h"
#include "rGribDataType.h"

using namespace rapio;

void
TextGribData::introduceSelf(IOText * owner)
{
  auto io = std::make_shared<TextGribData>();

  owner->introduce("GribData", io);
}

std::shared_ptr<DataType>
TextGribData::read(IOConfig&)
{
  return nullptr;
}

bool
TextGribData::write(std::shared_ptr<DataType> dt, IOConfig&)
{
  auto grib = std::dynamic_pointer_cast<GribDataType>(dt);

  if (!grib) {
    fLogSevere("Not a GribDataType.");
    return false;
  }

  std::ostream& o = *IOText::theFile;

  o << "RAPIO GribData Catalog\n";
  o << "Time: " << grib->getTime().getString("%Y-%m-%d %H:%M:%S UTC") << "\n";
  o << std::string(60, '-') << "\n";
  grib->printCatalog(o);

  return true;
}
