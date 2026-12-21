#include "rIODataType.h"

#include "rConfigIODataType.h"
#include "rColorTerm.h"
#include "rFactory.h"
#include "rURLRecognizer.h"
#include "rDataType.h"
#include "rMultiDataType.h"
#include "rStrings.h"
#include "rDataFilter.h"
#include "rIOPostProcessor.h"
#include "rOS.h"

using namespace rapio;

std::string
IODataType::introduceHelp()
{
  std::string help;

  help +=
    "Default is netcdf output folder, or the same as netcdf=/path.  Multiple writers with multiple or same folders can be chained.  For example, image=folder1 gdal=folder2.";
  help +=
    "  The key= part is the builder, these are typically in metadata files (index, fml) as the first part of the <params> section.";
  help += "  Some builders are static, some are dynamically loaded from rapiosettings.xml on demand.\n";
  help += ColorTerm::blue() + "Static built-in builders:" + ColorTerm::reset() + "\n";
  auto full = Factory<IODataType>::getAll();

  for (auto a:full) {
    help += " " + ColorTerm::red() + a.first + ColorTerm::reset() + " : " + a.second->getHelpString(a.first) + "\n";
    // shouldn't be null, rightmyList.push_back(ele.second);
  }
  help += ColorTerm::blue() + "Dynamic loaded builders:" + ColorTerm::blue() + "\n";
  // We're fully loading now...but that's ok help dies afterwards
  auto fulld = Factory<IODataType>::getAllDynamic();

  for (auto ele:fulld) {
    auto& f = ele.second;
    help += ColorTerm::red() + " ";
    for (auto& s:f.alias) {
      help += s + " ";
    }
    help += ColorTerm::reset() + " : ";
    if (f.stored == nullptr) {
      help += " couldn't find/load this module!!!";
    } else {
      help += f.stored->getHelpString("");
    }
    help += "\n";
  }
  return help;
} // IODataType::introduceHelp

void
IODataType::introduce(const std::string & name,
  std::shared_ptr<IOSpecializer>        new_subclass)
{
  mySpecializers[name] = new_subclass;
}

std::shared_ptr<IOSpecializer>
IODataType::getIOSpecializer(const std::string& name)
{
  auto it = mySpecializers.find(name);

  return (it != mySpecializers.end()) ? it->second : nullptr;
}

// -----------------------------------------------------------------------------------------
// Reader stuff
//

std::shared_ptr<IODataType>
IODataType::getFactory(std::string& factory, const std::string& path, std::shared_ptr<DataType> dt)
{
  // 1. Use URLRecognizer for empty factory or alias lookup
  if (factory.empty()) {
    std::string recognized = URLRecognizer::recognizeBuilder(path);
    if (!recognized.empty()) {
      factory = recognized;
    }
  } else {
    std::string alias = URLRecognizer::recognizeBuilder(factory);
    if (!alias.empty()) {
      if (factory != alias) {
        fLogInfo("Mapping builder '{}' to '{}' from configuration.", factory, alias);
      }
      factory = alias;
    }
  }

  // 2. If still no factory, and the datatype exists, try to use the read factory for output
  if (factory.empty()) {
    if (dt != nullptr) {
      const auto rf = dt->getReadFactory();
      if (rf != "default") {
        factory = rf; // Not default, use it (assumes readers can write)
      }
    }
  }

  // 3. If STILL empty, try the suffix as a factory...might get lucky
  if (factory.empty() && !path.empty()) {
    factory = OS::getRootFileExtension(path);
    if (!factory.empty()) {
      fLogSevere("Using file suffix '{}' as builder guess, might put this in configuration file", factory);
    }
  }

  Strings::toLower(factory);
  return Factory<IODataType>::get(factory, "IODataType:" + factory);
} // IODataType::getFactory

namespace {
// Check the read factory was set by a submodule, if not use that module by default
// So basically reading xml means we also write it using xml if no other factory provided.
// Reading netcdf typically writes as netcdf as well, etc.
// A module would set this to another module for example if it reads something
// and wants another writer like netcdf by default
void
checkReadFactorySet(std::shared_ptr<DataType> dt, const std::string& builtBy)
{
  if (dt != nullptr) {
    std::string f = dt->getReadFactory();
    if (f == "default") { // Only if module didn't explicitly set it...
      f = builtBy;
      // Migrating Old W2ALGS to general XML:
      if (f == "w2algs") { f = "xml"; }
      dt->setReadFactory(f);
    }
  }
}
}

