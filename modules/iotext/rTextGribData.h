#pragma once

#include <rIOText.h>

namespace rapio {

/** Handles text catalog dumping for GribDataType objects. */
class TextGribData : public IOSpecializer {
public:
  std::shared_ptr<DataType>
  read(IOConfig& config) override;

  bool
  write(std::shared_ptr<DataType> dt, IOConfig& keys) override;

  ~TextGribData() = default;

  static void
  introduceSelf(IOText * owner);
};

} // namespace rapio
