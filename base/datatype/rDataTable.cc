#include "rDataTable.h"
#include <rError.h>
#include <rStrings.h>
#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <set>

using namespace rapio;

// ---------------------------------------------------------
// DataColumn Implementation
// ---------------------------------------------------------
std::string
DataColumn::typeToString(Type t)
{
  switch (t) {
      case Type::Integer:
        return TYPE_INT;

      case Type::Float:
        return TYPE_FLOAT;

      case Type::String:
      default:
        return TYPE_STRING;
  }
}

bool
DataColumn::stringToType(const std::string& str, Type& outType)
{
  if (str == TYPE_INT) {
    outType = Type::Integer;
    return true;
  }
  if (str == TYPE_FLOAT) {
    outType = Type::Float;
    return true;
  }
  if (str == TYPE_STRING) {
    outType = Type::String;
    return true;
  }
  return false;
}

DataColumn::DataColumn(Type t, const std::string& units)
  : myType(t), myUnits(units.empty() ? "dimensionless" : units)
{
  if (t == Type::Integer) { myData = std::vector<int>(); } else if (t == Type::Float) {
    myData = std::vector<float>();
  } else { myData = std::vector<std::string>(); }
}

void DataColumn::push_back(int val){ std::get<std::vector<int> >(myData).push_back(val); }

void DataColumn::push_back(float val){ std::get<std::vector<float> >(myData).push_back(val); }

void DataColumn::push_back(const std::string& val){ std::get<std::vector<std::string> >(myData).push_back(val); }

size_t
DataColumn::size() const
{
  return std::visit([](auto&& vec) {
    return vec.size();
  }, myData);
}

const std::vector<int>&
DataColumn::getIntVector() const { return std::get<std::vector<int> >(myData); }

const std::vector<float>&
DataColumn::getFloatVector() const { return std::get<std::vector<float> >(myData); }

const std::vector<std::string>&
DataColumn::getStringVector() const { return std::get<std::vector<std::string> >(myData); }

std::string
DataColumn::getCellAsString(size_t row) const
{
  switch (myType) {
      case Type::String:
        return getStringVector()[row];

      case Type::Float:
        return std::to_string(getFloatVector()[row]);

      case Type::Integer:
        return std::to_string(getIntVector()[row]);

      default:
        return "";
  }
}

float
DataColumn::getCellAsFloat(size_t row) const
{
  switch (myType) {
      case Type::Float:
        return getFloatVector()[row];

      case Type::Integer:
        return static_cast<float>(getIntVector()[row]);

      case Type::String:
        try { return std::stof(getStringVector()[row]);
        } // Note: stof instead of stod
        catch (...) { return 0.0f;
        }
      default:
        return 0.0f;
  }
}

int
DataColumn::getCellAsInt(size_t row) const
{
  switch (myType) {
      case Type::Integer:
        return getIntVector()[row];

      case Type::Float:
        return static_cast<int>(getFloatVector()[row]);

      case Type::String:
        try { return std::stoi(getStringVector()[row]);
        }
        catch (...) { return 0;
        }
      default:
        return 0;
  }
}

// ---------------------------------------------------------
// DataTable Implementation
// ---------------------------------------------------------

void
DataTable::setSchema(const std::vector<std::pair<std::string, DataColumn::Type> >& schema)
{
  // Blanket replace any existing schema and data
  myColumnOrder.clear();
  myColumns.clear();

  myColumnOrder.reserve(schema.size());

  for (const auto& [name, type] : schema) {
    myColumnOrder.push_back(name);
    myColumns[name] = std::make_shared<DataColumn>(type);
  }
}

void
DataTable::addRow(const std::map<std::string, DataValue>& rowData)
{
  for (const auto& colName : myColumnOrder) {
    auto& col   = *myColumns[colName];
    auto dataIt = rowData.find(colName);

    if (dataIt != rowData.end()) {
      std::visit([&col](auto&& arg) {
        using T = std::decay_t<decltype(arg)>;

        // Safely route the variant value to the correct column type
        if (col.getType() == DataColumn::Type::Float) {
          if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double> ) {
            col.push_back(static_cast<float>(arg));
          } else if constexpr (std::is_same_v<T, int> ) { col.push_back(static_cast<float>(arg)); } else {
            col.push_back(static_cast<float>(Constants::MissingData));
          }
        } else if (col.getType() == DataColumn::Type::Integer) {
          if constexpr (std::is_same_v<T, int> ) {
            col.push_back(arg);
          } else if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double> ) {
            col.push_back(static_cast<int>(arg));
          } else { col.push_back(static_cast<int>(Constants::MissingData)); }
        } else if (col.getType() == DataColumn::Type::String) {
          if constexpr (std::is_same_v<T, std::string> ) { col.push_back(arg); } else {
            col.push_back(std::to_string(arg));
          }
        }
      }, dataIt->second);
    } else {
      // Key missing from the rowData map? Automatically pad to maintain rectangularity
      if (col.getType() == DataColumn::Type::Float) {
        col.push_back(static_cast<float>(Constants::MissingData));
      } else if (col.getType() == DataColumn::Type::Integer) {
        col.push_back(static_cast<int>(Constants::MissingData));
      } else {
        col.push_back(std::string("-99900"));
      }
    }
  }
} // DataTable::addRow

