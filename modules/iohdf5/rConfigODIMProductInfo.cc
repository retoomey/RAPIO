#include "rConfigODIMProductInfo.h"

#include <mutex>

using namespace rapio;

const std::string ConfigODIMProductInfo::ConfigODIMProductInfoXML = "misc/odimProdInfo.xml";
bool ConfigODIMProductInfo::myReadSettings = false;
std::map<std::string, ODIMProductInfo> ConfigODIMProductInfo::myProductInfos;

void
ConfigODIMProductInfo::loadSettings()
{
  static std::once_flag s_loadOnce;

  std::call_once(s_loadOnce, []() {
    auto doc = Config::huntXML(ConfigODIMProductInfoXML);

    try{
      myReadSettings = true;
      size_t count   = 0;
      if (doc != nullptr) {
        auto tree = doc->getTree();
        auto ODIM = tree->getChildOptional("odimProdInfo");
        if (ODIM != nullptr) {
          auto infos = ODIM->getChildren("prodInfo");
          for (const auto& r: infos) {
            // Snag attributes
            const auto prodName = r.getAttr("prodName", std::string(""));
            const auto type     = r.getAttr("type", std::string(""));
            const auto unit     = r.getAttr("unit", std::string(""));
            const auto colorMap = r.getAttr("colorMap", std::string(""));
            if (prodName.empty() || type.empty()) {
              fLogSevere("Skipping malformed <prodInfo> entry in {} (prodName='{}', type='{}')",
              ConfigODIMProductInfoXML, prodName, type);
              continue;
            }
            myProductInfos[prodName] = ODIMProductInfo(prodName, type, unit, colorMap);
            count++;
          }
        }
      } else {
        fLogInfo("No {} found, ODIM products will use default settings", ConfigODIMProductInfoXML);
      }
      fLogInfo("Read {} product infos from {}", count, ConfigODIMProductInfoXML);
    }catch (const std::exception& e) {
      fLogSevere("Error parsing XML from {}: {}", ConfigODIMProductInfoXML, e.what());
    }
  });
} // ConfigODIMProductInfo::loadSettings

ODIMProductInfo
ConfigODIMProductInfo::getProductInfo(const std::string& name)
{
  loadSettings();
  auto it = myProductInfos.find(name);

  if (it != myProductInfos.end()) {
    return it->second;
  }
  fLogInfo("ODIM_H5 data type '{}' not defined in {}; using defaults", name, ConfigODIMProductInfoXML);
  return ODIMProductInfo(name, name, "dimensionless", "Unknown");
}
