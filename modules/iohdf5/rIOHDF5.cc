#include "rIOHDF5.h"

#include "rFactory.h"
#include "rIOURL.h"

#include <cstdint>
#include <hdf5.h>
#include <mutex>
#include <vector>

// Specializers.  Only one right now for ODIM data
#include "rODIMDataHandler.h"

using namespace rapio;

// Library dynamic link to create this factory
extern "C"
{
void *
createRAPIOIO(void)
{
  auto * z = new IOHDF5();

  z->initialize();
  return reinterpret_cast<void *>(z);
}
}

std::string
IOHDF5::getHelpString(const std::string&)
{
  return "Reader for HDF5 files (currently ODIM_H5 PVOL/SCAN radar data).\n"
         "Options:\n"
         "  radar=<name>             Override parsed /what/source radar identifier (uppercased)\n"
         "  beamwidth=<deg>          Override file/radarinfo beamwidth in degrees (0, 360]\n"
         "  sortSweeps=<true|false>  Sort sweeps by start time (default: true)";
}

void
IOHDF5::initialize()
{
  // Add specializers for 'what' in the hdf5 file
  // Add the default classes we handle...
  ODIMDataHandler::introduceSelf(this);
}

IOHDF5::~IOHDF5()
{ }

// FIXME: implement into the rdump/text output
namespace {
std::recursive_mutex&
hdf5LibraryMutex()
{
  static std::recursive_mutex s_hdf5Mutex;

  return s_hdf5Mutex;
}

struct HDF5FileGuard {
  hid_t id = -1;
  ~HDF5FileGuard()
  {
    if (id >= 0) {
      H5Fclose(id);
    }
  }
};

struct HDF5PListGuard {
  hid_t id = -1;
  ~HDF5PListGuard()
  {
    if (id >= 0) {
      H5Pclose(id);
    }
  }
};

#if 0
// Function to print attributes of a given object with safety checks
void
print_attributes(hid_t obj_id, const char * obj_name)
{
  int num_attrs = H5Aget_num_attrs(obj_id);

  if (num_attrs > 0) {
    std::cout << " Attributes of " << obj_name << " with " << num_attrs << "\n";
  }

  for (int i = 0; i < num_attrs; i++) {
    hid_t attr_id = H5Aopen_by_idx(obj_id, ".", H5_INDEX_NAME, H5_ITER_NATIVE, i, H5P_DEFAULT, H5P_DEFAULT);
    if (attr_id < 0) {
      fprintf(stderr, "    [Warning] Failed to open attribute %d of %s\n", i, obj_name);
      continue;
    }

    // Get the attribute name
    char attr_name[256];
    ssize_t name_len = H5Aget_name(attr_id, sizeof(attr_name), attr_name);
    if (name_len < 0) {
      fprintf(stderr, "    [Warning] Failed to get attribute name.\n");
      H5Aclose(attr_id);
      continue;
    }
    std::cout << "     - " << attr_name << ": ";

    hid_t attr_type        = H5Aget_type(attr_id);
    hid_t attr_space       = H5Aget_space(attr_id);
    H5T_class_t type_class = H5Tget_class(attr_type);

    // Get total number of elements
    hssize_t num_elements = H5Sget_simple_extent_npoints(attr_space);

    // Get the size of a single element
    size_t type_size = H5Tget_size(attr_type);

    //	std::cout << " size: " << num_elements << " * " << type_size <<
    //	" Bytes " << num_elements*type_size << " Class: " << type_class << "\n";


    // For a single value, print it out

    if (type_class == H5T_INTEGER) {
      if (num_elements == 1) {
        int value;
        if (H5Aread(attr_id, H5T_NATIVE_INT, &value) >= 0) {
          std::cout << value;
        }
      } else {
        std::cout << "INTEGER Array[" << num_elements << "]";
      }
    } else if (type_class == H5T_FLOAT) {
      if (num_elements == 1) {
        double value;
        if (H5Aread(attr_id, H5T_NATIVE_DOUBLE, &value) >= 0) {
          std::cout << value;
        }
      } else {
        std::cout << "FLOAT Array[" << num_elements << "]";
      }
    } else if (type_class == H5T_STRING) {
      if (num_elements == 1) {
        if (H5Tis_variable_str(attr_type)) {
          // FIXME: Untested Haven't found an example.
          // Handle variable-length string
          char * value = (char *) malloc(type_size + 1); // +1 for null terminator
          if (H5Aread(attr_id, attr_type, &value) >= 0) {
            value[type_size] = '\0';
            std::cout << "\"" << value << "\"";
            free(value);
          }
        } else {
          // char value[type_size+1]; // gcc actually allows this, but maybe not older version.
          char * value = (char *) malloc(type_size + 1); // +1 for null terminator
          if (H5Aread(attr_id, attr_type, value) >= 0) {
            value[type_size] = '\0';
            std::cout << "\"" << value << "\"";
            free(value); // Free variable-length string
          }
        }
      } else {
        std::cout << "STRING Array[" << num_elements << "]";
      }
    } else {
      if (num_elements == 1) {
        std::cout << "Unknown\n";
      } else {
        std::cout << "Unknown Array[" << num_elements << "]";
      }
    }

    std::cout << "\n";

    // Cleanup
    H5Tclose(attr_type);
    H5Sclose(attr_space);
    H5Aclose(attr_id);
  }
} // print_attributes

#endif // if 0

// Enhanced callback function to list objects and their attributes
#if 0
// Unused currently
herr_t
# if H5_VERSION_GE(1, 12, 0)
list_objects(hid_t loc_id, const char * name, const H5O_info2_t * info, void * op_data)
# else
list_objects(hid_t loc_id, const char * name, const H5O_info_t * info, void * op_data)
# endif
{
  if (info->type == H5O_TYPE_GROUP) {
    printf("Group: %s\n", name);
  } else if (info->type == H5O_TYPE_DATASET) {
    printf("Dataset: %s\n", name);
  } else if (info->type == H5O_TYPE_NAMED_DATATYPE) {
    printf("Named Datatype: %s\n", name);
  }

  // Open the object to access attributes
  hid_t obj_id = H5Oopen(loc_id, name, H5P_DEFAULT);

  if (obj_id >= 0) {
    print_attributes(obj_id, name);
    H5Oclose(obj_id);
  }

  return 0;
}
#endif // if 0
}