void
DataTable::addColumn(const std::string& name, DataColumn::Type type, const std::string& units)
{
  if (myColumns.find(name) == myColumns.end()) {
    myColumnOrder.push_back(name);
    myColumns[name] = std::make_shared<DataColumn>(type, units);
  }
}

void
DataTable::setColumnUnits(const std::string& name, const std::string& units)
{
  auto it = myColumns.find(name);

  if ((it != myColumns.end()) && it->second) {
    it->second->setUnits(units);
  }
}

DataColumn&
DataTable::getColumn(const std::string& name)
{
  if (myColumns.find(name) == myColumns.end()) {
    throw std::runtime_error("Column not found: " + name);
  }
  return *myColumns[name];
}

const DataColumn&
DataTable::getColumn(const std::string& name) const
{
  auto it = myColumns.find(name);

  if (it == myColumns.end()) {
    throw std::runtime_error("Column not found: " + name);
  }
  return *it->second;
}

size_t
DataTable::getRowCount() const
{
  if (myColumnOrder.empty()) { return 0; }
  return myColumns.at(myColumnOrder.front())->size();
}

bool
DataTable::validateRectangularShape() const
{
  if (myColumnOrder.empty()) { return true; }
  size_t expected = getRowCount();

  for (const auto& pair : myColumns) {
    if (pair.second->size() != expected) { return false; }
  }
  return true;
}

// ---------------------------------------------------------
// PTreeDataTable Implementation
// ---------------------------------------------------------
std::shared_ptr<PTreeData>
PTreeDataTable::toPTreeData(const std::shared_ptr<DataTable>& table)
{
  if (!table) {
    return nullptr;
  }

  auto ptree = std::make_shared<PTreeData>();

  ptree->setTypeName(table->getTypeName());

  PTreeNode datatableNode;
  PTreeNode datatypeNode;

  datatypeNode.putAttr("name", table->getTypeName());

  // <stref> with <location> (ht in Meters) and <time>
  PTreeNode strefNode;
  PTreeNode locNode;
  const LLH loc = table->getLocation();

  PTreeNode latNode;
  PTreeNode latAngle;

  latAngle.putAttr("units", "Degrees");
  latAngle.putAttr("value", fmt::format("{:.6f}", loc.getLatitudeDeg()));
  latNode.addNode("angle", latAngle);
  locNode.addNode("lat", latNode);

  PTreeNode lonNode;
  PTreeNode lonAngle;

  lonAngle.putAttr("units", "Degrees");
  lonAngle.putAttr("value", fmt::format("{:.6f}", loc.getLongitudeDeg()));
  lonNode.addNode("angle", lonAngle);
  locNode.addNode("lon", lonNode);

  PTreeNode htNode;
  PTreeNode htLength;

  htLength.putAttr("units", "Meters");
  htLength.putAttr("value", fmt::format("{:.6f}", loc.getHeightKM() * 1000.0f));
  htNode.addNode("length", htLength);
  locNode.addNode("ht", htNode);

  strefNode.addNode("location", locNode);

  PTreeNode timeNode;

  timeNode.putAttr("units", "secondsSinceEpoch");
  timeNode.putAttr("value", table->getTime().getSecondsSinceEpoch());
  strefNode.addNode("time", timeNode);

  datatypeNode.addNode("stref", strefNode);

  // Global attributes stored as <key>-value / <key>-unit pairs
  if (auto attrs = table->getGlobalAttributes()) {
    std::set<std::string> emittedAttrs;
    for (const auto& entry : *attrs) {
      std::string attrKey = entry.getName();
      if (!Strings::removeSuffix(attrKey, "-value") || attrKey.empty()) {
        continue;
      }
      if ((attrKey == Constants::FilenameDateTime) || !emittedAttrs.insert(attrKey).second) {
        continue;
      }

      std::string attrVal;
      if (!attrs->getString(entry.getName(), attrVal)) {
        long lVal   = 0;
        double dVal = 0.0;
        if (attrs->getLong(entry.getName(), lVal)) {
          attrVal = std::to_string(lVal);
        } else if (attrs->getDouble(entry.getName(), dVal)) {
          attrVal = fmt::format("{:.6f}", dVal);
        }
      }
      if (attrVal.empty()) {
        continue;
      }

      std::string attrUnit;
      if (!attrs->getString(attrKey + "-unit", attrUnit) || attrUnit.empty()) {
        attrUnit = "dimensionless";
      }

      PTreeNode attrNode;
      attrNode.putAttr("name", attrKey);
      PTreeNode attrColNode;
      attrColNode.putAttr("name", attrKey);
      attrColNode.putAttr("units", attrUnit);
      PTreeNode attrItemNode;
      attrItemNode.putAttr("value", attrVal);
      attrColNode.addNode("item", attrItemNode);
      attrNode.addNode("datacolumn", attrColNode);
      datatypeNode.addNode("attr", attrNode);
    }
  }

  datatableNode.addNode("datatype", datatypeNode);

  // <data> with <datacolumn> and <item> rows
  PTreeNode dataNode;
  const size_t rowCount = table->getRowCount();

  for (const auto& colName : table->getColumnNames()) {
    const DataColumn& col = table->getColumn(colName);
    PTreeNode colNode;
    colNode.putAttr("name", colName);
    colNode.putAttr("units", col.getUnits());

    const size_t rows = std::min(rowCount, col.size());
    for (size_t r = 0; r < rows; ++r) {
      std::string cellStr;
      if (col.getType() == DataColumn::Type::Float) {
        float v = col.getFloatVector()[r];
        if (!std::isfinite(v)) {
          v = static_cast<float>(Constants::MissingData);
        }
        cellStr = fmt::format("{:.6f}", v);
      } else {
        cellStr = col.getCellAsString(r);
      }
      PTreeNode itemNode;
      itemNode.putAttr("value", cellStr);
      colNode.addNode("item", itemNode);
    }
    dataNode.addNode("datacolumn", colNode);
  }
  datatableNode.addNode("data", dataNode);

  ptree->getTree()->addNode("datatable", datatableNode);
  return ptree;
} // PTreeDataTable::toPTreeData

