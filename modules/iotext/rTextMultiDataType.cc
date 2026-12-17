#include "rTextMultiDataType.h"

#include "rError.h"
#include "rMultiDataType.h"

using namespace rapio;

void
TextMultiDataType::introduceSelf(IOText * owner)
{
  auto io = std::make_shared<TextMultiDataType>(owner);

  owner->introduce("MultiDataType", io);
}

std::shared_ptr<DataType>
TextMultiDataType::read(IOConfig&)
{
  return nullptr;
}

bool
TextMultiDataType::write(std::shared_ptr<DataType> dt, IOConfig& keys)
{
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);

  if (!multi) {
    fLogSevere("Not a MultiDataType.");
    return false;
  }

  std::ostream& o    = *IOText::theFile;
  const size_t count = multi->size();
  const bool listOnly = !keys.get("list").empty();

  o << "RAPIO MultiDataType (" << count << " items)\n";

  if (listOnly) {
    for (size_t i = 0; i < count; ++i) {
      auto child = multi->getDataType(i);
      o << "  [" << (i + 1) << "/" << count << "] ";
      if (!child) {
        o << "<null>\n";
        continue;
      }
      IOText::writeSummaryLine(child, o);
    }
    return true;
  }

  if (count == 0) {
    return true;
  }

  bool anySuccess = false;
  for (size_t i = 0; i < count; ++i) {
    auto child = multi->getDataType(i);
    o << "\n============================================================\n"
      << "[" << (i + 1) << "/" << count << "] ";
    if (!child) {
      o << "<null>\n"
        << "============================================================\n";
      continue;
    }

    const std::string& typeName = child->getTypeName();
    const std::string subType   = child->getSubType();
    const std::string dataType  = child->getDataType();

    o << typeName;
    if (!subType.empty()) {
      o << " (" << subType << ")";
    }
    o << " [" << (dataType.empty() ? "unknown" : dataType) << "]\n"
      << "============================================================\n";

    anySuccess |= myOwner->writeToStream(child, keys);
  }

  return anySuccess;
}
