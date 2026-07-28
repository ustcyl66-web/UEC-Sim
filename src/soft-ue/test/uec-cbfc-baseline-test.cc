/*******************************************************************************
 * Copyright 2025 Soft UE Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 ******************************************************************************/

/**
 * @file             uec-cbfc-baseline-test.cc
 * @brief            Baseline CBFC fixed equal-buffer allocation cannot hit line-rate
 *
 * Scenario:
 *   - Switch: 512 × 400G ports
 *   - Shared buffer: 480 MB, fixed average split across ports
 *   - Link distance: 2 km (fiber ≈ 2e8 m/s → RTT ≈ 20 µs, BDP ≈ 1 MB/port)
 *   - Per-port buffer = 480MB/512 ≈ 0.9375 MB < 1 BDP
 *
 * Expectation:
 *   1) Ports achieving line-rate = 0
 *   2) Actual per-port / aggregate goodput reported (and plotted)
 */

#include "ns3/core-module.h"
#include "ns3/uec-cbfc-baseline.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecCbfcBaselineTest");

static int g_failures = 0;

static void
ExpectTrue (bool cond, const std::string& msg)
{
  if (!cond)
    {
      ++g_failures;
      std::cerr << "FAIL: " << msg << std::endl;
    }
  else
    {
      std::cout << "PASS: " << msg << std::endl;
    }
}

static std::string
FormatGbps (double bps)
{
  std::ostringstream oss;
  oss << std::fixed << std::setprecision (3) << (bps / 1e9) << " Gbps";
  return oss.str ();
}

static std::string
FormatTbps (double bps)
{
  std::ostringstream oss;
  oss << std::fixed << std::setprecision (3) << (bps / 1e12) << " Tbps";
  return oss.str ();
}

