// Local Libraries
#include "rHDF5Attribute.h"
#include "rHDF5DataType.h"
#include "rHDF5DataSpace.h"

// RAPIO Libraries
#include <rError.h>

// 3rd Party Libraries
#include <hdf5.h>

// System Libraries
#include <stdlib.h> // free
#include <limits>
#include <string>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace hdflib
{
// ****************************************************************************
//
// P U B L I C    A T T R I B U T E    F U N C T I O N S
//
// ****************************************************************************

// ---------------------------------------------------------------------------
// Returns true if attribute exists immediately under parent node.
// ---------------------------------------------------------------------------
bool
isHDF5AttrExists(const hid_t t_id, const std::string& t_name)
{
  if (t_id < 0) {
    return false;
  }
  // -------------------------------------------------------------------------
  // Returns whether HDF5 Attribute exists based on attribute name passed.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Exists
  //   > 0: attribute exists
  //   = 0: attribute does not exist
  //   < 0: function failed or attribute does not exist
  // -------------------------------------------------------------------------
  return H5Aexists(t_id, t_name.c_str()) > 0;
} // end of bool isHDF5AttrExists(const hid_t t_id, const std::string& t_name)

// ---------------------------------------------------------------------------
// Convenience method to read an attribute value of scalar-type by name.
// ---------------------------------------------------------------------------
template <typename T>
bool
getAttribute(const hid_t t_id, const std::string& t_name, T * t_value)
{
  if (!isHDF5AttrExists(t_id, t_name)) {
    return false;
  }

  try
  {
    HDF5Attribute attribute(t_id, t_name);
    attribute.getValue(t_value);
  }
  catch (const std::exception& re)
  {
    fLogSevere("WARN: Failure getting value for Scalar Attribute: {}. Error: {}", t_name, re.what());
    return false;
  }

  return true;
} // end of bool getAttribute(const hid_t t_id, const std::string& t_name, T* t_value)

// ---------------------------------------------------------------------------
// Explicitly instantiate function templates
// ---------------------------------------------------------------------------
template bool
getAttribute(const hid_t t_id, const std::string& t_name, double * t_value);
template bool
getAttribute(const hid_t t_id, const std::string& t_name, float * t_value);
template bool
getAttribute(const hid_t t_id, const std::string& t_name, long * t_value);
template bool
getAttribute(const hid_t t_id, const std::string& t_name, unsigned long * t_value);
template bool
getAttribute(const hid_t t_id, const std::string& t_name, int * t_value);
template bool
getAttribute(const hid_t t_id, const std::string& t_name, unsigned int * t_value);

// ---------------------------------------------------------------------------
// Convenience method to read an attribute of string-type by name.
// ---------------------------------------------------------------------------
bool
getAttribute(const hid_t t_id, const std::string& t_name, std::string& t_value)
{
  if (!isHDF5AttrExists(t_id, t_name)) {
    return false;
  }
  try
  {
    HDF5Attribute attribute(t_id, t_name);
    attribute.getValue(t_value);
  }
  catch (const std::exception& re)
  {
    fLogSevere("WARN: Failure getting value for String Attribute: {}. Error: {}", t_name, re.what());
    return false;
  }

  return true;
} // end of bool getAttribute(const hid_t t_id, const std::string& t_name, std::string& t_value)

// ---------------------------------------------------------------------------
// Convenience method to read an array of attributes of double-type by name.
// ---------------------------------------------------------------------------
bool
getAttributeValues(const hid_t t_id,
  const std::string            & t_name,
  std::vector<double>          & t_values)
{
  t_values.clear();

  // Verify array attribute exists before open/read attempt
  if (!isHDF5AttrExists(t_id, t_name)) {
    return false;
  }
  try
  {
    HDF5Attribute attribute(t_id, t_name);
    attribute.getValues(t_values);
  }
  catch (const std::exception& re)
  {
    t_values.clear();
    fLogSevere("WARN: Failure getting values for Array Attribute: {}. Error: {}", t_name, re.what());
    return false;
  }

  return true;
} // end of bool getAttributeValues(const hid_t t_id,...

// ****************************************************************************
//
// A T T R I B U T E    C L A S S    D E F I N I T I O N
//
// ****************************************************************************
// ----------------------------------------------------------------------------
// Default constructor
// ----------------------------------------------------------------------------
HDF5Attribute::HDF5Attribute()
  : m_id(-1), m_name("")
{ } // end of HDF5Attribute::HDF5Attribute()

HDF5Attribute::HDF5Attribute(HDF5Attribute&& other) noexcept
  : m_id(other.m_id), m_name(std::move(other.m_name))
{
  other.m_id = -1;
}

HDF5Attribute&
HDF5Attribute::operator = (HDF5Attribute&& other) noexcept
{
  if (this != &other) {
    close();
    m_id       = other.m_id;
    m_name     = std::move(other.m_name);
    other.m_id = -1;
  }
  return *this;
}

// ----------------------------------------------------------------------------
// Constructor - automatically opens HDF5 attribute for use
// ----------------------------------------------------------------------------
HDF5Attribute::HDF5Attribute(const hid_t t_id,
  const std::string                      & t_name,
  const hid_t                            t_aplId)
  : m_id(-1), m_name(t_name)
{
  if (!open(t_id, t_name, t_aplId)) {
    throw std::runtime_error("HDF5Attribute failure in constructor - failed opening attribute");
  }
} // end of HDF5Attribute::HDF5Attribute(const hid_t t_id,

// ----------------------------------------------------------------------------
// Destructor - closes attribute (if open) and releases HDF5 resources
// ----------------------------------------------------------------------------
HDF5Attribute::~HDF5Attribute()
{
  close();
} // end of HDF5Attribute::~HDF5Attribute()

// ----------------------------------------------------------------------------
// Open HDF5Attribute for access
// ----------------------------------------------------------------------------
bool
HDF5Attribute::open(const hid_t t_id,
  const std::string             & t_name,
  const hid_t                   t_aplId)
{
  close();
  if (t_id < 0) {
    return false;
  }
  m_name = t_name;
  // -----------------------------------------------------------------------
  // HDF5 C-lib function to open existing attribute by name
  // Must issue H5Aclose after use to prevent resource leaks
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Open
  // > 0: success and is attribute identifier
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -----------------------------------------------------------------------
  m_id = H5Aopen(t_id, t_name.c_str(), t_aplId);
  if (m_id < 0) {
    return false;
  }
  return true;
} // end of bool HDF5Attribute::open(const hid_t t_id,

// ----------------------------------------------------------------------------
// Close HDF5Attribute and release outstanding HDF5 resources
// ----------------------------------------------------------------------------
bool
HDF5Attribute::close()
{
  bool isClosed = true;

  if (m_id >= 0) {
    // -----------------------------------------------------------------------
    // HDF5 C Interface to close opened attribute.
    // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Close
    //
    // Returns:
    // > 0: success and attribute is closed
    // = 0: success and attribute is closed (confirmed by HDF)
    // < 0: failure
    // -----------------------------------------------------------------------
    const herr_t status = H5Aclose(m_id);
    if (status < 0) {
      isClosed = false;
    }
    m_id = -1;
  }
  return isClosed;
} // end of bool HDF5Attribute::close()

// ----------------------------------------------------------------------------
// Return opened attribute identifier
// ----------------------------------------------------------------------------
hid_t
HDF5Attribute::getId() const
{
  return m_id;
} // end of hid_t HDF5Attribute::getId() const

#if 0
// ----------------------------------------------------------------------------
// Template method to get Attribute values of Scalar type (long, double, etc.)
// ----------------------------------------------------------------------------
template <typename T>
void
HDF5Attribute::getValue(T * t_value) const
{
  HDF5AttrType attrType(m_id);

  // -------------------------------------------------------------------------
  // Read the attribute data value from the file into memory
  // allowing HDF5 to perform conversion on the fly.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Read
  //
  // Returns:
  // > 0: success
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -------------------------------------------------------------------------
  const herr_t status = H5Aread(m_id, attrType.getNativeId(), t_value);

  if (status < 0) {
    throw std::runtime_error("Failure reading Scalar Attribute");
  }
} // end of bool HDF5Attribute::getValue(double* t_value)

#endif // if 0

// ---------------------------------------------------------------------------
// Explicitly instantiate method templates
// ---------------------------------------------------------------------------
// FIXME: These appear to be unnecessary for the code to work. I'm not sure why.
// If these are commented out the code still compiles and creates data output
// correctly. So, not sure why this works - but leaving in just in case and
// to account for what data types are expected.
// template void
// HDF5Attribute::getValue(double * t_value) const;
// template void
// HDF5Attribute::getValue(long * t_value) const;

// ----------------------------------------------------------------------------
// Get Attribute value of String type (either fixed or variable length)
// ----------------------------------------------------------------------------
void
HDF5Attribute::getValue(std::string& t_value) const
{
  if (m_id < 0) {
    throw std::runtime_error("Attribute is closed in HDF5Attribute::getValue");
  }
  // Verify file's datatype is HDF atomic string type. Enables HDF to safely
  // convert string-based data from file into string-compatible memory type.
  HDF5AttrType attrType(m_id);

  if (!attrType.isString()) {
    throw std::runtime_error("Invalid datatype class - expected string type");
  }

  // -------------------------------------------------------------------------
  // Determine if string is variable or fixed length.
  // -------------------------------------------------------------------------
  if (attrType.isVariableString()) {
    getVariableString(attrType, t_value);
  } else {
    getFixedString(attrType, t_value);
  }
} // end of void HDF5Attribute::getValue(std::string& t_value) const

// ----------------------------------------------------------------------------
// Get Attribute Array values
// ----------------------------------------------------------------------------
template <typename T>
void
HDF5Attribute::getValues(std::vector<T>& t_values) const
{
  // Ensure we are working with empty zero-sized vector before we begin
  std::vector<T>().swap(t_values);

  if (m_id < 0) {
    throw std::runtime_error("Attribute is closed in HDF5Attribute::getValues");
  }

  HDF5AttrType attrType(m_id);

  if (!attrType.isInteger() && !attrType.isFloat()) {
    throw std::runtime_error("Invalid datatype class - expected numeric array type");
  }

  HDF5AttributeSpace attrSpace(m_id);

  // At this time - only supporting simple one-dimensional attribute array types.
  const size_t maxDimensionsAllowed(1);
  const size_t rank = attrSpace.getRank();

  if (rank != maxDimensionsAllowed) {
    throw std::runtime_error("Unsupported array rank (expected 1-dimensional attribute)");
  }

  // Size vector according to how many elements we expected to read.
  const size_t dataSize = attrSpace.getElementCount();

  t_values.assign(dataSize, T{ 0 });
  if (dataSize == 0) {
    return;
  }

  // -------------------------------------------------------------------------
  // HDF5 C Interface: Read attribute data value from the file into memory
  // allowing HDF5 to perform conversion on the fly into the caller's type T.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Read
  // Returns:
  // > 0: success
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -------------------------------------------------------------------------
  const herr_t status = H5Aread(m_id, getNativeH5Type<T>(), t_values.data());

  if (status < 0) {
    t_values.clear();
    throw std::runtime_error("H5Aread failure for Attribute of scalar-type");
  }

  if (dataSize != t_values.size()) {
    throw std::runtime_error("Array Attribute Data size mismatch between expected and actual");
  }
} // end of void HDF5Attribute::getValues(std::vector<T>& t_values) const

// ---------------------------------------------------------------------------
// Explicitly instantiate method templates
// ---------------------------------------------------------------------------
template void
HDF5Attribute::getValues(std::vector<double>& t_values) const;
template void
HDF5Attribute::getValues(std::vector<float>& t_values) const;

// ---------------------------------------------------------------------------
// Get variable-length strings
// FIXME: Did not have examples to test with so at some point need
// to test to ensure there is not a memory leak when we return back
// from the H5Aread call. If there is - we may need to call H5Dvlen_reclaim.
// @see https://support.hdfgroup.org/HDF5/doc/RM/RM_H5D.html#Dataset-VLReclaim
// ---------------------------------------------------------------------------
void
HDF5Attribute::getVariableString(const HDF5AttrType& t_attrType,
  std::string                                      & t_value) const
{
  fLogDebug("Processing Variable-length String attribute");

  HDF5AttributeSpace attrSpace(m_id);

  if (attrSpace.getElementCount() != 1) {
    throw std::runtime_error("Variable-length string attribute is not a single element");
  }

  hid_t memType = H5Tcopy(H5T_C_S1);

  if (memType < 0) {
    throw std::runtime_error("H5Tcopy failed for variable-length string attribute");
  }

  if (H5Tset_size(memType, H5T_VARIABLE) < 0) {
    H5Tclose(memType);
    throw std::runtime_error("H5Tset_size failed for variable-length string attribute");
  }

  const H5T_cset_t cset = H5Tget_cset(t_attrType.getId());

  if (cset != H5T_CSET_ERROR) {
    H5Tset_cset(memType, cset);
  }

  char * rawValues = nullptr;

  // -------------------------------------------------------------------------
  // Read the attribute data value from the file into memory
  // allowing HDF5 to perform conversion on the fly.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Read
  // Returns:
  // > 0: success
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -------------------------------------------------------------------------
  const herr_t status = H5Aread(m_id, memType, &rawValues);

  if (status < 0) {
    H5Tclose(memType);
    throw std::runtime_error("H5Aread failure for variable-length string attribute");
  }

  try {
    if (rawValues != nullptr) {
      t_value = rawValues;
    } else {
      t_value.clear();
    }
  }catch (...) {
    #if H5_VERSION_GE(1, 12, 0)
    H5Treclaim(memType, attrSpace.getId(), H5P_DEFAULT, &rawValues);
    #else
    H5Dvlen_reclaim(memType, attrSpace.getId(), H5P_DEFAULT, &rawValues);
    #endif
    H5Tclose(memType);
    throw;
  }

  #if H5_VERSION_GE(1, 12, 0)
  H5Treclaim(memType, attrSpace.getId(), H5P_DEFAULT, &rawValues);
  #else
  H5Dvlen_reclaim(memType, attrSpace.getId(), H5P_DEFAULT, &rawValues);
  #endif
  H5Tclose(memType);
} // void HDF5Attribute::getVariableString(const HDF5AttrType& t_attrType,...

// ----------------------------------------------------------------------------
// Get Attribute Fixed-length strings
// @note fixed-length strings require the size of the data to be calculated
// based on the number of elements in the file * the size each element will
// take up in memory (plus 1 for the null byte).
// ----------------------------------------------------------------------------
void
HDF5Attribute::getFixedString(const HDF5AttrType& t_attrType,
  std::string                                   & t_value) const
{
  HDF5AttributeSpace attrSpace(m_id);

  if (attrSpace.getElementCount() != 1) {
    throw std::runtime_error("Fixed-length string attribute is not a single element");
  }

  const size_t dataSize = t_attrType.getNativeSize();

  if (dataSize == 0) {
    t_value.clear();
    return;
  }
  if (dataSize == std::numeric_limits<size_t>::max()) {
    throw std::runtime_error("Fixed-length string attribute size overflow");
  }

  std::vector<char> rawValues(dataSize + 1, '\0');
  // -------------------------------------------------------------------------
  // Read the attribute data value from the file into memory
  // allowing HDF5 to perform conversion on the fly.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5A.html#Annot-Read
  // Returns:
  // > 0: success
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -------------------------------------------------------------------------
  const herr_t readStatus = H5Aread(m_id, t_attrType.getNativeId(), rawValues.data());

  if (readStatus < 0) {
    throw std::runtime_error("H5Aread failure for fixed-length string attribute");
  }

  t_value.assign(rawValues.data());
  if (H5Tget_strpad(t_attrType.getId()) == H5T_STR_SPACEPAD) {
    while (!t_value.empty() && t_value.back() == ' ') {
      t_value.pop_back();
    }
  }
} // end of void HDF5Attribute::getFixedString(const HDF5AttrType& t_attrType,...
} // namespace hdflib
