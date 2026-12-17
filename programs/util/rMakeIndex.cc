#include "rMakeIndex.h"
#include "rOS.h"
#include "rStrings.h"
#include "rURLRecognizer.h"
#include "rIODataType.h"
#include "rDataType.h"
#include "rFactory.h"
#include "rRecordQueue.h"
#include "rConfigRecord.h"
#include "rProcessTimer.h"

#include <filesystem>
#include <fstream>
#include <vector>

using namespace rapio;

/** Initialize the dir walker */
makeIndexDirWalker::makeIndexDirWalker(const std::string& what, MakeIndex * owner, const std::string& suffix,
  MakeIndex::TimeMode timeMode)
  : myWhat(what), myOwner(owner), mySuffix(suffix), myTimeMode(timeMode), myDeepReadCount(0)
{
}

DirWalker::Action
makeIndexDirWalker::processRegularFile(const std::string& filePath, const struct stat * /*info*/)
{
  if ((myOwner != nullptr) && !myOwner->getOutputFile().empty()) {
    if (std::filesystem::path(filePath).lexically_normal() ==
      std::filesystem::path(myOwner->getOutputFile()).lexically_normal())
    {
      return DirWalker::Action::CONTINUE;
    }
  }

  // Step 1: Recognize builder and timestamp via URLRecognizer without dlopen()ing plugins
  const URLInfo recognized = URLRecognizer::recognize(filePath);

  if (!recognized.builder.empty() && Factory<IODataType>::exists(recognized.builder)) {
    std::string localFile = filePath.substr(getFileOffset());

    Time recTime = recognized.time;
    bool hasTime = false;
    std::shared_ptr<DataType> dt;

    if (myTimeMode == MakeIndex::TimeMode::Filename) {
      hasTime = recognized.hasTime;
    } else if (myTimeMode == MakeIndex::TimeMode::Auto) {
      if (recognized.hasTime) {
        hasTime = true;
      } else {
        dt = IODataType::read<DataType>(filePath, recognized.builder);
      }
    } else { // MakeIndex::TimeMode::Deep
      dt = IODataType::read<DataType>(filePath, recognized.builder);
    }

    if (dt != nullptr) {
      const Time dtTime = dt->getTime();
      if (dtTime.getSecondsSinceEpoch() > 0) {
        recTime = dtTime;
        hasTime = true;
        myDeepReadCount++;
      }
    }

    if (hasTime) {
      fLogDebug("FILE:{} has BUILDER:({})", filePath, recognized.builder);

      std::string subtree = filePath;
      Strings::removePrefix(subtree, getCurrentRoot());
      Strings::removeSuffix(subtree, localFile);
      std::vector<std::string> fields;
      Strings::splitWithoutEnds(subtree, '/', &fields);

      std::vector<std::string> params;
      params.push_back(recognized.builder);

      const bool fullMode = false; // do builder filename only
      if (fullMode) {
        params.push_back(filePath);
      } else {
        params.push_back(Constants::IndexPathReplace);
        for (const auto& field : fields) {
          params.push_back(field); // MRMS/RAPIO just append together
        }
        params.push_back(localFile);
      }

      // Extract dataType and subType from the directory fields
      // Example: /KTLX/Reflectivity/00.50/ -> dataType="KTLX_Reflectivity", subType="00.50"
      std::string dataType = "unknown";
      std::string subType  = "default";

      if (!fields.empty()) {
        if (fields.size() == 1) {
          dataType = fields[0];
        } else {
          subType  = fields.back();
          dataType = fields[0];
          for (size_t i = 1; i < fields.size() - 1; ++i) {
            dataType += "_" + fields[i];
          }
        }
      } else if (dt != nullptr) {
        const std::string& typeName = dt->getTypeName();
        if (!typeName.empty() && (typeName != "not set")) {
          dataType = typeName;
        }
        const std::string dtSubType = dt->getSubType();
        if (!dtSubType.empty()) {
          subType = dtSubType;
        }
      }

      Record rec(params, recognized.builder, recTime, dataType, subType);
      Record::theRecordQueue->addRecord(rec);
    } else {
      fLogDebug("SKIP: Can't time parse {}, ok if not data.", localFile);
    }
  }

  return DirWalker::Action::CONTINUE;
} // makeIndexDirWalker::processRegularFile

