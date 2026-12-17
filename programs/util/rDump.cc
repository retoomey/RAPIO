#include "rDump.h"

#include <rMultiDataType.h>

#include <vector>

using namespace rapio;

namespace {

void
collectLeafDataTypes(
  const std::shared_ptr<MultiDataType> & multi,
  std::vector<std::shared_ptr<DataType> > & out)
{
  if (!multi) {
    return;
  }
  const size_t n = multi->size();
  for (size_t i = 0; i < n; ++i) {
    auto child = multi->getDataType(i);
    if (!child) {
      continue;
    }
    if (auto nested = std::dynamic_pointer_cast<MultiDataType>(child)) {
      collectLeafDataTypes(nested, out);
    } else {
      out.push_back(child);
    }
  }
}

} // namespace

void
Dump::declareOptions(RAPIOOptions& o)
{
  // Logging tweaks.  Here it's early enough.
  Log::setUseStdErr(true);
  // We want errors ONLY to not mess up the output.  But we want to know when
  // something fails horribly like a missing module, etc.
  o.setDefaultValue("verbose", "severe"); 

  o.setDescription("Dump datatype to text tool");
  o.setHeader(""); // turn off for first pass
  o.setExample("test.netcdf // ncdump style (also supports --header, --list, and MultiDataType/GRIB2 files)");

  o.boolean("header", "Dump headers/metadata only without data arrays (ncdump -h style).");
  o.boolean("list", "List contained DataTypes or catalog entries without dumping full contents.");

  // Text only treat like a single file...
  o.setTextOnlyMacro("-i file=%s -o=/tmp");
}

void
Dump::processOptions(RAPIOOptions& o)
{
  myHeaderOnly = o.getBoolean("header");
  myListOnly   = o.getBoolean("list");
}

void
Dump::processNewData(rapio::RAPIOData& d)
{
  // Look for any data the system knows how to read
  auto data = d.datatype<rapio::DataType>();

  if (data == nullptr) {
    fLogSevere("Failed to get valid DataType");
    return;
  }

  // Slightly Sneaky.  If the macro was expanded, then we dump to screen
  // rdump somefile.raw ---> expanded to rdump -i=FILE=somefile.raw -o=/tmp
  IOConfig myOverride;

  // If the macro was expanded, we dump to screen.
  // Otherwise, treat as normal for standard real-time ability.
  if (isMacroApplied()) {
    myOverride.set("console", "true");
  } else {
    myOverride.set("console", "");
  }
  if (myHeaderOnly) {
    myOverride.set("header", "true");
  }
  if (myListOnly) {
    myOverride.set("list", "true");
  }

  if (auto multi = std::dynamic_pointer_cast<MultiDataType>(data)) {
    std::vector<std::shared_ptr<DataType> > leaves;
    collectLeafDataTypes(multi, leaves);

    if (isMacroApplied()) {
      auto grouped = MultiDataType::Create(true);
      for (const auto& leaf : leaves) {
        if (leaf && isProductWanted(leaf->getTypeName())) {
          leaf->setReadFactory("text");
          grouped->addDataType(leaf);
        }
      }
      grouped->setReadFactory("text");

      if (grouped->size() == 0) {
        if (leaves.empty()) {
          writeOutputProduct(grouped->getTypeName(), grouped, myOverride);
        } else {
          fLogInfo("Skipping MultiDataType: none of {} items matched -O filter", leaves.size());
        }
        return;
      }

      // Pass a matched child's TypeName so writeOutputProduct's isProductWanted check passes under -O.
      writeOutputProduct(grouped->getDataType(0)->getTypeName(), grouped, myOverride);
      return;
    }

    for (const auto& leaf : leaves) {
      if (!leaf) {
        continue;
      }
      leaf->setReadFactory("text");
      IOConfig itemOverride = myOverride;
      writeOutputProduct(leaf->getTypeName(), leaf, itemOverride);
    }
    return;
  }

  // Default output
  data->setReadFactory("text"); // setReadFactory API a bit bleh

  // Typename will be replaced by -O filters if applicable
  writeOutputProduct(data->getTypeName(), data, myOverride);
}

int
main(int argc, char * argv[])
{
  Dump alg = Dump();
  alg.executeFromArgs(argc, argv);
}
