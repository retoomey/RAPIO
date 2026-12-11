#include "rIOXML.h"

#include "rFactory.h"
#include "rStrings.h"
#include "rError.h"
#include "rIOURL.h"
#include "rOS.h"
#include "rBOOST.h"

// Default built in DataType support
#include "rDataTable.h"
#include <fstream>

using namespace rapio;

std::string
IOXML::getHelpString(const std::string & key)
{
  std::string help;

  if (key == "W2ALGS") {
    help = "alias of XML builder for MRMS algorithms and records.\n";
  } else {
    help = "builder for reading XML formatted data.\n";
  }
  return help;
}

void
IOXML::initialize()
{
  // PTreeDataTable::introduceSelf(this);
  std::shared_ptr<IOSpecializer> d = std::make_shared<PTreeDataTable>();

  this->introduce("datatable", d);
}

std::shared_ptr<DataType>
IOXML::createDataTypeFromBuffer(std::vector<char>& buffer)
{
  std::shared_ptr<PTreeData> xml = readPTreeDataBuffer(buffer);

  if (xml) {
    try {
      auto firsttag = xml->getTree()->getFirstChildName();
      auto fmt      = getIOSpecializer(firsttag);
      std::shared_ptr<PTreeDataSpecializer> pFmt =
        std::dynamic_pointer_cast<PTreeDataSpecializer>(fmt);
      if (pFmt != nullptr) {
        IOConfig emptyConfig;
        return pFmt->downcastPTreeDataType(emptyConfig, xml);
      }
    } catch (const std::exception& e) {
      fLogSevere("Failure specializing PTreeData from buffer: {}", e.what());
    }
  }
  return xml;
}

size_t
IOXML::encodeDataTypeBuffer(std::shared_ptr<DataType> dt, std::vector<char>& buffer,
  IOConfig   &
)
{
  if (auto table = std::dynamic_pointer_cast<DataTable>(dt)) {
    auto ptree = PTreeDataTable::toPTreeData(table);
    if (ptree) {
      std::string out = serializePTreeToXML(ptree, true, "<!DOCTYPE datatable>");
      buffer.assign(out.begin(), out.end());
      if (!buffer.empty() && (buffer.back() != 0)) {
        buffer.push_back('\0');
      }
      return buffer.size();
    }
    return 0;
  }

  std::shared_ptr<PTreeData> ptree = std::dynamic_pointer_cast<PTreeData>(dt);

  if (ptree) {
    return (writePTreeDataBuffer(ptree, buffer));
  } else {
    fLogSevere("NOT A PTREE, FAILED TO WRITE");
  }
  return 0;
}

std::shared_ptr<PTreeData>
IOXML::readPTreeDataBuffer(std::vector<char>& buffer)
{
  if (buffer.empty()) {
    return nullptr;
  }
  try{
    std::shared_ptr<PTreeData> d = std::make_shared<PTreeData>();
    auto& n = d->getTree()->node;
    // To keep sizes correct, only add a 0 iff there isn't one there already
    if (buffer.back() != 0) {
      buffer.push_back('\0');
    }

    std::istringstream is(buffer.data());
    // Need to trim white space, or when we write we gets tons of blank lines.
    // Bug in boost or rapidxml I think.
    boost::property_tree::read_xml(is, n, boost::property_tree::xml_parser::trim_whitespace);
    return d;
  }catch (const std::exception& e) { // pt::xml_parser::xml_parser_error
    // We catch all to recover
    fLogSevere("Exception reading XML data...{} ignoring", e.what());
  }
  return nullptr;
}

/** Read call */
std::shared_ptr<DataType>
IOXML::createDataType(IOConfig& config)
{
  // We only read from file/url
  const URL url(config.getParamURL());

  std::vector<char> buf;

  if (IOURL::read(url, buf) > 0) {
    std::shared_ptr<PTreeData> xml = readPTreeDataBuffer(buf);
    if (xml) {
      // Specialize by passing original PTreeData datatype to the specializer
      // that will create the datatype such a DataTable or ColorMap, etc.
      try{
        auto firsttag = xml->getTree()->getFirstChildName();
        auto fmt      = getIOSpecializer(firsttag);
        std::shared_ptr<PTreeDataSpecializer> pFmt = // allowed on nullptr fmt
          std::dynamic_pointer_cast<PTreeDataSpecializer>(fmt);
        if (pFmt != nullptr) {
          return (pFmt->downcastPTreeDataType(config, xml));
        }
      }catch (const std::exception& e)
      {
        fLogSevere("Failure specializing PTreeData at {}.  Class is generalized to PTreeData.", url.toString());
      }

      return xml; // unspecialized but usuable
    }
  }

  fLogSevere("Unable to create XML from {}", url.toString());
  return nullptr;
} // IOXML::createDataType