DirWalker::Action
makeIndexDirWalker::processDirectory(const std::string& dirPath, const struct stat * /*info*/)
{
  // How to tell the level of directory we are at?  Should be somewhere to add to API,
  // or we check the path?
  fLogDebug("DIR: {} {}", dirPath, getDepth());
  // printPath("Dir: ", dirPath, info);
  return DirWalker::Action::CONTINUE; // Process the root
}

void
makeIndexDirWalker::printStats()
{
  URLRecognizer::printStats();
  if (myDeepReadCount > 0) {
    fLogInfo("Resolved {} item(s) via deep file read", myDeepReadCount);
  }
}

void
MakeIndex::declareOptions(RAPIOOptions& o)
{
  o.setDescription("RAPIO/MRMS Make Index.  Any file RAPIO can currently read in will be indexed.");
  o.setAuthors("Valliappa Lakshman, Robert Toomey");

  o.optional("root", ".", "Root directory of scanning. Default is your current directory.");
  o.optional("outfile", "", "Output file for the generated index. Default output location is root directory.");
  o.optional("time", "auto", "Time extraction mode when indexing files.");
  o.addSuboption("time", "filename", "Only parse timestamps from filenames via URLRecognizer (fastest; never opens files).");
  o.addSuboption("time", "auto", "Use URLRecognizer first; if no timestamp is found, load the file via IODataType to read its internal time.");
  o.addSuboption("time", "deep", "Always load each file via IODataType and use its internal timestamp as the source of truth.");
}

void
MakeIndex::processOptions(RAPIOOptions& o)
{
  myRoot = o.getString("root");
  if (myRoot == ".") {
    myRoot = OS::getCurrentDirectory();
  }
  myOutputFile = o.getString("outfile");
  if (myOutputFile == "") {
    // Make it the root directory location + code_index.xml
    myOutputFile = myRoot + "/code_index.xml";
  }

  const std::string timeModeStr = o.getString("time");
  if (timeModeStr == "filename") {
    myTimeMode = TimeMode::Filename;
  } else if (timeModeStr == "deep") {
    myTimeMode = TimeMode::Deep;
  } else {
    myTimeMode = TimeMode::Auto;
  }

  fLogInfo("Root is {}, which will be indexlocation macro.", myRoot);
  fLogInfo("Output file is {}", myOutputFile);
  fLogInfo("Time extraction mode is {}", timeModeStr);
}

void
MakeIndex::execute()
{
  ProcessTimer timer("Generate records");
  // Make a record queue for sorting/storing records.
  // FIXME: clean up design here of record queue.  We're hacking
  // into it here at moment.  Technically the API design issue is that
  // the queue and the event stuff are in one class.
  std::shared_ptr<RecordQueue> q = std::make_shared<RecordQueue>(nullptr);

  Record::theRecordQueue = q;
  auto& myQueue = Record::theRecordQueue->getQueue();

  makeIndexDirWalker walk("INGEST", this, ".cache", myTimeMode);

  URLRecognizer::resetStats();
  walk.traverse(myRoot);
  fLogInfo("Processed {} total files.", walk.getFileCounter());
  fLogInfo("Gathered a total of {} records", myQueue.size());
  walk.printStats();

  // --------------------------------------------------------
  // Write xml output file
  //
  std::string indexPath = myRoot;
  std::ofstream ss(myOutputFile);

  if (!ss) {
    fLogSevere("Can't create/write '{}'", myOutputFile);
    return;
  }

  // ss << "<codeindex>\n";
  ss << "<codeindex";
  ss << " writer=\"rapio\"";
  ss << " date=\"" << Time::CurrentTime().getString() << "\"";
  ss << " size=\"" << myQueue.size() << "\"";
  ss << ">\n";
  while (!myQueue.empty()) {
    ss << "<item>\n";
    ConfigRecord::constructXMLString(myQueue.top(), ss, indexPath);
    myQueue.pop(); // Remove the processed record
    ss << "</item>\n";
  }
  ss << "</codeindex>\n";
  ss.close();

  fLogInfo("Wrote {}", myOutputFile);
  fLogInfo("{}", timer);
} // MakeIndex::execute

int
main(int argc, char * argv[])
{
  MakeIndex alg = MakeIndex();

  alg.executeFromArgs(argc, argv);
}