bool
IOHDF5::isHdf5File(const std::string& t_filename)
{
  if (t_filename.empty()) {
    fLogSevere("Not a HDF5 file: empty filename");
    return false;
  }

  std::lock_guard<std::recursive_mutex> lock(hdf5LibraryMutex());

  // -----------------------------------------------------------------------
  // HDF5 C Interface to verify file is in HDF5 format.
  // https://support.hdfgroup.org/HDF5/doc/RM/RM_H5F.html#File-IsHDF5
  //
  // Returns:
  // > 0: success and is HDF5 file
  // = 0: success and is not an HDF5 file (confirmed by HDF)
  // < 0: failure or file does not exist
  // -----------------------------------------------------------------------
  #if H5_VERSION_GE(1, 12, 0)
  const htri_t status = H5Fis_accessible(t_filename.c_str(), H5P_DEFAULT);
  #else
  const htri_t status = H5Fis_hdf5(t_filename.c_str());
  #endif

  if (status == 0) {
    fLogSevere("Not a HDF5 file: {}", t_filename);
    return false;
  } else if (status < 0) {
    fLogSevere("Failed to determine if file is HDF5: {}", t_filename);
    return false;
  }

  return true;
} // IOHDF5::isHdf5File

std::shared_ptr<DataType>
IOHDF5::createDataType(IOConfig& config)
{
  URL url(config.getParamURL());

  fLogInfo("HDF5 reader: {}", url.toString());
  std::shared_ptr<DataType> datatype = nullptr;

  std::vector<char> buf;

  if ((IOURL::read(url, buf) <= 0) || buf.empty()) {
    fLogSevere("HDF5 reader failed to read data from {}", url.toString());
    return nullptr;
  }

  try {
    std::lock_guard<std::recursive_mutex> lock(hdf5LibraryMutex());
    HDF5FileGuard fileGuard;
    HDF5PListGuard faplGuard;

    faplGuard.id = H5Pcreate(H5P_FILE_ACCESS);
    if (faplGuard.id < 0) {
      fLogSevere("Failed to create HDF5 file access property list");
      return nullptr;
    }
    if (H5Pset_fapl_core(faplGuard.id, 65536, 0) < 0) {
      fLogSevere("Failed to configure HDF5 core memory driver");
      return nullptr;
    }
    if (H5Pset_file_image(faplGuard.id, buf.data(), buf.size()) < 0) {
      fLogSevere("Failed to set HDF5 in-memory file image ({} bytes)", buf.size());
      return nullptr;
    }

    static uint64_t s_memCounter = 0;
    const std::string memName    = "rapio_hdf5_mem_" + std::to_string(++s_memCounter);

    // Try to open the in-memory image for reading.
    // FIXME: Could make generate HDF5 exception class
    fileGuard.id = H5Fopen(memName.c_str(), H5F_ACC_RDONLY, faplGuard.id);
    if (faplGuard.id >= 0) {
      H5Pclose(faplGuard.id);
      faplGuard.id = -1;
    }

    // Release raw buffer now that HDF5 holds its own copy of the image
    buf.clear();
    buf.shrink_to_fit();

    if (fileGuard.id < 0) {
      fLogSevere("Failed to HDF5 open image from: {}", url.toString());
    } else {
      // FIXME: We could do a general HDF5 file DataType.  Might be nice at somo point.
      // For the moment, focusing on Opera Data Information Model (ODIM)
      std::string type = "ODIM";
      std::shared_ptr<IOSpecializer> fmt       = IOHDF5::getIOSpecializer(type);
      std::shared_ptr<HDF5Specializer> hdf5Fmt = // allowed on nullptr fmt
        std::dynamic_pointer_cast<HDF5Specializer>(fmt);

      if (hdf5Fmt != nullptr) {
        datatype = hdf5Fmt->readHDF5(fileGuard.id, config);
      }

      // Dump ability/test (debug for now)
      // H5Ovisit3(fileGuard.id, H5_INDEX_NAME, H5_ITER_NATIVE, list_objects, NULL, H5O_INFO_ALL);
    }
  }catch (const std::exception& e) {
    fLogSevere("Error creating hdf5 datatype {}", e.what());
  }

  if (datatype) {
    datatype->postRead(config);
  }

  return (datatype);
} // IOHDF5::createDataType

bool
IOHDF5::encodeDataType(std::shared_ptr<DataType>,
  IOConfig                                       &
)
{
  // FIXME: Could generalize HDF5 output files?
  fLogSevere("Write ability not implemented currently for direct HDF5");
  return false;
} // IOHDF5::encodeDataType

// ---------------------------------------------------------------------------
// Determine if HDF5 object exists
// ---------------------------------------------------------------------------
bool
IOHDF5::isObjectExists(const hid_t t_id,
  const std::string                & t_name,
  const hid_t                      t_aplId)
{
  if (t_id < 0) {
    return false;
  }
  std::lock_guard<std::recursive_mutex> lock(hdf5LibraryMutex());

  // -----------------------------------------------------------------------
  // HDF5 Interface to determine if object exists. Returns:
  // > 0: success and object exists
  // = 0: success and object does not exist (confirmed by HDF)
  // < 0: failure or object does not exist
  // -----------------------------------------------------------------------
  return H5Lexists(t_id, t_name.c_str(), t_aplId) > 0;
} // end of bool objectExists(const hid_t t_id,...