size_t
IOXML::writePTreeDataBuffer(std::shared_ptr<PTreeData> d, std::vector<char>& buf)
{
  // We know that PTree hides a boost node...
  const auto& n = d->getTree()->node;

  std::stringstream ss;

  boost::property_tree::xml_parser::write_xml(ss, n);
  std::string out = ss.str();

  buf = std::vector<char>(out.begin(), out.end());
  // To keep sizes correct, only add a 0 iff there isn't one there already
  if ((buf.size() > 0) && (buf[buf.size() - 1] != 0)) {
    buf.push_back('\0');
  }
  return buf.size();
}

std::string
IOXML::serializePTreeToXML(
  std::shared_ptr<PTreeData> d,
  bool                       shouldIndent,
  const std::string          & doctype)
{
  const auto& n = d->getTree()->node;
  auto settings = boost::property_tree::xml_writer_make_settings<std::string>(' ', shouldIndent ? 1 : 0);
  std::stringstream ss;

  boost::property_tree::write_xml(ss, n, settings);
  std::string out = ss.str();

  if (!doctype.empty()) {
    size_t declEnd = out.find("?>");
    if (declEnd != std::string::npos) {
      size_t insertPos = declEnd + 2;
      if ((insertPos < out.size()) && (out[insertPos] == '\n')) {
        ++insertPos;
      }
      out.insert(insertPos, doctype + "\n");
    } else {
      out.insert(0, doctype + "\n");
    }
  }
  return out;
}

bool
IOXML::writeURL(
  const URL                  & path,
  std::shared_ptr<PTreeData> tree,
  bool                       shouldIndent,
  bool                       console,
  const std::string          & doctype)
{
  // We know that PTree hides a boost node...
  const auto& n = tree->getTree()->node;

  // Formatting for humans
  auto settings = boost::property_tree::xml_writer_make_settings<std::string>(' ', shouldIndent ? 1 : 0);

  // .xml means to console (can we pass this in)
  std::string base = path.getBaseName();

  Strings::toLower(base);
  console = base == ".xml";

  if (!doctype.empty()) {
    std::string out = serializePTreeToXML(tree, shouldIndent, doctype);
    if (console) {
      std::cout << out;
      return true;
    }
    if (path.isLocal()) {
      std::ofstream ofs(path.toString(), std::ios::binary);
      if (!ofs) {
        fLogSevere("Can't open local file for writing XML at {}", path.toString());
        return false;
      }
      ofs.write(out.data(), static_cast<std::streamsize>(out.size()));
      return ofs.good();
    }
    fLogSevere("Can't write to a remote URL at {}", path.toString());
    return false;
  }

  if (console) {
    boost::property_tree::write_xml(std::cout, n, settings);
  } else {
    if (path.isLocal()) {
      boost::property_tree::write_xml(path.toString(), n, std::locale(), settings);
    } else {
      fLogSevere("Can't write to a remote URL at {}", path.toString());
      return false;
    }
  }
  return true;
} // IOXML::writeURL

bool
IOXML::encodeDataType(std::shared_ptr<DataType> dt,
  IOConfig                                      & keys
)
{
  // Get settings
  const bool indent = (keys.get("indent") == "true");

  // ----------------------------------------------------------
  // Get the filename we should write to
  std::string filename;

  if (!resolveFileName(keys, "xml", "xml-", filename)) {
    return false;
  }

  // ----------------------------------------------------------
  // Write XML
  bool successful = false;

  try{
    if (auto table = std::dynamic_pointer_cast<DataTable>(dt)) {
      table->preWrite(keys);
      auto ptree = PTreeDataTable::toPTreeData(table);
      if (ptree != nullptr) {
        successful = writeURL(filename, ptree, true, false, "<!DOCTYPE datatable>");
      }
      table->postWrite(keys);
    } else if (std::shared_ptr<PTreeData> xml = std::dynamic_pointer_cast<PTreeData>(dt)) {
      xml->preWrite(keys); // maybe needed, shouldn't hurt
      successful = writeURL(filename, xml, true, false);
      xml->postWrite(keys);
    }
  }catch (std::exception& e) {
    fLogSevere("XML create error: {} {}", filename, e.what());
  }

  // ----------------------------------------------------------
  // Post processing such as extra compression, ldm, etc.
  if (successful) {
    successful = postWriteProcess(filename, keys);
  }

  // Standard output
  if (successful) {
    std::stringstream s; // FIXME: we have fmt now
    s << " (indent:" << indent << ")";
    showFileInfo("XML writer: ", keys, s.str());
  }

  return successful;
} // IOXML::encodeDataType
