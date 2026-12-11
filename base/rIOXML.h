#pragma once

#include <rIODataType.h>
#include <rPTreeData.h>
#include "rDataGrid.h"
#include <rBOOST.h>

BOOST_WRAP_PUSH
#include <boost/property_tree/xml_parser.hpp>
BOOST_WRAP_POP

#include <memory>

namespace rapio {
class URL;

/** Simple routines for reading/writing XML documents */
class IOXML : public IODataType {
public:

  /** Help for XML */
  virtual std::string
  getHelpString(const std::string& key) override;

  /** Special setup of XML */
  virtual void
  initialize() override;

  // READING ------------------------------------------------------------

  /** Read from a buffer as XML data */
  virtual std::shared_ptr<DataType>
  createDataTypeFromBuffer(std::vector<char>& buffer) override;

  /** Reader call back */
  virtual std::shared_ptr<DataType>
  createDataType(IOConfig& config) override;

protected:
  /** Read from a buffer to a PTreeData object  */
  static std::shared_ptr<PTreeData>
  readPTreeDataBuffer(std::vector<char>& buffer);

public:
  // WRITING ------------------------------------------------------------

  /** Encode this data type to path given format settings */
  virtual bool
  encodeDataType(std::shared_ptr<DataType> dt,
    IOConfig                               & config
  ) override;

  /** Write data type to a buffer */
  virtual size_t
  encodeDataTypeBuffer(std::shared_ptr<DataType> dt, std::vector<char>& buffer,
    IOConfig     & config
  ) override;

  /** Write property tree to a memory buffer */
  static size_t
  writePTreeDataBuffer(std::shared_ptr<PTreeData> d, std::vector<char>& buf);

  /** Serialize property tree to an XML string, optionally injecting a DOCTYPE line */
  static std::string
  serializePTreeToXML(
    std::shared_ptr<PTreeData> d,
    bool                       shouldIndent = true,
    const std::string          & doctype = "");

protected:
  /** Write property tree to URL */
  static bool
  writeURL(
    const URL                  & path,
    std::shared_ptr<PTreeData> tree,
    bool                       shouldIndent = true,
    bool                       console      = false,
    const std::string          & doctype = "");
};
}
