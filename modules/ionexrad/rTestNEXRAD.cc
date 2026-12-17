// Add this at top for any BOOST test
#include "rBOOSTTest.h"

#include "rNEXRADDecoder.h"
#include "rNEXRADAccumulator.h"
#include "rNEXRADFileReader.h"
#include "rNEXRADStreamReader.h"
#include "rIONEXRAD.h"
#include <rDataFilter.h>
#include <rRadialSet.h>
#include <rRadialSetProjection.h>
#include <rRadialSetIterator.h>
#include <rConfigRadarInfo.h>
#include <rDataTable.h>
#include <rMultiDataType.h>
#include <rIODataType.h>
#include <rIOURL.h>
#include <rRecord.h>
#include <rIndexHistory.h>
#include <rFMLRecordNotifier.h>
#include <iostream>
#include <fstream>
#include <vector>
#include <cstring>
#include <filesystem>
#include <thread>
#include <chrono>
#include <atomic>
#include <limits>
#include <endian.h>

#ifndef NEXRAD_TEST_FILE
# define NEXRAD_TEST_FILE "KATX20261110_065712_V06.ar2v"
#endif

using namespace rapio;

namespace {
void
writeBE16(std::vector<char>& buf, uint16_t val)
{
  uint16_t be    = htobe16(val);
  const char * p = reinterpret_cast<const char *>(&be);

  buf.insert(buf.end(), p, p + 2);
}

void
writeBE32(std::vector<char>& buf, uint32_t val)
{
  uint32_t be    = htobe32(val);
  const char * p = reinterpret_cast<const char *>(&be);

  buf.insert(buf.end(), p, p + 4);
}

void
writeBEFloat(std::vector<char>& buf, float val)
{
  uint32_t u;

  std::memcpy(&u, &val, sizeof(u));
  writeBE32(buf, u);
}

std::vector<char>
createSyntheticM31RadialBytes(
  float az, float elev, uint8_t radial_status, uint16_t num_blocks = 4,
  int r_index = 1, uint32_t radial_time_msecs = 43200000)
{
  std::vector<char> buf;

  for (int i = 0; i < 6; ++i) {
    writeBE16(buf, 0); // 12-byte CTM
  }
  size_t msg_hdr_pos = buf.size();

  writeBE16(buf, 0); // msg_size placeholder
  buf.push_back(0);  // channel_id
  buf.push_back(31); // message_type = 31
  writeBE16(buf, static_cast<uint16_t>(r_index));
  writeBE16(buf, 18765);
  writeBE32(buf, radial_time_msecs);
  writeBE16(buf, 1);
  writeBE16(buf, 1);

  size_t m31_start = buf.size();

  buf.insert(buf.end(), { 'K', 'T', 'L', 'X' });
  writeBE32(buf, radial_time_msecs);
  writeBE16(buf, 18765);
  writeBE16(buf, static_cast<uint16_t>(r_index));
  writeBEFloat(buf, az);
  buf.push_back(0);
  buf.push_back(0);
  writeBE16(buf, 0);
  buf.push_back(1); // az_spacing = 1 (0.5 deg)
  buf.push_back(radial_status);
  buf.push_back(1); // elevation_no = 1
  buf.push_back(0);
  writeBEFloat(buf, elev);
  buf.push_back(0);
  buf.push_back(0);
  writeBE16(buf, num_blocks);

  if (num_blocks > 0) {
    size_t ptrs_pos = buf.size();
    for (int i = 0; i < num_blocks; ++i) {
      writeBE32(buf, 0);
    }

    int32_t vol_offset = static_cast<int32_t>(buf.size() - m31_start);
    buf.insert(buf.end(), { 'R', 'V', 'O', 'L' });
    writeBE16(buf, 44);
    buf.push_back(2);
    buf.push_back(0);
    writeBEFloat(buf, 35.333f);
    writeBEFloat(buf, -97.278f);
    writeBE16(buf, 370);
    writeBE16(buf, 20);
    writeBEFloat(buf, 0.0f);
    writeBEFloat(buf, 450.0f);
    writeBEFloat(buf, 450.0f);
    writeBEFloat(buf, 0.0f);
    writeBEFloat(buf, 0.0f);
    writeBE16(buf, 212);
    writeBE16(buf, 0);

    int32_t elv_offset = static_cast<int32_t>(buf.size() - m31_start);
    buf.insert(buf.end(), { 'R', 'E', 'L', 'V' });
    writeBE16(buf, 12);
    writeBE16(buf, 0);
    writeBEFloat(buf, 0.0f);

    int32_t rad_offset = static_cast<int32_t>(buf.size() - m31_start);
    buf.insert(buf.end(), { 'R', 'R', 'A', 'D' });
    writeBE16(buf, 20);
    writeBE16(buf, 0);
    writeBEFloat(buf, -80.0f);
    writeBEFloat(buf, -80.0f);
    writeBE16(buf, 3000);
    writeBE16(buf, 0);

    int32_t ref_offset = static_cast<int32_t>(buf.size() - m31_start);
    buf.insert(buf.end(), { 'D', 'R', 'E', 'F' });
    writeBE32(buf, 0);
    writeBE16(buf, 4);    // 4 gates
    writeBE16(buf, 2125); // first gate center (2125 - 125 = 2000m leading edge)
    writeBE16(buf, 250);  // gate width
    writeBE16(buf, 0);
    writeBE16(buf, 0);
    buf.push_back(0);
    buf.push_back(8);
    writeBEFloat(buf, 2.0f);
    writeBEFloat(buf, 66.0f);
    buf.push_back(0);   // Missing
    buf.push_back(1);   // RangeFolded -> DataUnavailable for REF
    buf.push_back(66);  // 0.0 dBZ
    buf.push_back(100); // 17.0 dBZ

    uint32_t be_vol = htobe32(vol_offset), be_elv = htobe32(elv_offset);
    uint32_t be_rad = htobe32(rad_offset), be_ref = htobe32(ref_offset);
    std::memcpy(&buf[ptrs_pos + 0], &be_vol, 4);
    std::memcpy(&buf[ptrs_pos + 4], &be_elv, 4);
    std::memcpy(&buf[ptrs_pos + 8], &be_rad, 4);
    std::memcpy(&buf[ptrs_pos + 12], &be_ref, 4);
  }

  uint16_t be_halfwords = htobe16(static_cast<uint16_t>((buf.size() - msg_hdr_pos) / 2));

  std::memcpy(&buf[msg_hdr_pos], &be_halfwords, 2);
  return buf;
} // createSyntheticM31RadialBytes

std::vector<char>
createSyntheticNEXRAD()
{
  std::vector<char> uncompressed = createSyntheticM31RadialBytes(0.0f, 0.5f, 0, 4, 1, 43200000);
  auto r2 = createSyntheticM31RadialBytes(0.5f, 0.5f, 2, 4, 2, 43200100);

  uncompressed.insert(uncompressed.end(), r2.begin(), r2.end());

  BZIP2DataFilter bzFilter;
  std::vector<char> compressed;

  bzFilter.reverse(uncompressed, compressed);

  std::vector<char> ar2vFile;
  const char * vol_hdr = "AR2V0001.00100000000KTLX";

  ar2vFile.insert(ar2vFile.end(), vol_hdr, vol_hdr + 24);
  writeBE32(ar2vFile, static_cast<uint32_t>(compressed.size()));
  ar2vFile.insert(ar2vFile.end(), compressed.begin(), compressed.end());
  return ar2vFile;
}
} // namespace

BOOST_AUTO_TEST_SUITE(NEXRAD_MODULE_TESTS)

// 1. Core Message 31 decoding, geometry, gate scaling, and RangeFolded handling
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_CORE_DECODING_AND_GEOMETRY)
{
  std::vector<char> ar2vData = createSyntheticNEXRAD();
  auto dt = IODataType::readBuffer<DataType>(ar2vData, "ar2v");

  BOOST_REQUIRE(dt != nullptr);

  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);
  auto rs    = multi ? std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0)) :
    std::dynamic_pointer_cast<RadialSet>(dt);

  BOOST_REQUIRE(rs != nullptr);

  BOOST_CHECK_EQUAL(rs->getTypeName(), "Reflectivity");
  BOOST_CHECK_EQUAL(rs->getUnits(), "dBZ");
  BOOST_CHECK_EQUAL(rs->getRadarName(), "KTLX");
  BOOST_CHECK_EQUAL(rs->getVCP(), 212);
  BOOST_CHECK_CLOSE(rs->getElevationDegs(), 0.5f, 0.01f);
  BOOST_CHECK_CLOSE(rs->getDistanceToFirstGateM(), 2125.0, 0.01);
  BOOST_CHECK_CLOSE(rs->getLocation().getLatitudeDeg(), 35.333f, 0.001f);
  BOOST_CHECK_CLOSE(rs->getLocation().getLongitudeDeg(), -97.278f, 0.001f);
  BOOST_CHECK_CLOSE(rs->getLocation().getHeightKM(), 0.390f, 0.001f);

  // Azimuth center offset: 0.0 - 0.5 * 0.5 = 359.75
  BOOST_CHECK_CLOSE(rs->getAzimuthRef()[0], 359.75f, 0.01f);

  const float * dataPtr = rs->getFloat2DRef().data();

  BOOST_CHECK_EQUAL(dataPtr[0], Constants::MissingData);
  BOOST_CHECK_EQUAL(dataPtr[1], Constants::DataUnavailable); // RangeFolded -> DataUnavailable on REF
  BOOST_CHECK_CLOSE(dataPtr[2], 0.0f, 0.1f);
  BOOST_CHECK_CLOSE(dataPtr[3], 17.0f, 0.1f);

  BOOST_REQUIRE(rs->haveRadialTimeArray());
  BOOST_CHECK_EQUAL(rs->getRadialTimeRef()[0], 0);
  BOOST_CHECK_EQUAL(rs->getRadialTimeRef()[1], 100);
}

// 2. Real Archive-II (.ar2v) file ingest (static & streaming)
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_REAL_ARCHIVE_FILE)
{
  std::string filePath = NEXRAD_TEST_FILE;

  if (!std::filesystem::exists(filePath)) { filePath = "KATX20261110_065712_V06.ar2v"; }
  if (!std::filesystem::exists(filePath)) { filePath = "modules/ionexrad/KATX20261110_065712_V06.ar2v"; }
  BOOST_REQUIRE_MESSAGE(std::filesystem::exists(filePath), "Test file not found: " << filePath);

  IOConfig config;

  config.setParams(filePath);
  config.set("vcp", "12");
  config.set("useVolumeTime", "true");

  auto dt    = IODataType::read("ar2v", config);
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);

  BOOST_REQUIRE(multi != nullptr);
  BOOST_CHECK_GT(multi->size(), 10);

  bool foundRef = false, foundVel = false, foundZdr = false;

  for (size_t i = 0; i < multi->size(); ++i) {
    auto rs = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(i));
    if (!rs) { continue; }
    BOOST_CHECK_EQUAL(rs->getVCP(), 12);
    if (rs->getTypeName() == "Reflectivity") { foundRef = true; } else if (rs->getTypeName() == "AliasedVelocity") {
      foundVel = true;
    } else if (rs->getTypeName() == "Zdr") { foundZdr = true; }
  }
  BOOST_CHECK(foundRef && foundVel && foundZdr);
}