std::shared_ptr<DataType>
IODataType::readBufferImp(std::vector<char>& buffer, const std::string& factory)
{
  std::string f = factory;
  auto builder  = getFactory(f, "", nullptr);

  if (builder != nullptr) {
    // Create DataType and remember factory
    std::shared_ptr<DataType> dt = builder->createDataTypeFromBuffer(buffer);
    checkReadFactorySet(dt, f);
    return dt;
  } else {
    fLogSevere("No builder IO module loaded for type '{}'", f);
  }
  return nullptr;
}

std::shared_ptr<DataType>
IODataType::readDataType(const std::string& factoryparams, const std::string& factory)
{
  std::string f = factory;
  auto builder  = getFactory(f, factoryparams, nullptr);

  if (builder != nullptr) {
    // Create DataType and remember factory
    IOConfig config;
    config.setParams(factoryparams);
    std::shared_ptr<DataType> dt = builder->createDataType(config);
    checkReadFactorySet(dt, f);
    return dt;
  } else {
    fLogSevere("No builder IO module loaded for type '{}'", f);
  }
  return nullptr;
}

std::shared_ptr<DataType>
IODataType::readDataType(const std::string& factory, IOConfig& config)
{
  std::string f = factory;
  auto builder  = getFactory(f, config.getParamURL().toString(), nullptr);

  if (builder != nullptr) {
    std::shared_ptr<DataType> dt = builder->createDataType(config);
    checkReadFactorySet(dt, f);
    return dt;
  } else {
    fLogSevere("No builder IO module loaded for type '{}'", f);
  }
  return nullptr;
}

// -----------------------------------------------------------------------------------------
// Writer stuff
//

bool
IODataType::write1(std::shared_ptr<DataType> dt,
  const std::string                          & outputinfo,
  std::vector<Record>                        & records,
  std::string                                & factory,
  IOConfig                                   & outputParams)
{
  bool success  = false;
  std::string f = factory; // either passed in, or blank or suffix guess stuff.
  auto encoder  = getFactory(f, outputinfo, dt);

  if (encoder == nullptr) {
    fLogSevere("Unable to write DataType using unknown factory '{}'", f);
  } else {
    success = encoder->writeout(dt, outputinfo, records, f, outputParams);
  }
  return success;
}

bool
IODataType::write(std::shared_ptr<DataType> dt,
  const std::string                         & outputinfo,
  std::vector<Record>                       & records,
  const std::string                         & factory,
  IOConfig                                  & outputParams)
{
  auto success  = false;
  std::string f = factory; // either passed in, or blank or suffix guess stuff.

  // MultiDataTypes hold multiple DataTypes, each needing to write
  auto m = std::dynamic_pointer_cast<MultiDataType>(dt);

  if (m) {
    const bool groupedWrite = m->getSendToWriterAsGroup();

    if (!groupedWrite) {
      // Break it up and pass each DataType by itself.
      // Handle each data type stored.  It's assuming writing parameters,
      // etc. match for each thing in the group.
      const size_t s = m->size();
      for (size_t i = 0; i < s; ++i) {
        auto child = m->getDataType(i);
        if (!child) {
          continue;
        }
        IOConfig itemParams = outputParams;
        success |= write(child, outputinfo, records, f, itemParams);
      }
      fLogInfo("MultiDataType attempted to write {} DataTypes", s);
      return success;
    }
  }

  success = write1(dt, outputinfo, records, f, outputParams);
  return success;
} // IODataType::write

void
IODataType::handleCommandParam(const std::string& command,
  IOConfig                                      &outputParams)
{
  // The default is factory=outputfolder.  Python for example splits
  // the command param into script,outputfolder
  outputParams.set("outputfolder", command);
}

