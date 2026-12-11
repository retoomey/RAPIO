#include "rFMLRecordNotifier.h"

#include "rOS.h"
#include "rIOIndex.h"
#include "rError.h"
#include "rFactory.h"
#include "fstream"
#include "rStrings.h"
#include "rConfigRecord.h"
#include "rIOPostProcessor.h"

#include <stdio.h>

using namespace rapio;

namespace rapio {
/** Create a new instance of FMLRecordNotifier.
 * @ingroup rapio_io
 * @brief Create a new instance of FMLRecordNotifier
 * */
class FMLRecordNotifierCreator : public RecordNotifierCreator {
public:
  std::shared_ptr<RecordNotifierType>
  create(const std::string& params) override
  {
    auto ptr = std::make_shared<FMLRecordNotifier>();

    ptr->initialize(params); // Could pass to constructor now
    return ptr;
  }

  /** Help for created objects */
  virtual std::string
  getHelpString(const std::string& /*fkey*/) override
  {
    return
      "Write fml file to directory for each new record.\n  Example: fml=/output to have ALL writers write fml records to that directory.\n  Example: fml= Write to {OutputDir}/code_index.fam for each writer's path.  So image=myimages would write to myimages/code_index.fam and netcdf=mynetcdf would write to mynetcdf/code_index.fam";
  }
};
}

void
FMLRecordNotifier::introduceSelf()
{
  // Tiny class dedicated to creating new instances, since we can have more than one
  std::shared_ptr<FMLRecordNotifierCreator> newOne = std::make_shared<FMLRecordNotifierCreator>();
  Factory<RecordNotifierCreator>::introduce("fml", newOne);
}

void
FMLRecordNotifier::initialize(const std::string& params)
{
  if (!params.empty()) {
    // Override with params as assumed directory.
    // FIXME: override path will affect ALL writers.  We could extend the parameter
    // to allow putting different writers in different places.
    myOutputDir = URL(params).getPath();
  } else {
    myOutputDir = ""; // Just to make it clear
  }
}

bool
FMLRecordNotifier::makeDirectories(const std::string& outdir, const std::string& tempdir)
{
  bool success = true;

  // Make sure directory created
  if (!OS::mkdirp(tempdir)) { // only one mkdirp since temp is subfolder
    fLogSevere("Couldn't access/create fml directory: {} so we can't notify!", tempdir);
    success = false;
  }
  if (!Strings::beginsWith(tempdir, outdir)) { // Not a subfolder
    if (!OS::mkdirp(outdir)) {
      fLogSevere("Couldn't access/create fml directory: {} so we can't notify!", outdir);
      success = false;
    }
  }
  return success;
}

FMLRecordNotifier::~FMLRecordNotifier()
{ }

void
FMLRecordNotifier::getOutputFolder(IOConfig& outputParams,
  std::string& outputDir, std::string& indexLocation)
{
  // Maybe we can cache this somehow for speed improvements
  // Typically the output directory will stay the same. Someone could
  // change the outputParams in theory

  const std::string outputinfo = outputParams.get("outputfolder");

  // We assume the outputinfo is a directory.  Override with myOutputDir if requested
  // on the notifier param line:
  outputDir = myOutputDir.empty() ? outputinfo : myOutputDir;

  auto stripTrailingSlashes = [](std::string& dir) {
      while ((dir.size() > 1) && (dir.back() == '/')) {
        dir.pop_back();
      }
    };

  stripTrailingSlashes(outputDir);

  // Now add any required subfolder to our output dir (unless an explicit .fam path was given).
  const std::string subfolder = outputParams.get("outputsubfolder");

  if (!subfolder.empty() && !Strings::endsWith(outputDir, ".fam")) {
    if (outputDir == "/") {
      outputDir += subfolder;
    } else if (outputDir.empty()) {
      outputDir = subfolder;
    } else {
      outputDir = outputDir + "/" + subfolder;
    }
    stripTrailingSlashes(outputDir);
  }

  // Ensure famDir points to the .fam directory without a trailing slash so
  // IOIndex::getIndexPath (URL::getDirName) returns the parent data root.
  std::string famDir = outputDir;

  if (!Strings::endsWith(famDir, ".fam")) {
    if (famDir.empty()) {
      famDir = "code_index.fam";
    } else if (famDir == "/") {
      famDir = "/code_index.fam";
    } else {
      famDir += "/code_index.fam";
    }
  }

  // Find the macro indexLocation from cache or create it
  // We have to check this each time because the output directory
  // can be different for each writer.  We can cache per fam path though
  auto indexPath = myIndexPaths.find(famDir);

  if (indexPath == myIndexPaths.end()) {
    indexLocation = myIndexPaths[famDir] = IOIndex::getIndexPath(famDir);
  } else {
    indexLocation = indexPath->second;
  }

  outputDir = famDir + "/"; // Write .fml files inside the .fam directory
} // FMLRecordNotifier::getOutputFolder

void
FMLRecordNotifier::writeMessage(IOConfig& outputParams, const Message& m)
{
  // Promote the message to a record, send it on it's way
  Record r(m);

  writeRecord(outputParams, r);
}

void
FMLRecordNotifier::writeRecord(IOConfig& outputParams, const Record& rec)
{
  std::string outputDir, indexLocation;

  // Calculate the output folder location .../code_index.fml
  getOutputFolder(outputParams, outputDir, indexLocation);

  // ---------------------------------------------------
  // Get the fml filename.
  // std::stringstream filename;
  // filename << rec.getIDString() << ".fml";
  std::string filename = rec.getIDString() + ".fml";

  // Write record to tmp .fml file ------------------------------
  std::string tempDir = outputDir + ".working/"; // For file 'locking'
  // const std::string tmpfilename = tempDir + filename.str();
  const std::string tmpfilename = tempDir + filename;
  std::ofstream ofp;

  ofp.open(tmpfilename.c_str());

  if (!ofp) {
    // Lazy try to make directories again...
    if (makeDirectories(outputDir, tempDir)) {
      ofp.open(tmpfilename.c_str());
    }

    if (!ofp) {
      fLogSevere("Unable to create {}", tmpfilename);
      return;
    }
  }

  // We're responsible for the meta and the item part, this
  // allows single meta for example for a large file containing
  // multiple items.  FAM just writes one
  // WDSSII breaking bad on this...plus guess XML doesn't want multiple head nodes?  Interesting
  //  ofp << "<meta>\n";
  //  ConfigRecord::constructXMLMeta(rec, ofp);
  //  ofp << "</meta>\n";

  ofp << "<item>\n";
  ConfigRecord::constructXMLString(rec, ofp, indexLocation);
  ofp << "</item>\n";
  ofp.close();
  // End write record to tmp .fml file --------------------------

  const std::string outfilename = outputDir + filename;

  // Construct a clean set of keys for the IOPostProcessor.
  // We explicitly avoid passing outputParams so the .fml file isn't
  // accidentally compressed if the parent data file requested compression.
  IOConfig fmlKeys;

  fmlKeys.set("filename", outfilename);

  // Map 'postfml' to 'postwrite' so the pipeline recognizes it
  // and properly assigns the LDMInsertStep or SafeCommandStep.
  fmlKeys.set("postwrite", outputParams.get("postfml"));

  IOPostProcessor postProcessor;

  postProcessor.buildPipeline(fmlKeys);

  // run() executes the AtomicRenameStep followed by the post-command step
  if (!postProcessor.run(tmpfilename, fmlKeys)) {
    fLogSevere("Pipeline failed for .fml file {} to final location {}", tmpfilename, outfilename);
  }
} // FMLRecordNotifier::writeRecord