// 3. LDM Streaming: fragmented chunks, negative record lengths, raw BZh, null padding, and resync
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_LDM_STREAMING_AND_RESYNC)
{
  std::vector<char> validData = createSyntheticNEXRAD();

  // A. Fragmented 11-byte streaming with negative LDM record length and trailing null padding
  std::vector<char> negLenData = validData;
  uint32_t origLen = decodeBE32(negLenData.data() + 24);
  uint32_t beNeg   = htobe32(static_cast<uint32_t>(-static_cast<int32_t>(origLen)));

  std::memcpy(negLenData.data() + 24, &beNeg, 4);
  negLenData.insert(negLenData.end(), 19, 0); // Trailing null spool padding

  NEXRADStreamOptions opts;

  opts.radarName = "KTLX";
  NEXRADStreamReader streamReader(opts);
  size_t sweepCount = 0;

  streamReader.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >&) {
    sweepCount++;
  });

  for (size_t off = 0; off < negLenData.size(); off += 11) {
    streamReader.pushBytes(negLenData.data() + off, std::min<size_t>(11, negLenData.size() - off));
  }
  streamReader.flush();
  BOOST_CHECK_EQUAL(sweepCount, 1);

  // B. Corrupted stream resynchronization (unaligned noise + false BZh magic + concatenated volume)
  streamReader.reset();
  sweepCount = 0;
  std::vector<char> noisyStream(validData.begin(), validData.begin() + 24);

  noisyStream.insert(noisyStream.end(), { 'X', 'B', 'Z', 'h', '0', 'Y' }); // False BZh magic
  noisyStream.insert(noisyStream.end(), validData.begin() + 24, validData.end());
  noisyStream.insert(noisyStream.end(), validData.begin(), validData.end()); // Second volume

  streamReader.pushBytes(noisyStream.data(), noisyStream.size());
  streamReader.flush();
  BOOST_CHECK_EQUAL(sweepCount, 2);

  // C. Headerless raw BZh stream (-H)
  opts.headerMissing = true;
  NEXRADStreamReader rawBzhReader(opts);

  sweepCount = 0;
  rawBzhReader.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >&) {
    sweepCount++;
  });
  rawBzhReader.pushBytes(validData.data() + 28, validData.size() - 28);
  rawBzhReader.flush();
  BOOST_CHECK_EQUAL(sweepCount, 1);
}

// 4. VCP, Split-Cut Multi-PRF, SAILS/MRLE/MPDA, Lower Tilts, and TDWR SPG rules
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_VCP_SAILS_AND_MULTI_PRF)
{
  NEXRADAccumulator acc;

  acc.setRadarName("KTLX");
  acc.setSeparateSAILS(true);
  acc.setAddLower(false);
  acc.setKeepCompletedRadialSets(true);

  NEXRADMessage5VCP vcp;

  vcp.pattern_number        = 212;
  vcp.vcp_supplemental_data = HW10_SAILS_VCP;

  // Populate all 4 cuts in VCP so elevation_no <= vcp.elevations.size()
  NEXRADMessage5VCP::VCPElevation cut1;

  cut1.elevation_angle = 88; // 0.483 deg -> rounds to 0.5 deg when userVCP == 0
  cut1.waveform_type   = 1;
  vcp.elevations.push_back(cut1); // Cut 1: Surveillance 0.5 deg

  NEXRADMessage5VCP::VCPElevation cut2 = cut1;

  cut2.waveform_type = 2;
  vcp.elevations.push_back(cut2); // Cut 2: Doppler 0.5 deg

  NEXRADMessage5VCP::VCPElevation cut3 = cut1;

  cut3.sector1_spare = HWE15_SAILS_CUT;
  vcp.elevations.push_back(cut3); // Cut 3: SAILS 0.5 deg

  NEXRADMessage5VCP::VCPElevation cut4;

  cut4.elevation_angle = 36; // ~0.2 deg
  cut4.waveform_type   = 1;
  vcp.elevations.push_back(cut4); // Cut 4: Lower tilt 0.2 deg

  acc.setVCP(vcp);

  NEXRADMessage31MomentBlock mb;

  mb.num_gates = 4;
  mb.data.assign(4, 25.0f);

  auto sendTwoRadialSweep = [&](uint8_t elev_no, float elev, uint16_t sector_spare, bool withVel) {
      NEXRADMessage31Radial r;

      std::memcpy(r.radar, "KTLX", 4);
      r.elevation_no   = elev_no;
      r.elevation      = elev;
      r.radial_status  = 0;
      r.has_elev_block = true;
      r.elev_block.sector1_spare = sector_spare;
      r.moments["REF"] = mb;
      if (withVel) { r.moments["VEL"] = mb; }
      acc.processRadial(r);
      r.radial_status = 2;
      acc.processRadial(r);
    };

  // Cut 1: 0.5 deg surveillance -> Reflectivity
  sendTwoRadialSweep(1, 0.5f, 0, false);
  // Cut 2: 0.5 deg Doppler split cut -> ReflectivityPRF2 + AliasedVelocity
  sendTwoRadialSweep(2, 0.5f, 0, true);
  // Cut 3: SAILS cut at 0.5 deg -> resets PRF to 1 -> Reflectivity_EXTRA
  sendTwoRadialSweep(3, 0.5f, HWE15_SAILS_CUT, false);
  // Cut 4: Lower tilt (0.2 deg) with addLower=false -> Reflectivity_EXTRA
  sendTwoRadialSweep(4, 0.2f, 0, false);

  const auto& sets = acc.getRadialSets();

  BOOST_REQUIRE_EQUAL(sets.size(), 5);
  BOOST_CHECK_EQUAL(sets[0]->getTypeName(), "Reflectivity");
  BOOST_CHECK_EQUAL(sets[1]->getTypeName(), "ReflectivityPRF2");
  BOOST_CHECK_EQUAL(sets[2]->getTypeName(), "AliasedVelocity");
  BOOST_CHECK_EQUAL(sets[3]->getTypeName(), "Reflectivity_EXTRA");
  BOOST_CHECK_EQUAL(sets[4]->getTypeName(), "Reflectivity_EXTRA");

  // Verify TDWR SPG (C-Band over Message 31): strategy 1 -> VCP 90, waveform 1 -> ReflectivityLowPRF
  acc.reset();
  acc.setRadarName("TOKC");
  NEXRADMessage31Radial tdwrRad;

  std::memcpy(tdwrRad.radar, "TOKC", 4);
  tdwrRad.elevation_no   = 1;
  tdwrRad.elevation      = 0.6f;
  tdwrRad.radial_status  = 3;
  tdwrRad.has_vol_block  = true;
  tdwrRad.vol_block.vcp  = 1;
  tdwrRad.has_elev_block = true;
  tdwrRad.elev_block.waveform_type = 1;
  tdwrRad.moments["REF"] = mb;
  acc.processRadial(tdwrRad);
  tdwrRad.radial_status = 4;
  acc.processRadial(tdwrRad);

  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1);
  BOOST_CHECK_EQUAL(acc.getRadialSets()[0]->getTypeName(), "ReflectivityLowPRF");
  BOOST_CHECK_EQUAL(acc.getRadialSets()[0]->getVCP(), 90);
}

// 5. Legacy Message 1 radial decoding and conversion
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_LEGACY_MESSAGE1)
{
  std::vector<char> rawRadial(2432, 0);
  uint16_t msg_size = htobe16(1208);

  std::memcpy(&rawRadial[12], &msg_size, 2);
  rawRadial[15] = 1; // Message 1
  uint16_t num_segs = htobe16(1);

  std::memcpy(&rawRadial[24], &num_segs, 2);
  std::memcpy(&rawRadial[26], &num_segs, 2);

  uint16_t az_raw = htobe16(static_cast<uint16_t>(180.0f * (4096.0f / 180.0f) * 8.0f));
  uint16_t el_raw = htobe16(static_cast<uint16_t>(0.5f * (4096.0f / 180.0f) * 8.0f));
  int16_t range_1000 = htobe16(1000), gw_1000 = htobe16(1000), gates_3 = htobe16(3), ptr_100 = htobe16(100);

  std::memcpy(&rawRadial[36], &az_raw, 2);
  std::memcpy(&rawRadial[42], &el_raw, 2);
  std::memcpy(&rawRadial[44], &num_segs, 2);
  std::memcpy(&rawRadial[46], &range_1000, 2);
  std::memcpy(&rawRadial[50], &gw_1000, 2);
  std::memcpy(&rawRadial[54], &gates_3, 2);
  std::memcpy(&rawRadial[64], &ptr_100, 2);

  rawRadial[128 + 0] = 0;  // Missing
  rawRadial[128 + 1] = 1;  // RangeFolded
  rawRadial[128 + 2] = 66; // 0.0 dBZ

  NEXRADMessage1Radial m1;

  BOOST_REQUIRE(NEXRADMessage1Radial::read(rawRadial.data(), rawRadial.size(), m1));
  NEXRADMessage31Radial m31 = m1.toMessage31Radial("KTLX");

  BOOST_CHECK_EQUAL(m31.moments["REF"].dist_to_center_of_first_gate, 1000);
  BOOST_CHECK_EQUAL(m31.moments["REF"].data[0], Constants::MissingData);
  BOOST_CHECK_EQUAL(m31.moments["REF"].data[1], Constants::RangeFolded);
  BOOST_CHECK_CLOSE(m31.moments["REF"].data[2], 0.0f, 0.01f);

  NEXRADAccumulator acc;

  acc.setRadarName("KTLX");
  acc.setKeepCompletedRadialSets(true);
  m31.radial_status = 2;
  acc.processRadial(m31);
  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
  BOOST_CHECK_CLOSE(acc.getRadialSets()[0]->getDistanceToFirstGateM(), 1000.0, 0.01);
}