bool
IODataType::writeout(std::shared_ptr<DataType> dt,
  const std::string                            & outputinfo,
  std::vector<Record>                          & records,
  const std::string                            & knownfactory,
  IOConfig                                     & outputParams)
{
  // Add any output fields not explicitly set by caller
  // Basically outputParams overrides settings from rapiosettings.xml
  // I think this design is simplier in long run.
  std::shared_ptr<PTreeNode> dfs = ConfigIODataType::getSettings(knownfactory);

  if (dfs != nullptr) {
    try{
      auto output = dfs->getChild("output");
      auto map    = output.getAttrMap();
      for (auto& x:map) {
        if (!outputParams.has(x.first)) {
          outputParams.set(x.first, x.second);
        }
      }
    }catch (const std::exception& e) {
      // it's ok, use the passed params
    }
  }

  if (!outputParams.get("console").empty()) {
    return encodeDataType(dt, outputParams);
  }

  // Parse the command line options, such as
  // PYTHON=folder,scriptname or
  // NETCDF=folder
  // Note: This means currently output folder/factory is always forced by command line
  std::string folder = outputParams.get("outputfolder"); // if not empty set by caller (override)

  if (folder.empty()) {
    handleCommandParam(outputinfo, outputParams);
  }
  folder = outputParams.get("outputfolder");
  const std::string subfolder = outputParams.get("outputsubfolder");

  if (!subfolder.empty()) {
    folder = folder + "/" + subfolder;
  }

  // New idea, file path mode for generalizing.  I want to expand for 'other' paths like S3
  // The code for ensuring directory need to not use with S3 obviously
  std::string filePathMode = outputParams.get("filepathmode");
  URL aURL;
  bool directFile;
  bool ensureDir = false;

  if (filePathMode == "datatype") { // default datatype tree pathing
    std::string prefix = outputParams.get("fileprefix");
    aURL       = dt->generateFileName(folder, prefix);
    ensureDir  = true;
    directFile = false;
  } else if (filePathMode == "direct") {
    // Write a direct file name (folder here assumed to the the actual full file path)
    aURL       = URL(folder);
    ensureDir  = true;
    directFile = true;
  } else {
    fLogSevere("Unrecognized file pathing mode: '{}', cannot write output", filePathMode);
    return false;
  }

  // For local files we need directory tree for writing
  if (ensureDir) {
    std::string dirpath = aURL.getDirName();
    if (!OS::ensureDirectory(dirpath)) {
      fLogSevere("Cannot create output directory: '{}', cannot write output", dirpath);
      return false;
    }
  }

  // Here we go right?  Chicken egg issue with suffix I think...
  outputParams.set("filename", aURL.toString()); // base filename.  Writer determines ending unless directFile right?

  // FIXME: direct files vs generated..bleh. One has suffix, one doesn't
  // I still need to 'fix' this I think
  outputParams.set("directfile", directFile ? "true" : "false"); // don't like this right now it's a suffix flag

  // Set the suffix to the end of file name (allows modules to 'switch' based
  // on filenames, say ioimage that can do png, jpg, etc. or ioyaml that can do .yml, .json
  // Only set if caller didn't explicitly choose/set it.
  if (outputParams.get("suffix").empty()) {
    std::string ext = aURL.getSuffixLC();
    if (!ext.empty()) {
      outputParams.set("suffix", ext);
    }
  }

  // Pass map to children.  Note: children can use the map to reply back to caller as well
  bool success = encodeDataType(dt, outputParams);

  // Generate a notification record on successful write of output file
  if (success) {
    const std::string finalFile = outputParams.get("filename");
    if (!finalFile.empty()) {
      // FIXME: ok so we could not create record in first place if not wanted, right?
      // IODataType::generateRecord(dt, finalFile, knownfactory, records);
      dt->generateRecord(finalFile, knownfactory, records);
    }
  }

  return success;
} // IODataType::writeout

bool
IODataType::write(std::shared_ptr<DataType> dt, const std::string& outputinfo, const std::string& factory)
{
  // Called to directly write single file by system to xml/json/txt, this is writing
  // without notification, etc.
  std::vector<Record> blackHole;
  IOConfig outputParams;

  outputParams.set("filepathmode", "direct");

  return write(dt, outputinfo, blackHole, factory, outputParams); // Default write single file
}

size_t
IODataType::writeBuffer(std::shared_ptr<DataType> dt,
  std::vector<char>                               & buffer,
  IOConfig                                        & keys,
  const std::string                               & factory)
{
  // 1. Get the factory for this output
  std::string f = factory;
  auto encoder  = getFactory(f, "", dt);

  if (encoder == nullptr) { return 0; }
  // 2. Output file and generate records
  return (encoder->encodeDataTypeBuffer(dt, buffer, keys));
}

