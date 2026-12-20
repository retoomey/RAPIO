#include "rHDF5Group.h"
#include "rError.h"

// 3rd Party Libraries
#include <hdf5.h>

// System Libraries
#include <cmath>
#include <limits>
#include <string>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace hdflib
{
// ****************************************************************************
//
// G R O U P    C L A S S    D E F I N I T I O N
//
// ****************************************************************************
// ----------------------------------------------------------------------------
// Default constructor
// ----------------------------------------------------------------------------
HDF5Group::HDF5Group()
  : m_id(-1), m_name(""), m_aplId(H5P_DEFAULT)
{ } // end of HDF5Group::HDF5Group()

HDF5Group::HDF5Group(HDF5Group&& other) noexcept
  : m_id(other.m_id), m_name(std::move(other.m_name)), m_aplId(other.m_aplId)
{
  other.m_id    = -1;
  other.m_aplId = H5P_DEFAULT;
}

HDF5Group&
HDF5Group::operator = (HDF5Group&& other) noexcept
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

// ----------------------------------------------------------------------------
// Constructor - automatically opens HDF5 group for use
// ----------------------------------------------------------------------------
HDF5Group::HDF5Group(const hid_t t_id,
  const std::string              & t_name,
  const hid_t                    t_aplId)
  : m_id(-1), m_name(t_name), m_aplId(t_aplId)
{
  if (!open(t_id, t_name)) {
    throw std::runtime_error("HDF5Group failure in constructor - failed opening group");
  }
} // end of HDF5Group::HDF5Group constructor

bool
HDF5Group::hasGroup(const hid_t t_id, const std::string& name)
{
  if (t_id < 0) {
    return false;
  }
  // Check if the link exists
  if (H5Lexists(t_id, name.c_str(), H5P_DEFAULT) <= 0) {
    return false;
  }

  // Get object info
  #if H5_VERSION_GE(1, 12, 0)
  H5O_info2_t obj_info;

  if (H5Oget_info_by_name3(t_id, name.c_str(), &obj_info, H5O_INFO_BASIC, H5P_DEFAULT) < 0) {
    return false; // Unable to get object info
  }
  #else
  H5O_info_t obj_info;

  if (H5Oget_info_by_name(t_id, name.c_str(), &obj_info, H5P_DEFAULT) < 0) {
    return false; // Unable to get object info
  }
  #endif // if H5_VERSION_GE(1, 12, 0)

  // Check if the object is a group
  return (obj_info.type == H5O_TYPE_GROUP);
}

bool
HDF5Group::hasSubGroup(const std::string& name)
{
  return hasGroup(m_id, name);
}

HDF5Group
HDF5Group::getSubGroup(const std::string& name)
{
  return HDF5Group(m_id, name, H5P_DEFAULT);
}

std::vector<std::string>
HDF5Group::getSubGroupNames(const std::string& prefix) const
{
  std::vector<std::string> names;
  size_t count = 0;

  if (!getObjectCount(count)) {
    return names;
  }

  for (size_t i = 0; i < count; ++i) {
    const ssize_t len = H5Lget_name_by_idx(
      m_id, ".", H5_INDEX_NAME, H5_ITER_NATIVE, static_cast<hsize_t>(i),
      nullptr, 0, H5P_DEFAULT);
    if (len < 0) {
      continue;
    }

    std::vector<char> buf(static_cast<size_t>(len) + 1, '\0');
    const ssize_t readLen = H5Lget_name_by_idx(
      m_id, ".", H5_INDEX_NAME, H5_ITER_NATIVE, static_cast<hsize_t>(i),
      buf.data(), buf.size(), H5P_DEFAULT);
    if (readLen < 0) {
      continue;
    }

    std::string linkName(buf.data());

    if (!prefix.empty() && (linkName.rfind(prefix, 0) != 0)) {
      continue;
    }

    if (hasGroup(m_id, linkName)) {
      names.push_back(std::move(linkName));
    }
  }

  return names;
} // HDF5Group::getSubGroupNames

// ----------------------------------------------------------------------------
// Destructor - closes group (if open) and release HDF5 resources
// ----------------------------------------------------------------------------
HDF5Group::~HDF5Group()
{
  close();
} // end of HDF5Group::~HDF5Group()

// ----------------------------------------------------------------------------
// Open HDF5Group for access
// ----------------------------------------------------------------------------
bool
HDF5Group::open(const hid_t t_id, const std::string& t_name)
{
  close();
  if (t_id < 0) {
    return false;
  }
  m_name = t_name;
  // -----------------------------------------------------------------------
  // HDF5 C Interface to open existing group by name. H5Gclose to
  // prevent resource leaks.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5G.html#Group-Open2
  //
  // Returns:
  // > 0: success and is group identifier
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -----------------------------------------------------------------------
  m_id = H5Gopen2(t_id, t_name.c_str(), m_aplId);
  if (m_id < 0) {
    return false;
  }

  return true;
} // end of bool HDF5Group::open(const hid_t t_id, const std::string& t_name)

// ----------------------------------------------------------------------------
// Close HDF5Group and release outstanding HDF5 resources
// ----------------------------------------------------------------------------
bool
HDF5Group::close()
{
  bool isClosed = true;

  if (m_id >= 0) {
    // -----------------------------------------------------------------------
    // HDF5 C Interface to close opened group.
    // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5G.html#Group-Close
    //
    // Returns:
    // > 0: success and group is closed
    // = 0: success and group is closed (confirmed by HDF)
    // < 0: failure
    // -----------------------------------------------------------------------
    const herr_t status = H5Gclose(m_id);
    if (status < 0) {
      isClosed = false;
    }
    m_id = -1;
  }
  return isClosed;
} // end of bool HDF5Group::close()

bool
HDF5Group::getAttribute(const std::string& name, std::string& t_value) const
{
  if (m_id < 0) {
    return false;
  }
  if (H5Aexists(m_id, name.c_str()) > 0) {
    try {
      HDF5Attribute attribute(m_id, name);
      attribute.getValue(t_value);
      return true;
    }catch (const std::exception& e) {
      fLogSevere("Failure reading string attribute '{}': {}", name, e.what());
      return false;
    }
  }
  fLogDebug("Attribute '{}' doesn't exist, will use default value of '{}'", name, t_value);
  return false;
}

bool
HDF5Group::getAttribute(const std::string& name, size_t * t_value) const
{
  if ((m_id < 0) || (t_value == nullptr)) {
    return false;
  }
  if (H5Aexists(m_id, name.c_str()) > 0) {
    try {
      HDF5Attribute attribute(m_id, name);
      HDF5AttrType attrType(attribute.getId());
      if (attrType.isFloat()) {
        double dVal = 0.0;
        attribute.getValue(&dVal);
        const double maxExclusive = std::ldexp(1.0, static_cast<int>(sizeof(size_t) * 8));
        if (!std::isfinite(dVal) || (dVal < 0.0) || (std::trunc(dVal) != dVal) || (dVal >= maxExclusive)) {
          fLogSevere("Attribute '{}' has invalid float value {} for size_t", name, dVal);
          return false;
        }
        *t_value = static_cast<size_t>(dVal);
        return true;
      }
      if (attrType.isInteger()) {
        if (H5Tget_sign(attrType.getId()) == H5T_SGN_NONE) {
          unsigned long uVal = 0;
          attribute.getValue(&uVal);
          if (static_cast<unsigned long long>(uVal) >
            static_cast<unsigned long long>(std::numeric_limits<size_t>::max()))
          {
            fLogSevere("Attribute '{}' has unsigned value {} out of range for size_t", name, uVal);
            return false;
          }
          *t_value = static_cast<size_t>(uVal);
          return true;
        }
        long temp = 0;
        attribute.getValue(&temp);
        if (temp < 0) {
          fLogSevere("Attribute '{}' has negative value {} for size_t", name, temp);
          return false;
        }
        *t_value = static_cast<size_t>(temp);
        return true;
      }
      fLogSevere("Attribute '{}' has unsupported datatype class {} for size_t",
        name, static_cast<int>(attrType.getClassType()));
      return false;
    }catch (const std::exception& e) {
      fLogSevere("Failure reading size_t attribute '{}': {}", name, e.what());
      return false;
    }
  }
  fLogDebug("Attribute '{}' doesn't exist, will use default value of {}", name, *t_value);
  return false;
} // HDF5Group::getAttribute

// ----------------------------------------------------------------------------
// Get HDF5 Group Id
// ----------------------------------------------------------------------------
hid_t
HDF5Group::getId() const
{
  return m_id;
} // end of hid_t HDF5Group::getId() const

// ----------------------------------------------------------------------------
// Get Number of Objects in HDF5Group
// ----------------------------------------------------------------------------
bool
HDF5Group::getObjectCount(size_t& t_objectCount) const
{
  if (m_id < 0) {
    return false;
  }
  H5G_info_t groupInfo;
  // -----------------------------------------------------------------------
  // HDF5 C Interface to obtain group information including number of links
  // in the group.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5G.html#Group-GetInfo
  //
  // Returns:
  // > 0: success
  // = 0: success (confirmed by HDF)
  // < 0: failure
  // -----------------------------------------------------------------------
  herr_t status = H5Gget_info(m_id, &groupInfo);

  if (status < 0) {
    return false;
  }
  t_objectCount = static_cast<size_t>(groupInfo.nlinks);

  return true;
} // end of size_t HDF5Group::getObjectCount() const
} // namespace hdflib
