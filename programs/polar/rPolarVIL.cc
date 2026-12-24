#include "rPolarVIL.h"

// Suggested command line for output evey 5 minutes:
//
// rPolarVIL -i /path/to/data/code_index.xml -o /path/to/output/location -sync "0 */5 * * * *" -I RadarID_Reflectivity
// rPolarVIL -i /path/to/index/rapio_index.xml -sync "0 */5 * * * *" -o /path/to/output/KCYS20170612/ -I KCYS_Reflectivity
//
// NOTE: Call with -I NAME_Reflectivity where NAME is the 4 letter id of the radar, example: "KTLX_Reflectivity"
//  This is a single radar algorithm. There is a different and seperate CONUS VIL algorithm. The LatLonGrid
//  output for this algorithm is "snapped" to the standard wdssii grid so that derived single radar outputs can
//  easily be joined into a COUNUS output.
//
// Standard RAPIO program entry point
int
main(int argc, char * argv[])
{
  rapio::PolarVIL alg = rapio::PolarVIL();

  alg.executeFromArgs(argc, argv);
}