std::shared_ptr<DataType>
PTreeDataTable::downcastPTreeDataType(IOConfig&, std::shared_ptr<DataType> dt)
{
  std::shared_ptr<PTreeData> xml = std::dynamic_pointer_cast<PTreeData>(dt);

  if (!xml) { return nullptr; }

  auto table     = std::make_shared<DataTable>();
  auto datatable = xml->getTree()->getChildOptional("datatable");

  // Parse <datatype> metadata (<stref> and <attr> elements)
  if (datatable != nullptr) {
    auto datatype = datatable->getChildOptional("datatype");
    if (datatype != nullptr) {
      try {
        const auto theDataType = datatype->getAttr("name", std::string(""));
        table->setTypeName(theDataType);

        if (auto stref = datatype->getChildOptional("stref")) {
          if (auto timeNode = stref->getChildOptional("time")) {
            const auto value = timeNode->getAttr("value", static_cast<time_t>(0));
            table->setTime(Time::SecondsSinceEpoch(value));
          }

          if (auto locNode = stref->getChildOptional("location")) {
            double latVal = 0.0;
            double lonVal = 0.0;
            double htKm   = 0.0;

            if (auto latAngle = locNode->getChildOptional("lat.angle")) {
              latVal = latAngle->getAttr("value", 0.0);
            } else if (auto lat = locNode->getChildOptional("lat")) {
              latVal = lat->getAttr("value", 0.0);
            }

            if (auto lonAngle = locNode->getChildOptional("lon.angle")) {
              lonVal = lonAngle->getAttr("value", 0.0);
            } else if (auto lon = locNode->getChildOptional("lon")) {
              lonVal = lon->getAttr("value", 0.0);
            }

            if (auto htLength = locNode->getChildOptional("ht.length")) {
              double htVal       = htLength->getAttr("value", 0.0);
              std::string htUnit = Strings::makeLower(htLength->getAttr("units", std::string("Meters")));
              if ((htUnit == "km") || (htUnit == "kilometer") || (htUnit == "kilometers")) {
                htKm = htVal;
              } else {
                htKm = htVal / 1000.0;
              }
            } else if (auto ht = locNode->getChildOptional("ht")) {
              double htVal       = ht->getAttr("value", 0.0);
              std::string htUnit = Strings::makeLower(ht->getAttr("units", std::string("")));
              if ((htUnit == "m") || (htUnit == "meter") || (htUnit == "meters")) {
                htKm = htVal / 1000.0;
              } else {
                htKm = htVal;
              }
            }

            table->setLocation(LLH(
                static_cast<AngleDegs>(latVal),
                static_cast<AngleDegs>(lonVal),
                static_cast<LengthKMs>(htKm)
            ));
          }
        }

        for (const auto& attr : datatype->getChildren("attr")) {
          std::string attrName = attr.getAttr("name", std::string(""));
          std::string attrVal;
          std::string attrUnits = "dimensionless";

          if (auto colNode = attr.getChildOptional("datacolumn")) {
            if (attrName.empty()) {
              attrName = colNode->getAttr("name", std::string(""));
            }
            attrUnits = colNode->getAttr("units", std::string("dimensionless"));
            if (auto itemNode = colNode->getChildOptional("item")) {
              attrVal = itemNode->getAttr("value", std::string(""));
            }
          } else {
            attrVal   = attr.getAttr("value", std::string(""));
            attrUnits = attr.getAttr("units", std::string("dimensionless"));
          }

          if (!attrName.empty()) {
            if (attrName == "SubType") {
              table->setSubType(attrVal);
            }
            table->setDataAttributeValue(attrName, attrVal, attrUnits);
          }
        }
      } catch (const std::exception& e) {
        fLogSevere("Tried to read stref tag in datatable and failed: {}", e.what());
      }
    }
  }

  // Parse <data> -> <datacolumn name="..." units="..."> -> <item value="..."/>
  auto dataNode = (datatable != nullptr) ? datatable->getChildOptional("data") : nullptr;

  if (dataNode != nullptr) {
    for (const auto& colNode : dataNode->getChildren("datacolumn")) {
      std::string colName = colNode.getAttr("name", std::string(""));
      if (colName.empty()) {
        continue;
      }
      std::string colUnits = colNode.getAttr("units", std::string("dimensionless"));
      if (colUnits.empty()) {
        colUnits = "dimensionless";
      }

      auto items = colNode.getChildren("item");
      std::vector<std::string> rawValues;
      rawValues.reserve(items.size());
      for (const auto& item : items) {
        rawValues.push_back(item.getAttr("value", std::string("")));
      }

      DataColumn::Type colType = DataColumn::Type::String;
      bool hasNonEmpty         = false;
      bool allInt   = true;
      bool allFloat = true;

      for (const auto& s : rawValues) {
        std::string trimmed = s;
        Strings::trim(trimmed);
        if (trimmed.empty()) {
          continue;
        }
        hasNonEmpty = true;

        if (allInt) {
          try {
            size_t pos = 0;
            (void) std::stoi(trimmed, &pos);
            if (pos != trimmed.size()) {
              allInt = false;
            }
          } catch (...) {
            allInt = false;
          }
        }

        if (allFloat) {
          try {
            size_t pos = 0;
            float fv   = std::stof(trimmed, &pos);
            if ((pos != trimmed.size()) || !std::isfinite(fv)) {
              allFloat = false;
            }
          } catch (...) {
            allFloat = false;
          }
        }
      }

      if (hasNonEmpty) {
        if (allInt) {
          colType = DataColumn::Type::Integer;
        } else if (allFloat) {
          colType = DataColumn::Type::Float;
        }
      }

      table->addColumn(colName, colType, colUnits);
      DataColumn& col = table->getColumn(colName);
      for (const auto& s : rawValues) {
        std::string trimmed = s;
        Strings::trim(trimmed);
        if (colType == DataColumn::Type::Integer) {
          col.push_back(trimmed.empty() ? static_cast<int>(Constants::MissingData) : std::stoi(trimmed));
        } else if (colType == DataColumn::Type::Float) {
          col.push_back(trimmed.empty() ? static_cast<float>(Constants::MissingData) : std::stof(trimmed));
        } else {
          col.push_back(s);
        }
      }
    }
  } else {
    // Legacy fallback: flat <item .../> rows into string columns
    auto items = xml->getTree()->getChildren("item");
    bool schemaInitialized = false;

    for (const auto& item : items) {
      auto attributes = item.getAttrMap();
      if (!schemaInitialized) {
        for (const auto& kv : attributes) {
          table->addColumn(kv.first, DataColumn::Type::String);
        }
        schemaInitialized = true;
      }
      for (const auto& kv : attributes) {
        table->getColumn(kv.first).push_back(kv.second);
      }
    }
  }

  return table;
} // PTreeDataTable::downcastPTreeDataType