// 6. Metadata DataTables: Message 2 (RDAStatus), Message 3 (Performance), and HVAzNoise
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_METADATA_TABLES)
{
  NEXRADAccumulator acc;

  acc.setWriteHVAN(true);
  Time volTime(2023, 5, 20, 14, 0, 0);

  acc.setUseVolumeTime(true);
  acc.setVolumeStartTime(volTime);

  NEXRADMessage2RDAStatus msg2;

  msg2.rda_status       = 16;
  msg2.rda_build_number = 1900;
  acc.processMessage2(msg2);

  NEXRADMessage3Data msg3;

  msg3.communications.loop_back_test_status = 1;
  msg3.ame.ame_internal_temperature         = 24.5f;
  acc.processMessage3(msg3);

  std::vector<std::shared_ptr<DataType> > outputs;

  acc.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >& sweep) {
    outputs = sweep;
  });

  for (int r = 0; r < 2; ++r) {
    NEXRADMessage31Radial rad;
    std::memcpy(rad.radar, "KTLX", 4);
    rad.elevation_no       = 1;
    rad.elevation          = 0.5f;
    rad.azimuth            = r * 90.0f;
    rad.radial_status      = (r == 0) ? 0 : 2;
    rad.radial_time_days   = 19498;
    rad.radial_time_msecs  = 50730000 + r * 100;
    rad.has_vol_block      = true;
    rad.vol_block.site_lat = 35.333f;
    rad.vol_block.site_lon = -97.278f;
    rad.vol_block.site_ht  = 370;
    rad.vol_block.feedhorn_ht_above_ground = 20;
    rad.vol_block.zdr_calibration = 0.45f;
    rad.has_elev_block = true;
    rad.elev_block.waveform_type = 1;
    rad.has_rad_block = true;
    rad.radial_block.hor_noise_level = -75.0f;
    rad.radial_block.ver_noise_level = -76.0f;
    NEXRADMessage31MomentBlock mb;
    mb.num_gates       = 2;
    mb.data            = { 20.0f, 25.0f };
    rad.moments["REF"] = mb;
    acc.processRadial(rad);
  }

  bool foundHVAN = false, foundMsg2 = false, foundMsg3 = false;

  for (const auto& dt : outputs) {
    if (auto tbl = std::dynamic_pointer_cast<DataTable>(dt)) {
      std::string fdt;
      BOOST_CHECK(tbl->getString(Constants::FilenameDateTime, fdt));
      BOOST_CHECK_EQUAL(fdt, "20230520-140000");
      if (tbl->getTypeName() == "HVAzNoiseTable") {
        foundHVAN = true;
        BOOST_CHECK_EQUAL(tbl->getRowCount(), 2);
        BOOST_CHECK_EQUAL(tbl->getColumn("Azimuth").getUnits(), "degrees");
        BOOST_CHECK_EQUAL(tbl->getColumn("HorizontalNoise").getUnits(), "dimensionless");
        BOOST_CHECK_EQUAL(tbl->getColumn("VerticalNoise").getUnits(), "dimensionless");
      } else if (tbl->getTypeName() == "RDAStatusTable") {
        foundMsg2 = true;
        BOOST_CHECK_EQUAL(tbl->getRowCount(), 14);
        BOOST_CHECK_CLOSE(tbl->getColumn("RDABuildNumber").getCellAsFloat(0), 19.0f, 0.01f);
        BOOST_CHECK_EQUAL(tbl->getColumn("AverageTransmitterPower").getUnits(), "W");
        BOOST_CHECK_EQUAL(tbl->getColumn("HorzZHCalibrationCorrection").getUnits(), "dB");
        BOOST_CHECK_EQUAL(tbl->getColumn("BypassMapGenerationDate").getUnits(), "d");
        BOOST_CHECK_EQUAL(tbl->getColumn("BypassMapGenerationTime").getUnits(), "minutes");
        BOOST_CHECK_EQUAL(tbl->getColumn("ClutterFilterMapGenerationDate").getUnits(), "d");
        BOOST_CHECK_EQUAL(tbl->getColumn("ClutterFilterMapGenerationTime").getUnits(), "minutes");
        BOOST_CHECK_EQUAL(tbl->getColumn("VertZHCalibrationCorrection").getUnits(), "dB");
      } else if (tbl->getTypeName() == "MSG3DataTable") {
        foundMsg3 = true;
        BOOST_CHECK_EQUAL(tbl->getRowCount(), 1);
        BOOST_CHECK_CLOSE(tbl->getColumn("ame_internal_temperature").getCellAsFloat(0), 24.5f, 0.01f);
      }
    }
  }
  BOOST_CHECK(foundHVAN && foundMsg2 && foundMsg3);

  namespace fs = std::filesystem;
  fs::path tempOutDir    = fs::temp_directory_path() / "test_nexrad_metadata_xml";
  fs::path tempOutUncomp = fs::temp_directory_path() / "test_nexrad_metadata_xml_uncomp";

  fs::remove_all(tempOutDir);
  fs::remove_all(tempOutUncomp);
  fs::create_directories(tempOutDir);
  fs::create_directories(tempOutUncomp);

  BOOST_REQUIRE(NEXRADDecoder::writeSweepToNetcdf(outputs, tempOutDir.string(), false, false));

  const fs::path hvanGzPath = tempOutDir / "HVAzNoiseTable" / "00.50" / "20230520-140000.xml.gz";
  const fs::path rdaGzPath  = tempOutDir / "RDAStatusTable" / "00.00" / "20230520-140000.xml.gz";
  const fs::path msg3GzPath = tempOutDir / "MSG3DataTable" / "00.00" / "20230520-140000.xml.gz";

  BOOST_CHECK(fs::exists(hvanGzPath));
  BOOST_CHECK(fs::exists(rdaGzPath));
  BOOST_CHECK(fs::exists(msg3GzPath));

  // Verify no .txt or .txt.gz files were created anywhere in tempOutDir
  for (const auto& entry : fs::recursive_directory_iterator(tempOutDir)) {
    const std::string pstr = entry.path().string();
    BOOST_CHECK_MESSAGE(pstr.find(".txt") == std::string::npos,
      "Unexpected .txt output file found: " << pstr);
  }

  // Verify FML notifications use clean 3-token xml {indexlocation} <relPath>
  bool foundHvanFml = false;
  bool foundRdaFml  = false;

  for (const auto& entry : fs::directory_iterator(tempOutDir / "code_index.fam")) {
    if (entry.path().extension() == ".fml") {
      std::ifstream ifs(entry.path().string());
      std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
      if (content.find("<params>xml {indexlocation} HVAzNoiseTable/00.50/20230520-140000.xml.gz </params>") !=
        std::string::npos)
      {
        foundHvanFml = true;
      }
      if (content.find("<params>xml {indexlocation} RDAStatusTable/00.00/20230520-140000.xml.gz </params>") !=
        std::string::npos)
      {
        foundRdaFml = true;
      }
    }
  }
  BOOST_CHECK(foundHvanFml);
  BOOST_CHECK(foundRdaFml);

  // Verify raw decompressed XML payload contains DOCTYPE and height in Meters
  {
    std::vector<char> xmlBytes;
    BOOST_REQUIRE_GT(IOURL::read(URL(hvanGzPath.string()), xmlBytes), 0);
    std::string xmlStr(xmlBytes.begin(), xmlBytes.end());
    BOOST_CHECK(xmlStr.find("<!DOCTYPE datatable>") != std::string::npos);
    BOOST_CHECK(xmlStr.find("<length units=\"Meters\" value=\"390.000000\"/>") != std::string::npos);
  }

  // Round-trip read HVAzNoiseTable directly via IODataType::read<DataTable>
  auto hvanRead = IODataType::read<DataTable>(hvanGzPath.string(), "xml");

  BOOST_REQUIRE(hvanRead != nullptr);
  BOOST_CHECK_EQUAL(hvanRead->getTypeName(), "HVAzNoiseTable");
  BOOST_CHECK_EQUAL(hvanRead->getRowCount(), 2u);
  BOOST_CHECK_EQUAL(hvanRead->getSubType(), "00.50");
  BOOST_CHECK_EQUAL(hvanRead->getColumn("Azimuth").getUnits(), "degrees");
  BOOST_CHECK_CLOSE(hvanRead->getLocation().getLatitudeDeg(), 35.333f, 0.01f);
  BOOST_CHECK_CLOSE(hvanRead->getLocation().getLongitudeDeg(), -97.278f, 0.01f);
  BOOST_CHECK_CLOSE(hvanRead->getLocation().getHeightKM(), 0.390f, 0.01f);
  {
    std::string sysZdrStr;
    BOOST_REQUIRE(hvanRead->getString("System_Zdr", sysZdrStr));
    BOOST_CHECK_CLOSE(std::stof(sysZdrStr), 0.45f, 0.01f);
    std::string sysZdrUnit;
    BOOST_REQUIRE(hvanRead->getGlobalAttributes()->getString("System_Zdr-unit", sysZdrUnit));
    BOOST_CHECK_EQUAL(sysZdrUnit, "dB");
  }

  // Round-trip read HVAzNoiseTable via IndexHistory + rec.createObject()
  {
    IndexHistory hist("KTLX");
    BOOST_REQUIRE(hist.connect((tempOutDir / "code_index.fam").string(), TimeDuration(), false, true));
    auto hvanRecs = hist.getRecords("HVAzNoiseTable", "00.50");
    BOOST_REQUIRE_EQUAL(hvanRecs.size(), 1u);
    auto obj = std::dynamic_pointer_cast<DataTable>(hvanRecs.front().createObject());
    BOOST_REQUIRE(obj != nullptr);
    BOOST_CHECK_EQUAL(obj->getTypeName(), "HVAzNoiseTable");
    BOOST_CHECK_EQUAL(obj->getRowCount(), 2u);
    BOOST_CHECK_EQUAL(obj->getColumn("Azimuth").getUnits(), "degrees");
    BOOST_CHECK_CLOSE(obj->getLocation().getHeightKM(), 0.390f, 0.01f);
    hist.disconnect();
  }

  // Round-trip read RDAStatusTable via IODataType::read<DataTable>
  auto rdaRead = IODataType::read<DataTable>(rdaGzPath.string(), "xml");

  BOOST_REQUIRE(rdaRead != nullptr);
  BOOST_CHECK_EQUAL(rdaRead->getTypeName(), "RDAStatusTable");
  BOOST_CHECK_EQUAL(rdaRead->getRowCount(), 14u);
  BOOST_CHECK_EQUAL(rdaRead->getColumn("AverageTransmitterPower").getUnits(), "W");
  BOOST_CHECK_EQUAL(rdaRead->getColumn("HorzZHCalibrationCorrection").getUnits(), "dB");
  BOOST_CHECK_CLOSE(rdaRead->getColumn("RDABuildNumber").getCellAsFloat(0), 19.0f, 0.01f);

  // Also verify uncompressed mode writes .xml without .gz
  BOOST_REQUIRE(NEXRADDecoder::writeSweepToNetcdf(outputs, tempOutUncomp.string(), false, true));
  BOOST_CHECK(fs::exists(tempOutUncomp / "HVAzNoiseTable" / "00.50" / "20230520-140000.xml"));
  BOOST_CHECK(!fs::exists(tempOutUncomp / "HVAzNoiseTable" / "00.50" / "20230520-140000.xml.gz"));

  fs::remove_all(tempOutDir);
  fs::remove_all(tempOutUncomp);
}

// 7. Azimuthal Alignment (-A) and Nyquist Mutually Exclusive Storage
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_ALIGNMENT_AND_NYQUIST)
{
  NEXRADAccumulator acc;

  acc.setRadarName("KTLX");
  acc.setAlignmentResolution(1.0f);

  for (int i = 0; i < 360; ++i) {
    NEXRADMessage31Radial rad;
    std::memcpy(rad.radar, "KTLX", 4);
    rad.elevation_no  = 1;
    rad.elevation     = 0.5f;
    rad.azimuth       = std::fmod(180.0f + static_cast<float>(i), 360.0f);
    rad.az_spacing    = 2;
    rad.radial_status = (i == 0) ? 0 : ((i == 359) ? 2 : 1);
    rad.has_rad_block = true;
    rad.radial_block.nyquist_vel = (i < 180) ? 2500 : 3200; // Variable Nyquist -> 1D array
    NEXRADMessage31MomentBlock mb;
    mb.num_gates = 2;
    mb.dist_to_center_of_first_gate = 1000;
    mb.range_sample_interval        = 250;
    mb.data.assign(2, 100.0f + static_cast<float>(i));
    rad.moments["REF"] = mb;
    acc.processRadial(rad);
  }
  acc.flush();

  const auto& rsets = acc.getRadialSets();

  BOOST_REQUIRE_EQUAL(rsets.size(), 1);
  auto rs = rsets.front();

  BOOST_CHECK_EQUAL(rs->getNumRadials(), 360);
  BOOST_CHECK_CLOSE(rs->getAzimuthRef()[0], 0.0f, 1e-4f);
  BOOST_CHECK_CLOSE(rs->getFloat2DRef()[0][0], 280.0f, 1e-3f);
  BOOST_CHECK_CLOSE(rs->getFloat2DRef()[180][0], 100.0f, 1e-3f);
  BOOST_CHECK(rs->haveNyquistArray());
}

