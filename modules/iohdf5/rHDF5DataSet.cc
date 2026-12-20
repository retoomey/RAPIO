// Local Libraries
#include "rHDF5DataSet.h"

// RAPIO Libraries

// 3rd Party Libraries
#include <hdf5.h>

// System Libraries
#include <string>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace hdflib
{
namespace
{
bool
validateSpaceBufferSize(hid_t spaceId, size_t bufSize)
{
  const hssize_t selPoints = H5Sget_select_npoints(spaceId);

  if (selPoints < 0) {
    return false;
  }
  if (selPoints == 0) {
    return true;
  }
  const hssize_t extentPoints = H5Sget_simple_extent_npoints(spaceId);

  return (extentPoints >= 0) && (bufSize >= static_cast<size_t>(extentPoints));
}

bool
validateReadBufferSize(hid_t dsetId, size_t bufSize, size_t elemSize,
  hid_t nativeDataType, hid_t nativeSpace, hid_t fileSpace)
{
  if ((dsetId < 0) || (nativeDataType < 0)) {
    return false;
  }
  const size_t typeSize = H5Tget_size(nativeDataType);

  if ((typeSize == 0) || (typeSize > elemSize)) {
    return false;
  }
  if (nativeSpace != H5S_ALL) {
    return validateSpaceBufferSize(nativeSpace, bufSize);
  }
  if (fileSpace != H5S_ALL) {
    return validateSpaceBufferSize(fileSpace, bufSize);
  }
  hid_t spaceId = H5Dget_space(dsetId);

  if (spaceId < 0) {
    return false;
  }
  const hssize_t npoints = H5Sget_simple_extent_npoints(spaceId);

  H5Sclose(spaceId);
  if (npoints < 0) {
    return false;
  }
  return bufSize >= static_cast<size_t>(npoints);
}
} // namespace
// ****************************************************************************
//
// D A T A S E T    C L A S S    D E F I N I T I O N
//
// ****************************************************************************
// ---------------------------------------------------------------------------
// Default constructor
// ---------------------------------------------------------------------------
HDF5DataSet::HDF5DataSet()
  : m_id(-1), m_name(""), m_aplId(H5P_DEFAULT)
{ } // end of HDF5DataSet::HDF5DataSet()

HDF5DataSet::HDF5DataSet(HDF5DataSet&& other) noexcept
  : m_id(other.m_id), m_name(std::move(other.m_name)), m_aplId(other.m_aplId)
{
  other.m_id    = -1;
  other.m_aplId = H5P_DEFAULT;
}

HDF5DataSet&
HDF5DataSet::operator = (HDF5DataSet&& other) noexcept
{
  if (this != &other) {
    close();
    m_id          = other.m_id;
    m_name        = std::move(other.m_name);
    m_aplId       = other.m_aplId;
    other.m_id    = -1;
    other.m_aplId = H5P_DEFAULT;
  }
  return *this;
}

// ---------------------------------------------------------------------------
// Constructor - automatically opens HDF5 dataset for use
// ---------------------------------------------------------------------------
HDF5DataSet::HDF5DataSet(const hid_t t_id,
  const std::string                  & t_name,
  const hid_t                        t_aplId)
  : m_id(-1), m_name(t_name), m_aplId(t_aplId)
{
  if (!open(t_id, t_name, t_aplId)) {
    throw std::runtime_error("Error opening dataset in HDF5DataSet Constructor");
  }
} // end of HDF5DataSet::HDF5DataSet(const hid_t t_id,...

// ---------------------------------------------------------------------------
// Destructor - closes dataset (if open) and releases HDF5 resources
// ---------------------------------------------------------------------------
HDF5DataSet::~HDF5DataSet()
{
  close();
} // end of HDF5DataSet::~HDF5DataSet()

// ----------------------------------------------------------------------------
// Open DataSet for access
// ----------------------------------------------------------------------------
bool
HDF5DataSet::open(const hid_t t_id,
  const std::string           & t_name,
  const hid_t                 t_aplId)
{
  close();
  if (t_id < 0) {
    return false;
  }
  m_name  = t_name;
  m_aplId = t_aplId;
  // -----------------------------------------------------------------------
  // HDF5 C-lib function to open existing dataset by name. H5Dclose to
  // prevent resource leaks.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5D.html#Dataset-Open2
  // Returns:
  // > 0: success and is dataset identifier
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -----------------------------------------------------------------------
  m_id = H5Dopen2(t_id, t_name.c_str(), t_aplId);
  if (m_id < 0) {
    return false;
  }
  return true;
} // end of bool HDF5DataSet::open(const hid_t t_id,...

// ----------------------------------------------------------------------------
// Close DataSet and release outstanding HDF5 resources
// ----------------------------------------------------------------------------
bool
HDF5DataSet::close()
{
  bool isClosed = true;

  if (m_id >= 0) {
    // -----------------------------------------------------------------------
    // HDF5 C Interface to close opened dataset.
    // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5D.html#Dataset-Close
    // Returns:
    // > 0: success and dataset is closed
    // = 0: success and dataset is closed (confirmed by HDF)
    // < 0: failure
    // -----------------------------------------------------------------------
    const herr_t status = H5Dclose(m_id);
    if (status < 0) {
      isClosed = false;
    }
    m_id = -1;
  }
  return isClosed;
} // end of bool HDF5DataSet::close()

// ----------------------------------------------------------------------------
// Returned already opened HDF5 dataset identifier
// ----------------------------------------------------------------------------
hid_t
HDF5DataSet::getId() const
{
  return m_id;
} // end of hid_t HDF5DataSet::getId() const

H5T_class_t
HDF5DataSet::getClassType() const
{
  if (m_id < 0) {
    return H5T_NO_CLASS;
  }
  hid_t typeId = H5Dget_type(m_id);

  if (typeId < 0) {
    return H5T_NO_CLASS;
  }
  const H5T_class_t cls = H5Tget_class(typeId);

  H5Tclose(typeId);
  return (cls < 0) ? H5T_NO_CLASS : cls;
} // end of H5T_class_t HDF5DataSet::getClassType() const

// ----------------------------------------------------------------------------
// Read values from HDF5 dataset array of integers
// TODO: Future change should be to use a template instead of override.
// ----------------------------------------------------------------------------
bool
HDF5DataSet::getValues(std::vector<int>& t_values,
  const hid_t                          t_nativeDataType,
  const hid_t                          t_nativeDataSpace,
  const hid_t                          t_fileDataSpace)
{
  if (!validateReadBufferSize(m_id, t_values.size(), sizeof(int),
    t_nativeDataType, t_nativeDataSpace, t_fileDataSpace))
  {
    return false;
  }
  if (t_values.empty()) {
    return true;
  }
  // -------------------------------------------------------------------------
  // Read dataset values from file into memory allowing HDF5 C-library to
  // perform conversion on the fly.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5D.html#Dataset-Read
  // Returns:
  // > 0: success and is dataset identifier
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -------------------------------------------------------------------------
  const herr_t status = H5Dread(m_id,
      t_nativeDataType,
      t_nativeDataSpace,
      t_fileDataSpace,
      H5P_DEFAULT,
      t_values.data());

  if (status < 0) {
    return false;
  }
  return true;
} // end of bool HDF5DataSet::getValues(std::vector<int>& t_values,

bool
HDF5DataSet::getValues(std::vector<double>& t_values,
  const hid_t                             t_nativeDataType,
  const hid_t                             t_nativeDataSpace,
  const hid_t                             t_fileDataSpace)
{
  if (!validateReadBufferSize(m_id, t_values.size(), sizeof(double),
    t_nativeDataType, t_nativeDataSpace, t_fileDataSpace))
  {
    return false;
  }
  if (t_values.empty()) {
    return true;
  }
  const herr_t status = H5Dread(m_id,
      t_nativeDataType,
      t_nativeDataSpace,
      t_fileDataSpace,
      H5P_DEFAULT,
      t_values.data());

  if (status < 0) {
    return false;
  }
  return true;
} // end of bool HDF5DataSet::getValues(std::vector<double>& t_values,
} // namespace hdflib
