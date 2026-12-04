#pragma once

#include <rFAMWatcher.h>
#include <rRecord.h>

#include <functional>
#include <string>
#include <string_view>

namespace rapio {
/**
 * The Index class is a database of metadata records for
 * various input files. The job of an index is to
 * create Records and push them into the job queue.
 *
 * @author Robert Toomey
 */
class IndexType : public IOListener {
public:

  typedef std::vector<std::string> selections_t;
  using RecordCallback = std::function<void (const Record&)>;

  /** Construct an index */
  IndexType();

  /** Destroy an index */
  virtual
  ~IndexType();

  /** Help function */
  virtual std::string
  getHelpString(const std::string& /*fkey*/){ return ""; }

  /** Every subclass should implement this method as a way to
   *  create a brand-new object.  */
  virtual std::shared_ptr<IndexType>
  createIndexType(
    const std::string  & protocol,
    const std::string  & params,
    const TimeDuration & maximumHistory) = 0;

  /** Handle initial read of data and posting ofrecords. */
  virtual bool
  initialRead(bool realtime, bool archive) = 0;

  /** Disconnect any active watchers before destruction or reconnect. */
  virtual void
  disconnect(){ }

  /** Set optional callback to receive emitted records instead of global RecordQueue. */
  void
  setRecordCallback(RecordCallback cb)
  {
    myRecordCallback = std::move(cb);
  }

  /** Set logical source name for this index. */
  void
  setName(std::string_view name)
  {
    myName = name;
  }

  /** Get logical source name for this index. */
  const std::string&
  getName() const
  {
    return myName;
  }

  /** Get the index label used to mark new records */
  size_t
  getIndexLabel() const
  {
    return myIndexLabel;
  }

  /** Set the index label used to mark new records */
  void
  setIndexLabel(size_t l)
  {
    myIndexLabel = l;
  }

  /**
   * Forms the key to which the given selection criteria would be
   * mapped. Uses only the criteria in the range [offset1,offset2)
   * (the second not inclusive).
   *
   * @param sel the selection criteria
   * @param begin [optional] which criteria to use. By default, start
   * at zero (use all).
   * @param end the last index of search.
   */
  virtual std::string
  formKey(const selections_t& sel,
    size_t                  begin = 0,
    size_t                  end   = ~0) const;

  /**
   * Users will normally create a subclass of Index, such
   * as XMLIndex, etc.
   */
  IndexType(
    const TimeDuration & maximumHistory);

  /** @return the maximum history maintained by this index.  */
  const TimeDuration&
  getMaximumHistory() const
  {
    return (myAgeOffInterval);
  }

protected:

  /** Emit a discovered record either to the registered callback or Record::theRecordQueue. */
  void
  emitRecord(Record& rec);

  /** How long to keep back history, if any */
  TimeDuration myAgeOffInterval;

  /** Our index label used to mark records */
  size_t myIndexLabel = 0;

  /** Logical name of this index/source */
  std::string myName;

  /** Optional direct record callback */
  RecordCallback myRecordCallback;
};
}