// 8. Directory Listener, NetCDF Serialization, and FML Notification Formatting
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_DIRECTORY_AND_NETCDF_FML_OUTPUT)
{
  namespace fs = std::filesystem;
  fs::path tempInDir  = fs::temp_directory_path() / "test_nexrad_in";
  fs::path tempOutDir = fs::temp_directory_path() / "test_nexrad_out";

  fs::remove_all(tempInDir);
  fs::remove_all(tempOutDir);
  fs::create_directories(tempInDir);
  fs::create_directories(tempOutDir);

  std::vector<char> ar2vData = createSyntheticNEXRAD();
  {
    std::ofstream ofs((tempInDir / "KATX_match.ar2v").string(), std::ios::binary);
    ofs.write(ar2vData.data(), ar2vData.size());
  }
  {
    std::ofstream ofs((tempInDir / "OTHER_KTLX_ignore.ar2v").string(), std::ios::binary);
    ofs.write(ar2vData.data(), ar2vData.size());
  }

  NEXRADStreamOptions opts;

  opts.inputDir  = tempInDir.string();
  opts.outputDir = tempOutDir.string();
  opts.radarName = "KATX";
  opts.pattern   = "KATX"; // Substring match
  opts.readAll   = true;
  opts.onceOnly  = true;
  opts.killFiles = true;

  NEXRADStreamReader streamReader(opts);

  BOOST_CHECK_EQUAL(streamReader.listenDirectory(), 1);
  BOOST_CHECK(!fs::exists(tempInDir / "KATX_match.ar2v"));
  BOOST_CHECK(fs::exists(tempInDir / "OTHER_KTLX_ignore.ar2v"));

  size_t fmlCount           = 0;
  bool foundFML             = false;
  bool foundNewVolumeFML    = false;
  bool foundNewElevationFML = false;
  bool foundReflectivityFML = false;

  auto hasSuffixWithTimestamp = [](const std::string& fname, const std::string& suffix) {
      return (fname.size() > suffix.size()) &&
             (fname.compare(fname.size() - suffix.size(), suffix.size(), suffix) == 0);
    };

  for (const auto& entry : fs::directory_iterator(tempOutDir / "code_index.fam")) {
    if (entry.path().extension() == ".fml") {
      ++fmlCount;
      const std::string fname = entry.path().filename().string();
      BOOST_CHECK_MESSAGE(fname.find("__") == std::string::npos,
        "Unexpected double underscore in FML filename: " << fname);

      if (hasSuffixWithTimestamp(fname, "_NewVolume_KATX_Event.fml")) {
        foundNewVolumeFML = true;
      } else if (hasSuffixWithTimestamp(fname, "_NewElevation_KATX_Event.fml")) {
        foundNewElevationFML = true;
      } else if (hasSuffixWithTimestamp(fname, "_Reflectivity_00.50_KATX_netcdf.fml")) {
        foundReflectivityFML = true;
      }

      std::ifstream ifs(entry.path().string());
      std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
      if ((content.find("<params>netcdf {indexlocation}") != std::string::npos) &&
        (content.find("Reflectivity/00.50/") != std::string::npos) )
      {
        foundFML = true;
      }
    }
  }
  BOOST_CHECK_GT(fmlCount, 0u);
  BOOST_CHECK(foundFML);
  BOOST_CHECK(foundNewVolumeFML);
  BOOST_CHECK(foundNewElevationFML);
  BOOST_CHECK(foundReflectivityFML);

  // Verify round-trip FMLIndex / IndexHistory resolution of {indexlocation}
  {
    IndexHistory hist("KATX");
    BOOST_REQUIRE(hist.connect((tempOutDir / "code_index.fam").string(), TimeDuration(), false, true));
    BOOST_CHECK(hist.isConnected());

    std::vector<Record> indexedRecords;
    hist.getAllRecords(indexedRecords);
    BOOST_CHECK_GT(indexedRecords.size(), 0u);

    auto refRecs = hist.getRecords("Reflectivity", "00.50");
    BOOST_CHECK_GT(refRecs.size(), 0u);

    for (const auto& rec : indexedRecords) {
      const std::string resolvedPath = rec.getFileName();
      BOOST_CHECK_MESSAGE(fs::exists(resolvedPath),
        "Resolved FML record path does not exist on disk: " << resolvedPath);
      BOOST_CHECK_MESSAGE(resolvedPath.rfind(tempOutDir.string(), 0) == 0,
        "Resolved FML record path '" << resolvedPath << "' did not expand {indexlocation} to '" << tempOutDir.string() <<
        "'");
    }
    hist.disconnect();
  }

  fs::remove_all(tempInDir);
  fs::remove_all(tempOutDir);
}

// 9. Real-time growing .ldm file tailing across poll iterations
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_REALTIME_GROWING_FILE_TAILING)
{
  namespace fs = std::filesystem;
  fs::path tempInDir  = fs::temp_directory_path() / "test_nexrad_tail_in";
  fs::path tempOutDir = fs::temp_directory_path() / "test_nexrad_tail_out";

  fs::remove_all(tempInDir);
  fs::remove_all(tempOutDir);
  fs::create_directories(tempInDir);
  fs::create_directories(tempOutDir);

  std::vector<char> ar2vData = createSyntheticNEXRAD();
  const size_t half    = ar2vData.size() / 2;
  const fs::path file1 = tempInDir / "20261210190904.ldm";
  const fs::path file2 = tempInDir / "20261210191400.ldm";

  {
    std::ofstream ofs(file1.string(), std::ios::binary);
    ofs.write(ar2vData.data(), static_cast<std::streamsize>(half));
  }

  NEXRADStreamOptions opts;

  opts.inputDir       = tempInDir.string();
  opts.outputDir      = tempOutDir.string();
  opts.radarName      = "KTLX";
  opts.onceOnly       = false;
  opts.readAll        = false;
  opts.killFiles      = true;
  opts.pollIntervalMs = 50;

  NEXRADStreamReader streamReader(opts);
  std::atomic<bool> stopFlag{ false };
  std::atomic<size_t> sweepCount{ 0 };

  streamReader.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >&) {
    sweepCount.fetch_add(1);
  });

  std::thread readerThread([&]() {
    streamReader.listenDirectory(&stopFlag);
    });

  // Allow at least 2 polls while the first file is only half-written
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  BOOST_CHECK_EQUAL(sweepCount.load(), 0);
  BOOST_CHECK(fs::exists(file1));

  // Append the second half of the first file
  {
    std::ofstream ofs(file1.string(), std::ios::binary | std::ios::app);
    ofs.write(ar2vData.data() + half, static_cast<std::streamsize>(ar2vData.size() - half));
  }

  for (int waitedMs = 0; (waitedMs < 1500) && (sweepCount.load() < 1); waitedMs += 25) {
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  BOOST_CHECK_EQUAL(sweepCount.load(), 1);

  // Write a complete second volume file to trigger finalization and deletion of file1
  {
    std::ofstream ofs(file2.string(), std::ios::binary);
    ofs.write(ar2vData.data(), static_cast<std::streamsize>(ar2vData.size()));
  }

  for (int waitedMs = 0; (waitedMs < 1500) && ((sweepCount.load() < 2) || fs::exists(file1)); waitedMs += 25) {
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }
  BOOST_CHECK_EQUAL(sweepCount.load(), 2);
  BOOST_CHECK(!fs::exists(file1));

  stopFlag.store(true);
  readerThread.join();

  fs::remove_all(tempInDir);
  fs::remove_all(tempOutDir);
}

// RadialSet::Create initializes default Azimuth vector cleanly and postRead validation remains intact
BOOST_AUTO_TEST_CASE(TEST_RADIALSET_CREATE_AND_POSTREAD_AZIMUTHS)
{
  const size_t numRadials = 360;
  const size_t numGates   = 16;
  auto rs = RadialSet::Create("Reflectivity", "dBZ", LLH(35.333, -97.278, 0.37), Time(), 0.5f, 2000.0f, 250.0f,
      numRadials, numGates);

  BOOST_REQUIRE(rs != nullptr);

  auto azVec = rs->getAzimuthVector();

  BOOST_REQUIRE(azVec != nullptr);
  auto& az = azVec->ref();

  BOOST_REQUIRE_EQUAL(az.size(), numRadials);
  BOOST_CHECK_CLOSE(az[0], 0.0f, 0.001f);
  BOOST_CHECK_CLOSE(az[1], 1.0f, 0.001f);
  BOOST_CHECK_CLOSE(az[numRadials - 1], 359.0f, 0.001f);

  BOOST_REQUIRE(rs->getBeamWidthVector() != nullptr);
  BOOST_REQUIRE(rs->getGateWidthVector() != nullptr);

  // postRead preserves populated Azimuth values
  az[0] = 0.25f;
  IOConfig cfg;

  rs->postRead(cfg);
  BOOST_CHECK_CLOSE(rs->getAzimuthRef()[0], 0.25f, 0.001f);

  // postRead still reconstructs missing Azimuths via validateArrays(true, ...)
  rs->deleteArrayName(RadialSet::Azimuth);
  BOOST_REQUIRE(rs->getAzimuthVector() == nullptr);
  Log::pauseLogging();
  rs->postRead(cfg);
  Log::restartLogging();

  auto rebuiltAz = rs->getAzimuthVector();

  BOOST_REQUIRE(rebuiltAz != nullptr);
  const auto& rebuilt = rebuiltAz->ref();

  BOOST_REQUIRE_EQUAL(rebuilt.size(), numRadials);
  BOOST_CHECK_CLOSE(rebuilt[0], 0.0f, 0.001f);
  BOOST_CHECK_CLOSE(rebuilt[1], 1.0f, 0.001f);
  BOOST_CHECK_CLOSE(rebuilt[numRadials - 1], 359.0f, 0.001f);
}

// Verify Record::getIDString() omits underscores for empty components
BOOST_AUTO_TEST_CASE(TEST_RECORD_GET_ID_STRING)
{
  Time t(2026, 12, 10, 19, 31, 26, 0.616);

  // Event data record with empty subtype
  Record eventRec({ "Event", "0" }, "Event", t, "NewVolume", "");

  eventRec.setSourceName("KBYX");
  const std::string eventId = eventRec.getIDString();

  BOOST_CHECK_EQUAL(eventId.find("__"), std::string::npos);
  BOOST_CHECK_EQUAL(eventId, eventRec.getTimeString() + "_NewVolume_KBYX_Event");

  // Normal sweep data record with non-empty subtype
  Record sweepRec({ "netcdf", "Reflectivity/00.50/file.netcdf.gz" }, "netcdf", t, "Reflectivity", "00.50");

  sweepRec.setSourceName("KATX");
  const std::string sweepId = sweepRec.getIDString();

  BOOST_CHECK_EQUAL(sweepId.find("__"), std::string::npos);
  BOOST_CHECK_EQUAL(sweepId, sweepRec.getTimeString() + "_Reflectivity_00.50_KATX_netcdf");

  // Data record with empty dataType, subType, sourceName, and empty params[0]
  Record emptyFieldsRec({ "" }, "", t, "", "");
  const std::string emptyFieldsId = emptyFieldsRec.getIDString();

  BOOST_CHECK_EQUAL(emptyFieldsId.find("__"), std::string::npos);
  BOOST_CHECK_EQUAL(emptyFieldsId, emptyFieldsRec.getTimeString());

  // Non-data record (empty params) with sourceName
  Record nonDataRec({ }, "", t, "Ignored", "Ignored");

  nonDataRec.setSourceName("KATX");
  const std::string nonDataId = nonDataRec.getIDString();

  BOOST_CHECK_EQUAL(nonDataId.find("__"), std::string::npos);
  BOOST_CHECK_EQUAL(nonDataId, nonDataRec.getTimeString() + "_KATX");
}