bool
IODataType::resolveFileName(
  IOConfig          & keys,
  const std::string & suffixDefault,
  const std::string & tempDefault,
  std::string       & writeOut)
{
  // Get suffix from suggested by writer, or forced from settings
  std::string suffix = keys.get("suffix");

  if (suffix.empty()) {
    suffix = suffixDefault;
  }

  // Get filename from settings
  std::string filename = keys.get("filename");

  if (filename.empty()) {
    fLogSevere("Need a filename to output");
    return false;
  }

  // If not a direct file, it's generated so we need to add suffix
  if (keys.get("directfile") == "false") {
    keys.set("filename", filename + "." + suffix);
  }

  // Use temporary file to do first write
  writeOut = OS::getUniqueTemporaryFile(tempDefault);
  // Some writers like ioimage, need the file suffix to output the correct
  // data format such as 'png'
  writeOut = writeOut + "." + suffix;

  return true;
}

void
IODataType::showFileInfo(const std::string& prefix, const IOConfig& config, const std::string& extra)
{
  // FIXME: OS/Strings could do this more generically with booleans
  // Optionally show the filesize
  std::string out = prefix;

  if (!config.get("showfilesize").empty()) {
    out += "(" + Strings::formatBytes(OS::getFileSize(config.get("filename"))) + ") ";
  }

  // And show the final filename (which now inherently includes .gz if compressed)
  out += config.get("filename");
  out += extra;

  fLogInfo("{}", out);
}

bool
IODataType::postWriteProcess(
  const std::string & outfile,
  IOConfig          & keys)
{
  // The 'outfile' parameter here is the temporary file the module just wrote to.
  // keys["filename"] holds the intended final destination.
  // Pass onto the post processor pipeline to handle

  IOPostProcessor postProcessor;

  postProcessor.buildPipeline(keys);

  return postProcessor.run(outfile, keys);
} // IODataType::postWriteProcess

void
IODataType::iPathParse(const std::string& ipath, std::string& aFileName, std::string& aBuilder)
{
  // Ok we're gonna allow explicit builder specification so
  // 1. file=netcdf:/pathtonetcdf or
  // 2. file=stuff.netcdf(.gz) and we pull the suffix off
  // Well we handle the post = part.  Basically split off an explicit builder "builder:"

  // ----------------------------------------------
  // 1. Check for leading builder:path (e.g. ar2v:webexample/file or netcdf:http://...)
  bool splitWorked        = false;
  const size_t firstSlash = ipath.find_first_of("/\\");
  const size_t firstColon = ipath.find(':');

  if ((firstColon != std::string::npos) &&
    (firstColon > 0) &&
    ((firstSlash == std::string::npos) || (firstColon < firstSlash)))
  {
    const bool isUrlScheme =
      (firstColon + 2 < ipath.size() && ipath[firstColon + 1] == '/' && ipath[firstColon + 2] == '/');
    if (!isUrlScheme) {
      aBuilder    = ipath.substr(0, firstColon);
      aFileName   = ipath.substr(firstColon + 1);
      splitWorked = true;
    }
  }

  // 1.b Also handle /folder/path/builder:file form
  if (!splitWorked) {
    std::string prefix, localFilename;
    const size_t found = ipath.find_last_of("/\\");

    if (found != std::string::npos) {
      localFilename = ipath.substr(found + 1);
      prefix        = ipath.substr(0, found) + '/';
    } else {
      localFilename = ipath;
    }

    std::vector<std::string> twoStrings;
    if (Strings::splitOnFirst(localFilename, ":", twoStrings) && (twoStrings.size() > 1)) {
      if ((twoStrings[0] != "http") && (twoStrings[0] != "https")) {
        aBuilder    = twoStrings[0];
        aFileName   = prefix + twoStrings[1];
        splitWorked = true;
      }
    }
  }

  // ----------------------------------------------
  // 2. Recognize from filename / extension via URLRecognizer
  if (!splitWorked) {
    aFileName = ipath;
    aBuilder  = URLRecognizer::recognizeBuilder(ipath);
    if (aBuilder.empty()) {
      aBuilder = OS::getRootFileExtension(ipath);
    }
    if (aBuilder.empty()) {
      fLogInfo("No suffix or given builder for '{}', will try netcdf.", ipath);
      aBuilder = "netcdf";
    }
  }
} // IODataType::iPathParse