int
main (int argc, char* argv[])
{
  std::string outDir = "results/cbfc-baseline";
  bool quiet = false;
  uint32_t numPorts = 512;
  std::string lineRateStr = "400Gbps";
  double distanceM = 2000.0;
  uint64_t totalBufferMb = 480; // MB (decimal: 480×10^6 bytes)
  double durationMs = 2.0;

  CommandLine cmd;
  cmd.AddValue ("outDir", "Directory for CSV/summary outputs", outDir);
  cmd.AddValue ("quiet", "Reduce logging", quiet);
  cmd.AddValue ("numPorts", "Switch port count", numPorts);
  cmd.AddValue ("lineRate", "Per-port line rate", lineRateStr);
  cmd.AddValue ("distanceM", "Fiber distance in meters", distanceM);
  cmd.AddValue ("totalBufferMb", "Total shared buffer in MB (decimal)", totalBufferMb);
  cmd.AddValue ("durationMs", "Simulation duration (ms)", durationMs);
  cmd.Parse (argc, argv);

  if (!quiet)
    {
      LogComponentEnable ("UecCbfcBaselineTest", LOG_LEVEL_INFO);
      LogComponentEnable ("UecCbfcBaseline", LOG_LEVEL_WARN);
    }

  std::filesystem::create_directories (outDir);

  DataRate lineRate (lineRateStr);
  uint64_t totalBufferBytes = totalBufferMb * 1000ull * 1000ull;

  std::cout << "=== UEC Baseline CBFC (fixed equal buffer) Verification ===\n"
            << "  ports=" << numPorts
            << " lineRate=" << lineRate
            << " distance=" << distanceM << " m"
            << " totalBuffer=" << totalBufferMb << " MB"
            << std::endl;

  Ptr<UecCbfcBaselineSwitchSim> sim = CreateObject<UecCbfcBaselineSwitchSim> ();
  sim->Configure (lineRate,
                  distanceM,
                  numPorts,
                  totalBufferBytes,
                  /*mtu*/ 1024,
                  /*sample*/ MicroSeconds (20),
                  MilliSeconds (durationMs),
                  /*lineRateThreshold*/ 0.99);

  CbfcBaselineSwitchResult result = sim->Run ();

  double bufferOverBdp =
      static_cast<double> (result.perPortBufferBytes)
      / std::max<uint64_t> (1, result.bdpBytes);

  std::cout << std::fixed << std::setprecision (6);
  std::cout << "\n=== Geometry / allocation ===\n"
            << "  RTT              = " << sim->GetRtt () << "\n"
            << "  BDP / port       = " << result.bdpBytes << " B ("
            << (result.bdpBytes / 1.0e6) << " MB)\n"
            << "  Buffer / port    = " << result.perPortBufferBytes << " B ("
            << (result.perPortBufferBytes / 1.0e6) << " MB)\n"
            << "  Buffer / BDP     = " << bufferOverBdp << "\n";

  std::cout << "\n=== Throughput ===\n"
            << "  Per-port goodput = " << FormatGbps (result.perPortGoodputBps)
            << "  (ratio=" << result.perPortRatio << ")\n"
            << "  Per-port line    = " << FormatGbps (result.perPortLineRateBps) << "\n"
            << "  Aggregate goodput= " << FormatTbps (result.aggregateGoodputBps) << "\n"
            << "  Aggregate line   = " << FormatTbps (result.aggregateLineRateBps) << "\n"
            << "  Line-rate ports  = " << result.lineRatePortCount
            << " / " << result.numPorts << "\n";

  std::string portCsv = outDir + "/cbfc_baseline_ports.csv";
  std::string timeCsv = outDir + "/cbfc_baseline_time.csv";
  sim->WritePortCsv (portCsv, result);
  sim->WriteTimeCsv (timeCsv);
  std::cout << "  CSV → " << portCsv << "\n"
            << "  CSV → " << timeCsv << std::endl;

  // Assertions matching the requested proof points
  ExpectTrue (result.perPortBufferBytes < result.bdpBytes,
              "per-port fixed buffer is below 1 BDP (cannot sustain line-rate)");
  ExpectTrue (result.lineRatePortCount == 0,
              "line-rate port count == 0");
  ExpectTrue (result.perPortRatio < 0.99,
              "per-port goodput ratio clearly below line-rate threshold");
  ExpectTrue (result.perPortGoodputBps > 0.0,
              "actual per-port goodput is measured (>0)");
  ExpectTrue (result.aggregateGoodputBps > 0.0,
              "actual aggregate goodput is measured (>0)");
  // Sanity: should be near buffer/BDP of line-rate (within generous tolerance)
  ExpectTrue (std::fabs (result.perPortRatio - bufferOverBdp) < 0.08,
              "goodput ratio tracks buffer/BDP under CBFC window limit");

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << std::fixed << std::setprecision (8);
  sum << "num_ports=" << result.numPorts << "\n"
      << "line_rate_bps=" << result.perPortLineRateBps << "\n"
      << "distance_m=" << distanceM << "\n"
      << "total_buffer_bytes=" << result.totalBufferBytes << "\n"
      << "per_port_buffer_bytes=" << result.perPortBufferBytes << "\n"
      << "bdp_bytes=" << result.bdpBytes << "\n"
      << "buffer_over_bdp=" << bufferOverBdp << "\n"
      << "line_rate_port_count=" << result.lineRatePortCount << "\n"
      << "per_port_ratio=" << result.perPortRatio << "\n"
      << "per_port_goodput_bps=" << result.perPortGoodputBps << "\n"
      << "aggregate_goodput_bps=" << result.aggregateGoodputBps << "\n"
      << "aggregate_line_rate_bps=" << result.aggregateLineRateBps << "\n";
  sum.close ();

  std::cout << "\n=== Summary ===" << std::endl;
  if (g_failures == 0)
    {
      std::cout << "All Baseline CBFC tests PASSED" << std::endl;
      return 0;
    }
  std::cerr << g_failures << " assertion(s) FAILED" << std::endl;
  return 1;
}