BOOST_AUTO_TEST_CASE(TEST_FML_RECORD_NOTIFIER_OUTPUT_FOLDER)
{
  FMLRecordNotifier defaultFam;
  std::string outDir, idxLoc;

  IOConfig cfg1;

  cfg1.set("outputfolder", "/tmp/KBYX");
  defaultFam.getOutputFolder(cfg1, outDir, idxLoc);
  BOOST_CHECK_EQUAL(outDir, "/tmp/KBYX/code_index.fam/");
  BOOST_CHECK_EQUAL(idxLoc, "/tmp/KBYX");

  IOConfig cfg2;

  cfg2.set("outputfolder", "/tmp/KBYX/");
  defaultFam.getOutputFolder(cfg2, outDir, idxLoc);
  BOOST_CHECK_EQUAL(outDir, "/tmp/KBYX/code_index.fam/");
  BOOST_CHECK_EQUAL(idxLoc, "/tmp/KBYX");

  IOConfig cfg3;

  cfg3.set("outputfolder", "/tmp/multi_out");
  cfg3.set("outputsubfolder", "KBYX");
  defaultFam.getOutputFolder(cfg3, outDir, idxLoc);
  BOOST_CHECK_EQUAL(outDir, "/tmp/multi_out/KBYX/code_index.fam/");
  BOOST_CHECK_EQUAL(idxLoc, "/tmp/multi_out/KBYX");

  FMLRecordNotifier explicitFam;

  explicitFam.initialize("/tmp/KBYX/code_index.fam");
  IOConfig cfg4;

  cfg4.set("outputfolder", "/tmp/ignored");
  cfg4.set("outputsubfolder", "KBYX");
  explicitFam.getOutputFolder(cfg4, outDir, idxLoc);
  BOOST_CHECK_EQUAL(outDir, "/tmp/KBYX/code_index.fam/");
  BOOST_CHECK_EQUAL(idxLoc, "/tmp/KBYX");

  FMLRecordNotifier explicitFamSlash;

  explicitFamSlash.initialize("/tmp/KBYX/code_index.fam/");
  explicitFamSlash.getOutputFolder(cfg4, outDir, idxLoc);
  BOOST_CHECK_EQUAL(outDir, "/tmp/KBYX/code_index.fam/");
  BOOST_CHECK_EQUAL(idxLoc, "/tmp/KBYX");
}

// 10. Uncompressed .ar2v reading (static IODataType::readBuffer and chunked NEXRADStreamReader)
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_UNCOMPRESSED_AR2V_STATIC_AND_STREAMING)
{
  std::vector<char> uncompAr2v;
  const char * volHdr = "AR2V0006.00100000000KTLX";

  uncompAr2v.insert(uncompAr2v.end(), volHdr, volHdr + 24);
  auto r1 = createSyntheticM31RadialBytes(0.0f, 0.5f, 3, 4, 1, 43200000);
  auto r2 = createSyntheticM31RadialBytes(0.5f, 0.5f, 2, 4, 2, 43200100);

  uncompAr2v.insert(uncompAr2v.end(), r1.begin(), r1.end());
  uncompAr2v.insert(uncompAr2v.end(), r2.begin(), r2.end());

  auto dt = IODataType::readBuffer<DataType>(uncompAr2v, "ar2v");

  BOOST_REQUIRE(dt != nullptr);
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);
  auto rs    = multi ? std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0)) :
    std::dynamic_pointer_cast<RadialSet>(dt);

  BOOST_REQUIRE(rs != nullptr);
  BOOST_CHECK_EQUAL(rs->getTypeName(), "Reflectivity");
  BOOST_CHECK_EQUAL(rs->getNumRadials(), 2u);
  BOOST_CHECK_CLOSE(rs->getDistanceToFirstGateM(), 2125.0, 0.01);
  BOOST_CHECK_CLOSE(rs->getAzimuthRef()[0], 359.75f, 0.01f);
  BOOST_CHECK_CLOSE(rs->getFloat2DRef().data()[2], 0.0f, 0.1f);
  BOOST_CHECK_CLOSE(rs->getFloat2DRef().data()[3], 17.0f, 0.1f);

  for (size_t chunkSize : { size_t{ 17 }, size_t{ 13 } }) {
    NEXRADStreamOptions opts;
    opts.radarName = "KTLX";
    NEXRADStreamReader streamReader(opts);
    std::vector<std::shared_ptr<RadialSet> > streamedSets;
    streamReader.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >& sweep) {
      for (const auto& item : sweep) {
        if (auto srs = std::dynamic_pointer_cast<RadialSet>(item)) {
          streamedSets.push_back(srs);
        }
      }
    });

    for (size_t off = 0; off < uncompAr2v.size(); off += chunkSize) {
      streamReader.pushBytes(uncompAr2v.data() + off, std::min<size_t>(chunkSize, uncompAr2v.size() - off));
    }
    streamReader.flush();

    BOOST_REQUIRE_EQUAL(streamedSets.size(), 1u);
    BOOST_CHECK_EQUAL(streamedSets[0]->getTypeName(), "Reflectivity");
    BOOST_CHECK_EQUAL(streamedSets[0]->getNumRadials(), 2u);
    BOOST_CHECK_CLOSE(streamedSets[0]->getDistanceToFirstGateM(), 2125.0, 0.01);
    BOOST_CHECK_CLOSE(streamedSets[0]->getAzimuthRef()[0], 359.75f, 0.01f);
  }

  // Verify ORDA redundant channel IDs (9 and 10) and 25 bytes of 0x00 padding before CTM header pushed 1 byte at a time
  BOOST_CHECK(isValidNEXRADChannelId(0));
  BOOST_CHECK(isValidNEXRADChannelId(1));
  BOOST_CHECK(isValidNEXRADChannelId(2));
  BOOST_CHECK(isValidNEXRADChannelId(8));
  BOOST_CHECK(isValidNEXRADChannelId(9));
  BOOST_CHECK(isValidNEXRADChannelId(10));
  BOOST_CHECK(!isValidNEXRADChannelId(3));
  BOOST_CHECK(!isValidNEXRADChannelId(7));
  BOOST_CHECK(!isValidNEXRADChannelId(11));
  BOOST_CHECK(!isValidNEXRADChannelId(255));

  r1[14] = 9;  // ORDA redundant channel 1 (bit 3 | bit 0)
  r2[14] = 10; // ORDA redundant channel 2 (bit 3 | bit 1)

  std::vector<char> redundantAr2v;

  redundantAr2v.insert(redundantAr2v.end(), volHdr, volHdr + 24);
  redundantAr2v.insert(redundantAr2v.end(), r1.begin(), r1.end());
  redundantAr2v.insert(redundantAr2v.end(), r2.begin(), r2.end());

  auto dtRedundant = IODataType::readBuffer<DataType>(redundantAr2v, "ar2v");

  BOOST_REQUIRE(dtRedundant != nullptr);
  auto multiRed = std::dynamic_pointer_cast<MultiDataType>(dtRedundant);
  auto rsRed    = multiRed ? std::dynamic_pointer_cast<RadialSet>(multiRed->getDataType(0)) :
    std::dynamic_pointer_cast<RadialSet>(dtRedundant);

  BOOST_REQUIRE(rsRed != nullptr);
  BOOST_CHECK_EQUAL(rsRed->getTypeName(), "Reflectivity");
  BOOST_CHECK_EQUAL(rsRed->getNumRadials(), 2u);
  BOOST_CHECK_CLOSE(rsRed->getDistanceToFirstGateM(), 2125.0, 0.01);

  std::vector<char> paddedUncompAr2v;

  paddedUncompAr2v.insert(paddedUncompAr2v.end(), volHdr, volHdr + 24);
  paddedUncompAr2v.insert(paddedUncompAr2v.end(), 25, 0); // 25 bytes of LDM null-padding
  paddedUncompAr2v.insert(paddedUncompAr2v.end(), r1.begin(), r1.end());
  paddedUncompAr2v.insert(paddedUncompAr2v.end(), r2.begin(), r2.end());

  {
    NEXRADStreamOptions opts;
    opts.radarName = "KTLX";
    NEXRADStreamReader streamReader(opts);
    std::vector<std::shared_ptr<RadialSet> > streamedSets;
    streamReader.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >& sweep) {
      for (const auto& item : sweep) {
        if (auto srs = std::dynamic_pointer_cast<RadialSet>(item)) {
          streamedSets.push_back(srs);
        }
      }
    });

    for (size_t off = 0; off < paddedUncompAr2v.size(); ++off) {
      streamReader.pushBytes(paddedUncompAr2v.data() + off, 1);
    }
    streamReader.flush();

    BOOST_REQUIRE_EQUAL(streamedSets.size(), 1u);
    BOOST_CHECK_EQUAL(streamedSets[0]->getTypeName(), "Reflectivity");
    BOOST_CHECK_EQUAL(streamedSets[0]->getNumRadials(), 2u);
    BOOST_CHECK_CLOSE(streamedSets[0]->getDistanceToFirstGateM(), 2125.0, 0.01);
    BOOST_CHECK_CLOSE(streamedSets[0]->getAzimuthRef()[0], 359.75f, 0.01f);
    BOOST_CHECK_CLOSE(streamedSets[0]->getFloat2DRef().data()[2], 0.0f, 0.1f);
    BOOST_CHECK_CLOSE(streamedSets[0]->getFloat2DRef().data()[3], 17.0f, 0.1f);
  }

  {
    NEXRADDecoder decoder;
    decoder.setRadarName("KTLX");
    std::vector<std::shared_ptr<RadialSet> > decodedSets;
    decoder.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >& sweep) {
      for (const auto& item : sweep) {
        if (auto srs = std::dynamic_pointer_cast<RadialSet>(item)) {
          decodedSets.push_back(srs);
        }
      }
    });

    for (size_t off = 0; off < paddedUncompAr2v.size(); ++off) {
      decoder.processBuffer(paddedUncompAr2v.data() + off, 1);
    }
    decoder.flush();

    BOOST_REQUIRE_EQUAL(decodedSets.size(), 1u);
    BOOST_CHECK_EQUAL(decodedSets[0]->getTypeName(), "Reflectivity");
    BOOST_CHECK_EQUAL(decodedSets[0]->getNumRadials(), 2u);
    BOOST_CHECK_CLOSE(decodedSets[0]->getDistanceToFirstGateM(), 2125.0, 0.01);
    BOOST_CHECK_CLOSE(decodedSets[0]->getAzimuthRef()[0], 359.75f, 0.01f);
    BOOST_CHECK_CLOSE(decodedSets[0]->getFloat2DRef().data()[2], 0.0f, 0.1f);
    BOOST_CHECK_CLOSE(decodedSets[0]->getFloat2DRef().data()[3], 17.0f, 0.1f);
  }
}

