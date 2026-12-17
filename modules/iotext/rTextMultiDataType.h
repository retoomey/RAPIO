#pragma once

#include <rIOText.h>

namespace rapio {

/** Handles text output for MultiDataType containers. */
class TextMultiDataType : public IOSpecializer {
public:
  explicit TextMultiDataType(IOText * owner) : myOwner(owner) { }

  std::shared_ptr<DataType>
  read(IOConfig& config) override;

  bool
  write(std::shared_ptr<DataType> dt, IOConfig& keys) override;

  ~TextMultiDataType() = default;

  static void
  introduceSelf(IOText * owner);

private:
  IOText * myOwner;
};

} // namespace rapio
