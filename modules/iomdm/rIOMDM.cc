#include "rIOMDM.h"
#include "rMDMFileReader.h"
#include <rIOURL.h>

using namespace rapio;

extern "C" {
void *
createRAPIOIO(void)
{
  auto * z = new IOMDM();

  z->initialize();
  return reinterpret_cast<void *>(z);
}
}

IOMDM::IOMDM()
{ }

IOMDM::~IOMDM()
{ }

std::string
IOMDM::getHelpString(const std::string&)
{
  return "Reader for NEXRAD ORPG Model Data Message (MDM / Message 29) files:\n"
         "  Reads static MDM files from disk (via IOURL) or in-memory byte buffers,\n"
         "  decoding LDM/BZIP2/XDR RPGP_ext_data_t payloads into RAPIO DataGrids.\n"
         "  Optional IOConfig keys: variable/type (filter field), radar/site (override site ID).";
}

void
IOMDM::initialize()
{ }

std::shared_ptr<DataType>
IOMDM::createDataType(IOConfig& config)
{
  URL         url(config.getParamURL());
  std::string path = url.getPath();

  if (path.empty()) {
    path = config.get("path", config.get("file", ""));
    url  = URL(path);
  }

  MDMFileReader reader;

  return reader.readFile(url.toString(), config);
}

std::shared_ptr<DataType>
IOMDM::createDataTypeFromBuffer(std::vector<char>& buffer)
{
  IOConfig      config;
  MDMFileReader reader;

  return reader.readFromBuffer(buffer, config);
}