// 11. ZDR Bias Estimate Weighted Mean unsigned 16-bit scaling (ICD 2620002 Table XVII-B)
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_ZDR_BIAS_WEIGHTED_MEAN_SCALING)
{
  auto makeZdrBiasRadial = [](uint16_t rawBias) {
      std::vector<char> buf;

      for (int i = 0; i < 6; ++i) {
        writeBE16(buf, 0); // 12-byte CTM
      }
      size_t msgHdrPos = buf.size();

      writeBE16(buf, 0);
      buf.push_back(0);  // channel_id
      buf.push_back(31); // message_type = 31
      writeBE16(buf, 1);
      writeBE16(buf, 18765);
      writeBE32(buf, 43200000);
      writeBE16(buf, 1);
      writeBE16(buf, 1);

      size_t m31Start = buf.size();

      buf.insert(buf.end(), { 'K', 'T', 'L', 'X' });
      writeBE32(buf, 43200000);
      writeBE16(buf, 18765);
      writeBE16(buf, 1);
      writeBEFloat(buf, 0.0f);
      buf.push_back(0);
      buf.push_back(0);
      writeBE16(buf, 0);
      buf.push_back(1);
      buf.push_back(3); // startOfVolume
      buf.push_back(1);
      buf.push_back(0);
      writeBEFloat(buf, 0.5f);
      buf.push_back(0);
      buf.push_back(0);
      writeBE16(buf, 4);

      size_t ptrsPos = buf.size();

      for (int i = 0; i < 4; ++i) {
        writeBE32(buf, 0);
      }

      int32_t volOffset = static_cast<int32_t>(buf.size() - m31Start);

      buf.insert(buf.end(), { 'R', 'V', 'O', 'L' });
      writeBE16(buf, 46); // Build 20+ VOL block with ZDR bias
      buf.push_back(3);   // major_version = 3
      buf.push_back(0);   // minor_version = 0
      writeBEFloat(buf, 35.333f);
      writeBEFloat(buf, -97.278f);
      writeBE16(buf, 370);
      writeBE16(buf, 20);
      writeBEFloat(buf, 0.0f);
      writeBEFloat(buf, 450.0f);
      writeBEFloat(buf, 450.0f);
      writeBEFloat(buf, 0.0f);
      writeBEFloat(buf, 0.0f);
      writeBE16(buf, 212);
      writeBE16(buf, 0);
      writeBE16(buf, rawBias);

      int32_t elvOffset = static_cast<int32_t>(buf.size() - m31Start);

      buf.insert(buf.end(), { 'R', 'E', 'L', 'V' });
      writeBE16(buf, 12);
      writeBE16(buf, 0);
      writeBEFloat(buf, 0.0f);

      int32_t radOffset = static_cast<int32_t>(buf.size() - m31Start);

      buf.insert(buf.end(), { 'R', 'R', 'A', 'D' });
      writeBE16(buf, 20);
      writeBE16(buf, 0);
      writeBEFloat(buf, -80.0f);
      writeBEFloat(buf, -80.0f);
      writeBE16(buf, 3000);
      writeBE16(buf, 0);

      int32_t zdrOffset = static_cast<int32_t>(buf.size() - m31Start);

      buf.insert(buf.end(), { 'D', 'Z', 'D', 'R' });
      writeBE32(buf, 0);
      writeBE16(buf, 2);
      writeBE16(buf, 2125);
      writeBE16(buf, 250);
      writeBE16(buf, 0);
      writeBE16(buf, 0);
      buf.push_back(0);
      buf.push_back(8); // 8-bit ZDR moment block with scale=16, offset=128
      writeBEFloat(buf, 16.0f);
      writeBEFloat(buf, 128.0f);
      buf.push_back(static_cast<char>(128));
      buf.push_back(static_cast<char>(144));

      uint32_t beVol = htobe32(volOffset), beElv = htobe32(elvOffset);
      uint32_t beRad = htobe32(radOffset), beZdr = htobe32(zdrOffset);

      std::memcpy(&buf[ptrsPos + 0], &beVol, 4);
      std::memcpy(&buf[ptrsPos + 4], &beElv, 4);
      std::memcpy(&buf[ptrsPos + 8], &beRad, 4);
      std::memcpy(&buf[ptrsPos + 12], &beZdr, 4);

      uint16_t beHalfwords = htobe16(static_cast<uint16_t>((buf.size() - msgHdrPos) / 2));

      std::memcpy(&buf[msgHdrPos], &beHalfwords, 2);
      return buf;
    };

  std::vector<char> rawBytes = makeZdrBiasRadial(434);
  NEXRADMessage31Radial rad;

  BOOST_REQUIRE(NEXRADMessage31Radial::read(rawBytes.data(), rawBytes.size(), rad));
  BOOST_CHECK_EQUAL(rad.vol_block.major_version, 3);
  BOOST_CHECK_EQUAL(rad.vol_block.zdr_bias_estimate_weighted_mean, 434u);

  NEXRADAccumulator acc;

  acc.setRadarName("KTLX");
  acc.setKeepCompletedRadialSets(true);
  acc.processRadial(rad);
  rad.radial_status = 2;
  acc.processRadial(rad);

  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
  std::string biasStr;

  BOOST_REQUIRE(acc.getRadialSets()[0]->getString("ZDR_Bias_Estimate_Weighted_Mean", biasStr));
  BOOST_CHECK_EQUAL(biasStr, "0.500000");

  // Also verify rawBias == 0 -> DataUnavailable and rawBias == 1 -> RangeFolded
  acc.reset();
  acc.setRadarName("KTLX");
  acc.setKeepCompletedRadialSets(true);
  rad.radial_status = 3;
  rad.vol_block.zdr_bias_estimate_weighted_mean = 0;
  acc.processRadial(rad);
  rad.radial_status = 2;
  acc.processRadial(rad);
  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
  BOOST_REQUIRE(acc.getRadialSets()[0]->getString("ZDR_Bias_Estimate_Weighted_Mean", biasStr));
  BOOST_CHECK_EQUAL(biasStr, std::to_string(static_cast<double>(Constants::DataUnavailable)));

  acc.reset();
  acc.setRadarName("KTLX");
  acc.setKeepCompletedRadialSets(true);
  rad.radial_status = 3;
  rad.vol_block.zdr_bias_estimate_weighted_mean = 1;
  acc.processRadial(rad);
  rad.radial_status = 2;
  acc.processRadial(rad);
  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
  BOOST_REQUIRE(acc.getRadialSets()[0]->getString("ZDR_Bias_Estimate_Weighted_Mean", biasStr));
  BOOST_CHECK_EQUAL(biasStr, std::to_string(static_cast<double>(Constants::RangeFolded)));
}

// 12. VCP invalidation across volume boundary when VCP changes without a new Message 5
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_VCP_INVALIDATION_ACROSS_VOLUME)
{
  NEXRADAccumulator acc;

  acc.setRadarName("KTLX");
  acc.setSeparateSAILS(true);
  acc.setKeepCompletedRadialSets(true);

  NEXRADMessage5VCP vcp;

  vcp.pattern_number        = 212;
  vcp.vcp_supplemental_data = HW10_SAILS_VCP;
  NEXRADMessage5VCP::VCPElevation cut1;

  cut1.elevation_angle = 88; // ~0.5 deg
  cut1.waveform_type   = 1;
  cut1.sector1_spare   = HWE15_SAILS_CUT;
  vcp.elevations.push_back(cut1);
  acc.setVCP(vcp);
  BOOST_CHECK(acc.haveVCP());

  NEXRADMessage31MomentBlock mb;

  mb.num_gates = 2;
  mb.dist_to_center_of_first_gate = 2125;
  mb.range_sample_interval        = 250;
  mb.data.assign(2, 20.0f);

  // Volume 1: VCP 212
  NEXRADMessage31Radial r1;

  std::memcpy(r1.radar, "KTLX", 4);
  r1.elevation_no   = 1;
  r1.elevation      = 0.5f;
  r1.radial_status  = 3;
  r1.has_vol_block  = true;
  r1.vol_block.vcp  = 212;
  r1.has_elev_block = true;
  r1.moments["REF"] = mb;
  acc.processRadial(r1);
  r1.radial_status = 4;
  acc.processRadial(r1);

  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
  BOOST_CHECK_EQUAL(acc.getRadialSets()[0]->getTypeName(), "Reflectivity_EXTRA");

  // Volume 2: VCP switches to 35 without a new Message 5; stale VCP 212 must be cleared
  NEXRADMessage31Radial r2;

  std::memcpy(r2.radar, "KTLX", 4);
  r2.elevation_no   = 1;
  r2.elevation      = 0.9f;
  r2.radial_status  = 3;
  r2.has_vol_block  = true;
  r2.vol_block.vcp  = 35;
  r2.has_elev_block = true;
  r2.elev_block.sector1_spare = 0;
  r2.moments["REF"] = mb;
  acc.processRadial(r2);
  BOOST_CHECK(!acc.haveVCP());
  r2.radial_status = 2;
  acc.processRadial(r2);

  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 2u);
  BOOST_CHECK_EQUAL(acc.getRadialSets()[1]->getTypeName(), "Reflectivity");
  BOOST_CHECK_EQUAL(acc.getRadialSets()[1]->getVCP(), 35);
  BOOST_CHECK_CLOSE(acc.getRadialSets()[1]->getElevationDegs(), 0.9f, 0.01f);
  std::string sailsCutStr;

  BOOST_REQUIRE(acc.getRadialSets()[1]->getString("SAILS_CUT", sailsCutStr));
  BOOST_CHECK_EQUAL(sailsCutStr, "false");

  // setVolumeStartTime must also clear stale VCP
  acc.setVCP(vcp);
  BOOST_CHECK(acc.haveVCP());
  acc.setVolumeStartTime(Time());
  BOOST_CHECK(!acc.haveVCP());
}

// 13. Idle active-file finalization during real-time directory tailing in rLDMStreamReader
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_IDLE_ACTIVE_FILE_FINALIZATION)
{
  namespace fs = std::filesystem;
  fs::path tempInDir  = fs::temp_directory_path() / "test_nexrad_idle_in";
  fs::path tempOutDir = fs::temp_directory_path() / "test_nexrad_idle_out";

  fs::remove_all(tempInDir);
  fs::remove_all(tempOutDir);
  fs::create_directories(tempInDir);
  fs::create_directories(tempOutDir);

  // Build an incomplete sweep file (only radial_status = 0, no endOfElev/endOfVolume)
  std::vector<char> uncompressed = createSyntheticM31RadialBytes(0.0f, 0.5f, 0, 4, 1, 43200000);
  BZIP2DataFilter bzFilter;
  std::vector<char> compressed;

  bzFilter.reverse(uncompressed, compressed);

  std::vector<char> ldmFileBytes;
  const char * volHdr = "AR2V0001.00100000000KTLX";

  ldmFileBytes.insert(ldmFileBytes.end(), volHdr, volHdr + 24);
  writeBE32(ldmFileBytes, static_cast<uint32_t>(compressed.size()));
  ldmFileBytes.insert(ldmFileBytes.end(), compressed.begin(), compressed.end());

  const fs::path singleFile = tempInDir / "20261213010000.ldm";
  {
    std::ofstream ofs(singleFile.string(), std::ios::binary);
    ofs.write(ldmFileBytes.data(), static_cast<std::streamsize>(ldmFileBytes.size()));
  }

  NEXRADStreamOptions opts;

  opts.inputDir          = tempInDir.string();
  opts.outputDir         = tempOutDir.string();
  opts.radarName         = "KTLX";
  opts.onceOnly          = false;
  opts.readAll           = false;
  opts.killFiles         = true;
  opts.pollIntervalMs    = 50;
  opts.idleFileTimeoutMs = 150;

  NEXRADStreamReader streamReader(opts);
  std::atomic<bool> stopFlag{ false };
  std::atomic<size_t> sweepCount{ 0 };

  streamReader.setSweepCallback([&](const std::vector<std::shared_ptr<DataType> >&) {
    sweepCount.fetch_add(1);
  });

  std::thread readerThread([&]() {
    streamReader.listenDirectory(&stopFlag);
    });

  for (int waitedMs = 0; (waitedMs < 3000) && ((sweepCount.load() < 1) || fs::exists(singleFile)); waitedMs += 25) {
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  }

  BOOST_CHECK_EQUAL(sweepCount.load(), 1u);
  BOOST_CHECK(!fs::exists(singleFile));

  stopFlag.store(true);
  readerThread.join();

  fs::remove_all(tempInDir);
  fs::remove_all(tempOutDir);
}

