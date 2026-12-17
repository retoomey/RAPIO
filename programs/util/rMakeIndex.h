#pragma once

#include <rRAPIOProgram.h>
#include <rDirWalker.h>

namespace rapio {

/*
 * Yet another make index.
 *
 * This will scan directories and create a code_index.xml
 * metadata that can be used to feed algorithms in archive
 * mode.
 *
 * @author Valliappa Lakshman
 * @author Robert Toomey
 **/
class MakeIndex : public RAPIOProgram {
public:

  /** Time extraction mode when scanning files */
  enum class TimeMode {
    Filename,
    Auto,
    Deep
  };

  /** Create */
  MakeIndex() : myTimeMode(TimeMode::Auto){ }

  /** Get configured output index file path */
  const std::string&
  getOutputFile() const { return myOutputFile; }

  /** Declare all algorithm options */
  virtual void
  declareOptions(RAPIOOptions& o) override;

  /** Process all algorithm options */
  virtual void
  processOptions(RAPIOOptions& o) override;

  /** Execute */
  virtual void
  execute() override;

protected:

  /** Root directory of our scanning for index creation */
  std::string myRoot;

  /** Output file name, typically code_index.xml */
  std::string myOutputFile;

  /** Time extraction mode */
  TimeMode myTimeMode;
};

class makeIndexDirWalker : public DirWalker
{
public:
  /** Create dir walker helper */
  makeIndexDirWalker(const std::string& what, MakeIndex * owner, const std::string& suffix,
    MakeIndex::TimeMode timeMode = MakeIndex::TimeMode::Auto);

  /** Process a regular file */
  virtual Action
  processRegularFile(const std::string& filePath, const struct stat * info) override;

  /** Process a directory */
  virtual Action
  processDirectory(const std::string& dirPath, const struct stat * info) override;

  /** Print final stats */
  void
  printStats();

protected:

  /** The action we take on a file */
  std::string myWhat;

  /** The roster that wants us */
  MakeIndex * myOwner;

  /** The suffix we are hunting such as ".cache" or ".mask" */
  std::string mySuffix;

  /** Time extraction mode */
  MakeIndex::TimeMode myTimeMode;

  /** Number of files resolved via deep file read */
  size_t myDeepReadCount;
};
}