// 14. Radar height with feedhorn_ht_above_ground + ConfigRadarInfo priority
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_RADAR_LOCATION_PRIORITY_AND_FEEDHORN_HEIGHT)
{
  NEXRADMessage31MomentBlock mb;

  mb.num_gates = 2;
  mb.dist_to_center_of_first_gate = 2125;
  mb.range_sample_interval        = 250;
  mb.data.assign(2, 15.0f);

  // A. Unknown radar ("ZZZZ") falls back to VOL block and adds site_ht + feedhorn_ht_above_ground
  {
    NEXRADAccumulator acc;
    acc.setRadarName("ZZZZ");
    acc.setKeepCompletedRadialSets(true);

    NEXRADMessage31Radial rad;
    std::memcpy(rad.radar, "ZZZZ", 4);
    rad.elevation_no       = 1;
    rad.elevation          = 0.5f;
    rad.azimuth            = 0.25f;
    rad.az_spacing         = 1;
    rad.radial_status      = 3;
    rad.has_vol_block      = true;
    rad.vol_block.site_lat = 24.5969f;
    rad.vol_block.site_lon = -81.7033f;
    rad.vol_block.site_ht  = 2;
    rad.vol_block.feedhorn_ht_above_ground = 25;
    rad.moments["REF"] = mb;
    acc.processRadial(rad);
    rad.azimuth       = 0.75f;
    rad.radial_status = 2;
    acc.processRadial(rad);

    BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
    auto rs = acc.getRadialSets()[0];
    BOOST_CHECK_CLOSE(rs->getLocation().getLatitudeDeg(), 24.5969, 0.001);
    BOOST_CHECK_CLOSE(rs->getLocation().getLongitudeDeg(), -81.7033, 0.001);
    BOOST_CHECK_CLOSE(rs->getLocation().getHeightKM(), 0.027, 0.01);

    rs->updateGlobalAttributes("RadialSet");
    double htMeters = 0.0;
    BOOST_REQUIRE(rs->getDouble(Constants::Height, htMeters));
    BOOST_CHECK_CLOSE(htMeters, 27.0, 0.01);
  }

  // B. Known radar in ConfigRadarInfo ("KBYX") prioritizes radarinfo.xml over VOL block
  if (ConfigRadarInfo::haveRadar("KBYX")) {
    NEXRADAccumulator acc;
    acc.setRadarName("KBYX");
    acc.setKeepCompletedRadialSets(true);

    NEXRADMessage31Radial rad;
    std::memcpy(rad.radar, "KBYX", 4);
    rad.elevation_no       = 1;
    rad.elevation          = 0.5f;
    rad.azimuth            = 0.25f;
    rad.az_spacing         = 1;
    rad.radial_status      = 3;
    rad.has_vol_block      = true;
    rad.vol_block.site_lat = 10.0f;
    rad.vol_block.site_lon = 10.0f;
    rad.vol_block.site_ht  = 100;
    rad.vol_block.feedhorn_ht_above_ground = 5;
    rad.moments["REF"] = mb;
    acc.processRadial(rad);
    rad.azimuth       = 0.75f;
    rad.radial_status = 2;
    acc.processRadial(rad);

    BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
    auto rs         = acc.getRadialSets()[0];
    LLH expectedLoc = ConfigRadarInfo::getLocation("KBYX");
    BOOST_CHECK_CLOSE(rs->getLocation().getLatitudeDeg(), expectedLoc.getLatitudeDeg(), 0.001);
    BOOST_CHECK_CLOSE(rs->getLocation().getLongitudeDeg(), expectedLoc.getLongitudeDeg(), 0.001);
    BOOST_CHECK_CLOSE(rs->getLocation().getHeightKM(), expectedLoc.getHeightKM(), 0.01);
  }
}

// 15. RangeToFirstGate parity and BeamWidth vs AzimuthalSpacing separation
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_RANGE_TO_FIRST_GATE_AND_BEAMWIDTH_VS_AZSPACING)
{
  NEXRADAccumulator acc;

  acc.setRadarName("ZZZZ");
  acc.setKeepCompletedRadialSets(true);

  NEXRADMessage31MomentBlock mb;

  mb.num_gates = 2;
  mb.dist_to_center_of_first_gate = 2125;
  mb.range_sample_interval        = 250;
  mb.data.assign(2, 20.0f);

  NEXRADMessage31Radial r0;

  std::memcpy(r0.radar, "ZZZZ", 4);
  r0.elevation_no       = 1;
  r0.elevation          = 0.5f;
  r0.azimuth            = 0.25f;
  r0.az_spacing         = 1; // 0.5 deg super-res
  r0.radial_status      = 3;
  r0.has_vol_block      = true;
  r0.vol_block.site_lat = 35.333f;
  r0.vol_block.site_lon = -97.278f;
  r0.vol_block.site_ht  = 370;
  r0.vol_block.feedhorn_ht_above_ground = 20;
  r0.moments["REF"] = mb;

  NEXRADMessage31Radial r1 = r0;

  r1.azimuth       = 0.75f;
  r1.radial_status = 2;

  acc.processRadial(r0);
  acc.processRadial(r1);

  BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
  auto rs = acc.getRadialSets()[0];

  BOOST_CHECK_CLOSE(rs->getDistanceToFirstGateM(), 2125.0, 0.01);

  auto bwPtr   = rs->getFloat1DPtr(RadialSet::BeamWidth);
  auto azSpPtr = rs->getFloat1DPtr(RadialSet::AzimuthalSpacing);

  BOOST_REQUIRE(bwPtr != nullptr);
  BOOST_REQUIRE(azSpPtr != nullptr);
  BOOST_CHECK_CLOSE((*bwPtr)[0], 1.0f, 0.01f);
  BOOST_CHECK_CLOSE((*bwPtr)[1], 1.0f, 0.01f);
  BOOST_CHECK_CLOSE((*azSpPtr)[0], 0.5f, 0.01f);
  BOOST_CHECK_CLOSE((*azSpPtr)[1], 0.5f, 0.01f);

  auto spVec = rs->getAzimuthSpacingVector();

  BOOST_REQUIRE(spVec != nullptr);
  BOOST_CHECK_CLOSE(spVec->ref()[0], 0.5f, 0.01f);

  auto proj = std::dynamic_pointer_cast<RadialSetProjection>(rs->getProjection());

  BOOST_REQUIRE(proj != nullptr);
  int radialNo = -1;
  int gateNo   = -1;

  BOOST_CHECK(proj->AzRangeToRadialGate(0.25, 2.2, radialNo, gateNo));
  BOOST_CHECK_EQUAL(radialNo, 0);
  BOOST_CHECK_EQUAL(gateNo, 0);

  BOOST_CHECK(proj->AzRangeToRadialGate(0.75, 2.2, radialNo, gateNo));
  BOOST_CHECK_EQUAL(radialNo, 1);
  BOOST_CHECK_EQUAL(gateNo, 0);

  // Radial 1 covers [0.5, 1.0) deg, not smeared to 1.5 deg by BeamWidth = 1.0
  BOOST_CHECK(!proj->AzRangeToRadialGate(1.25, 2.2, radialNo, gateNo));

  struct IteratorRecorder : public RadialSetCallback {
    std::vector<float> beamWidths;
    std::vector<float> centerAzs;
    void
    handleGate(RadialSetIterator * it) override
    {
      if (it->getCurrentGate() == 0) {
        beamWidths.push_back(it->getBeamWidthDegs());
        centerAzs.push_back(it->getCenterAzimuthDegs());
      }
    }
  };

  RadialSetIterator iter(*rs);
  IteratorRecorder rec;

  iter.iterateRadialGates(rec);
  BOOST_REQUIRE_EQUAL(rec.beamWidths.size(), 2u);
  BOOST_CHECK_CLOSE(rec.beamWidths[0], 1.0f, 0.01f);
  BOOST_CHECK_CLOSE(rec.beamWidths[1], 1.0f, 0.01f);
  BOOST_CHECK_CLOSE(rec.centerAzs[0], 0.25f, 0.01f);
  BOOST_CHECK_CLOSE(rec.centerAzs[1], 0.75f, 0.01f);
}

// 16. Mutually exclusive Global vs Array Nyquist modes + clean attributes NetCDF round-trip
BOOST_AUTO_TEST_CASE(TEST_NEXRAD_NYQUIST_MODES_AND_CLEAN_ATTRIBUTES_ROUNDTRIP)
{
  namespace fs = std::filesystem;

  NEXRADMessage31MomentBlock mb;

  mb.num_gates = 2;
  mb.dist_to_center_of_first_gate = 2125;
  mb.range_sample_interval        = 250;
  mb.data.assign(2, 10.0f);

  NEXRADMessage31Radial r0;

  std::memcpy(r0.radar, "ZZZZ", 4);
  r0.elevation_no       = 1;
  r0.elevation          = 0.5f;
  r0.azimuth            = 0.25f;
  r0.az_spacing         = 1;
  r0.radial_status      = 3;
  r0.has_vol_block      = true;
  r0.vol_block.site_lat = 24.5969f;
  r0.vol_block.site_lon = -81.7033f;
  r0.vol_block.site_ht  = 2;
  r0.vol_block.feedhorn_ht_above_ground = 25;
  r0.has_elev_block = true;
  r0.elev_block.dbz0_calibration_constant = -42.5f;
  r0.has_rad_block = true;
  r0.radial_block.nyquist_vel = 890; // 8.9 m/s
  r0.moments["VEL"] = mb;

  // A. Uniform Nyquist sweep -> Global Nyquist_Vel attribute only, no 1D NyquistVelocity array
  {
    NEXRADAccumulator acc;
    acc.setRadarName("ZZZZ");
    acc.setKeepCompletedRadialSets(true);

    NEXRADMessage31Radial r1 = r0;
    r1.azimuth       = 0.75f;
    r1.radial_status = 2;

    acc.processRadial(r0);
    acc.processRadial(r1);

    BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
    auto rs = acc.getRadialSets()[0];

    BOOST_CHECK(!rs->haveNyquistArray());
    BOOST_CHECK_CLOSE(rs->getGlobalNyquistVelocity(), 8.9f, 0.01f);

    std::string attrVal;
    BOOST_REQUIRE(rs->getGlobalAttributes()->getString("Nyquist_Vel-value", attrVal));
    BOOST_CHECK_CLOSE(std::stof(attrVal), 8.9f, 0.01f);
    BOOST_REQUIRE(rs->getGlobalAttributes()->getString("Nyquist_Vel-unit", attrVal));
    BOOST_CHECK_EQUAL(attrVal, "MetersPerSecond");

    std::string dummy;
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("Nyquist_Vel", dummy));
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("C", dummy));
    BOOST_REQUIRE(rs->getGlobalAttributes()->getString("C-value", attrVal));
    BOOST_CHECK_CLOSE(std::stof(attrVal), 42.5f, 0.01f);
    BOOST_CHECK(rs->getString("C", attrVal));

    const fs::path tempPath = fs::temp_directory_path() / "test_nexrad_nyquist_uniform_roundtrip.netcdf";
    fs::remove(tempPath);

    IOConfig writeCfg;
    writeCfg.set("filepathmode", "direct");
    writeCfg.set("outputfolder", tempPath.string());
    writeCfg.set("compress", "false");
    writeCfg.set("compression", "");

    std::vector<Record> recs;
    BOOST_REQUIRE(IODataType::write(rs, tempPath.string(), recs, "netcdf", writeCfg));
    BOOST_REQUIRE(fs::exists(tempPath));

    auto rsRead = IODataType::read<RadialSet>(tempPath.string(), "netcdf");
    BOOST_REQUIRE(rsRead != nullptr);
    BOOST_CHECK(!rsRead->haveNyquistArray());
    BOOST_CHECK_CLOSE(rsRead->getGlobalNyquistVelocity(), 8.9f, 0.01f);
    BOOST_REQUIRE(rsRead->getGlobalAttributes()->getString("Nyquist_Vel-value", attrVal));
    BOOST_CHECK_CLOSE(std::stof(attrVal), 8.9f, 0.01f);
    BOOST_CHECK(!rsRead->getGlobalAttributes()->getString("Nyquist_Vel", dummy));
    BOOST_CHECK(!rsRead->getGlobalAttributes()->getString("C", dummy));
    BOOST_REQUIRE(rsRead->getGlobalAttributes()->getString("C-value", attrVal));
    BOOST_CHECK_CLOSE(std::stof(attrVal), 42.5f, 0.01f);

    auto readBwPtr   = rsRead->getFloat1DPtr(RadialSet::BeamWidth);
    auto readAzSpPtr = rsRead->getFloat1DPtr(RadialSet::AzimuthalSpacing);
    BOOST_REQUIRE(readBwPtr != nullptr);
    BOOST_REQUIRE(readAzSpPtr != nullptr);
    BOOST_CHECK_CLOSE((*readBwPtr)[0], 1.0f, 0.01f);
    BOOST_CHECK_CLOSE((*readAzSpPtr)[0], 0.5f, 0.01f);
    BOOST_CHECK_CLOSE(rsRead->getDistanceToFirstGateM(), 2125.0, 0.01);

    fs::remove(tempPath);
  }

  // B. Varying Nyquist sweep -> 1D NyquistVelocity array only, global Nyquist_Vel scrubbed
  {
    NEXRADAccumulator acc;
    acc.setRadarName("ZZZZ");
    acc.setKeepCompletedRadialSets(true);

    NEXRADMessage31Radial r1 = r0;
    r1.azimuth       = 0.75f;
    r1.radial_status = 2;
    r1.radial_block.nyquist_vel = 1250; // 12.5 m/s

    acc.processRadial(r0);
    acc.processRadial(r1);

    BOOST_REQUIRE_EQUAL(acc.getRadialSets().size(), 1u);
    auto rs = acc.getRadialSets()[0];

    BOOST_REQUIRE(rs->haveNyquistArray());
    auto nyqPtr = rs->getFloat1DPtr(RadialSet::NyquistVelocity);
    BOOST_REQUIRE(nyqPtr != nullptr);
    BOOST_CHECK_CLOSE((*nyqPtr)[0], 8.9f, 0.01f);
    BOOST_CHECK_CLOSE((*nyqPtr)[1], 12.5f, 0.01f);

    std::string dummy;
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("Nyquist_Vel-value", dummy));
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("Nyquist_Vel", dummy));

    const fs::path tempPath = fs::temp_directory_path() / "test_nexrad_nyquist_array_roundtrip.netcdf";
    fs::remove(tempPath);

    IOConfig writeCfg;
    writeCfg.set("filepathmode", "direct");
    writeCfg.set("outputfolder", tempPath.string());
    writeCfg.set("compress", "false");
    writeCfg.set("compression", "");

    std::vector<Record> recs;
    BOOST_REQUIRE(IODataType::write(rs, tempPath.string(), recs, "netcdf", writeCfg));
    BOOST_REQUIRE(fs::exists(tempPath));

    auto rsRead = IODataType::read<RadialSet>(tempPath.string(), "netcdf");
    BOOST_REQUIRE(rsRead != nullptr);
    BOOST_REQUIRE(rsRead->haveNyquistArray());
    auto readNyqPtr = rsRead->getFloat1DPtr(RadialSet::NyquistVelocity);
    BOOST_REQUIRE(readNyqPtr != nullptr);
    BOOST_CHECK_CLOSE((*readNyqPtr)[0], 8.9f, 0.01f);
    BOOST_CHECK_CLOSE((*readNyqPtr)[1], 12.5f, 0.01f);
    BOOST_CHECK(!rsRead->getGlobalAttributes()->getString("Nyquist_Vel-value", dummy));
    BOOST_CHECK(!rsRead->getGlobalAttributes()->getString("Nyquist_Vel", dummy));

    fs::remove(tempPath);
  }
}

// 17. Harden RadialSet::validateArrays / postRead for legacy WDSSII 1D NyquistVelocity arrays
BOOST_AUTO_TEST_CASE(TEST_RADIALSET_VALIDATE_ARRAYS_NYQUIST)
{
  namespace fs = std::filesystem;

  const LLH radarLoc(35.0, -97.0, 0.3);
  const Time scanTime(1700000000, 0.0);
  IOConfig cfg;

  // Case 1a: All-MissingData (-99900) 1D array with no global attribute -> dropped, global == 0.0f
  {
    auto rs = RadialSet::Create("Reflectivity", "dBZ", radarLoc, scanTime, 0.5f, 2125.0f, 250.0f, 4, 2);
    auto nyq = rs->addFloat1D(RadialSet::NyquistVelocity, "MetersPerSecond", { 0 },
      static_cast<float>(Constants::MissingData));
    BOOST_REQUIRE(nyq != nullptr);
    BOOST_REQUIRE(rs->haveNyquistArray());

    rs->postRead(cfg);

    BOOST_CHECK(!rs->haveNyquistArray());
    BOOST_CHECK_EQUAL(rs->getGlobalNyquistVelocity(), 0.0f);
  }

  // Case 1b: All-zero / NaN 1D array -> dropped, global == 0.0f
  {
    auto rs = RadialSet::Create("Reflectivity", "dBZ", radarLoc, scanTime, 0.5f, 2125.0f, 250.0f, 4, 2);
    auto nyq = rs->addFloat1D(RadialSet::NyquistVelocity, "MetersPerSecond", { 0 }, 0.0f);
    BOOST_REQUIRE(nyq != nullptr);
    nyq->ref()[2] = std::numeric_limits<float>::quiet_NaN();
    nyq->ref()[3] = -5.0f;

    rs->postRead(cfg);

    BOOST_CHECK(!rs->haveNyquistArray());
    BOOST_CHECK_EQUAL(rs->getGlobalNyquistVelocity(), 0.0f);
  }

  // Case 1c: All-MissingData (-99900) 1D array alongside existing valid global Nyquist_Vel -> preserves global
  {
    auto rs = RadialSet::Create("Velocity", "MetersPerSecond", radarLoc, scanTime, 0.5f, 2125.0f, 250.0f, 4, 2);
    rs->setDataAttributeValue("Nyquist_Vel", "28.5", "MetersPerSecond");
    rs->addFloat1D(RadialSet::NyquistVelocity, "MetersPerSecond", { 0 },
      static_cast<float>(Constants::MissingData));

    rs->postRead(cfg);

    BOOST_CHECK(!rs->haveNyquistArray());
    BOOST_CHECK_CLOSE(rs->getGlobalNyquistVelocity(), 28.5f, 0.01f);
  }

  // Case 2: Uniform valid 1D array -> collapsed into global Nyquist_Vel (both in-memory and across NetCDF round-trip)
  {
    auto rs = RadialSet::Create("Velocity", "MetersPerSecond", radarLoc, scanTime, 0.5f, 2125.0f, 250.0f, 4, 2);
    rs->setDataAttributeValue("Nyquist_Vel", "28.69", "MetersPerSecond");
    auto nyq = rs->addFloat1D(RadialSet::NyquistVelocity, "MetersPerSecond", { 0 }, 28.69f);
    BOOST_REQUIRE(nyq != nullptr);
    nyq->ref()[2] = 28.6904f; // within 1e-3f tolerance

    rs->postRead(cfg);

    BOOST_CHECK(!rs->haveNyquistArray());
    BOOST_CHECK_CLOSE(rs->getGlobalNyquistVelocity(), 28.69f, 0.01f);

    std::string attrVal;
    BOOST_REQUIRE(rs->getGlobalAttributes()->getString("Nyquist_Vel-value", attrVal));
    BOOST_CHECK_CLOSE(std::stof(attrVal), 28.69f, 0.01f);
    BOOST_REQUIRE(rs->getGlobalAttributes()->getString("Nyquist_Vel-unit", attrVal));
    BOOST_CHECK_EQUAL(attrVal, "MetersPerSecond");

    const fs::path tempPath = fs::temp_directory_path() / "test_validate_arrays_uniform_nyq.netcdf";
    fs::remove(tempPath);

    IOConfig writeCfg;
    writeCfg.set("filepathmode", "direct");
    writeCfg.set("outputfolder", tempPath.string());
    writeCfg.set("compress", "false");
    writeCfg.set("compression", "");

    std::vector<Record> recs;
    BOOST_REQUIRE(IODataType::write(rs, tempPath.string(), recs, "netcdf", writeCfg));
    auto rsRead = IODataType::read<RadialSet>(tempPath.string(), "netcdf");
    BOOST_REQUIRE(rsRead != nullptr);
    BOOST_CHECK(!rsRead->haveNyquistArray());
    BOOST_CHECK_CLOSE(rsRead->getGlobalNyquistVelocity(), 28.69f, 0.01f);

    fs::remove(tempPath);
  }

  // Case 3: Varying valid 1D array + legacy global Nyquist_Vel -> array preserved, globals scrubbed
  {
    auto rs = RadialSet::Create("Velocity", "MetersPerSecond", radarLoc, scanTime, 0.5f, 2125.0f, 250.0f, 4, 2);
    rs->setDataAttributeValue("Nyquist_Vel", "28.69", "MetersPerSecond");
    rs->setString("Nyquist_Vel", "28.69");
    auto nyq = rs->addFloat1D(RadialSet::NyquistVelocity, "MetersPerSecond", { 0 }, 0.0f);
    BOOST_REQUIRE(nyq != nullptr);
    nyq->ref()[0] = 25.0f;
    nyq->ref()[1] = 25.0f;
    nyq->ref()[2] = 32.0f;
    nyq->ref()[3] = 32.0f;

    rs->postRead(cfg);

    BOOST_REQUIRE(rs->haveNyquistArray());
    auto nyqPtr = rs->getFloat1DPtr(RadialSet::NyquistVelocity);
    BOOST_REQUIRE(nyqPtr != nullptr);
    BOOST_REQUIRE_EQUAL(nyqPtr->size(), 4u);
    BOOST_CHECK_CLOSE((*nyqPtr)[0], 25.0f, 0.01f);
    BOOST_CHECK_CLOSE((*nyqPtr)[1], 25.0f, 0.01f);
    BOOST_CHECK_CLOSE((*nyqPtr)[2], 32.0f, 0.01f);
    BOOST_CHECK_CLOSE((*nyqPtr)[3], 32.0f, 0.01f);

    std::string dummy;
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("Nyquist_Vel-value", dummy));
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("Nyquist_Vel-unit", dummy));
    BOOST_CHECK(!rs->getGlobalAttributes()->getString("Nyquist_Vel", dummy));
  }
}

BOOST_AUTO_TEST_SUITE_END()
