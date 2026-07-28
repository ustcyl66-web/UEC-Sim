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
 * @file             uec-cbfc-baseline-flow.cc
 * @brief            Demo: 512×400G CBFC baseline with fixed equal buffer split
 */

#include "ns3/core-module.h"
#include "ns3/uec-cbfc-baseline.h"
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecCbfcBaselineFlow");

int
main (int argc, char* argv[])
{
  std::string outDir = "results/cbfc-baseline";
  CommandLine cmd;
  cmd.AddValue ("outDir", "CSV output directory", outDir);
  cmd.Parse (argc, argv);

  std::filesystem::create_directories (outDir);

  Ptr<UecCbfcBaselineSwitchSim> sim = CreateObject<UecCbfcBaselineSwitchSim> ();
  sim->Configure (DataRate ("400Gbps"),
                  /*distanceM*/ 2000.0,
                  /*ports*/ 512,
                  /*totalBuf*/ 480ull * 1000ull * 1000ull,
                  /*mtu*/ 1024,
                  MicroSeconds (20),
                  MilliSeconds (2.0));
  CbfcBaselineSwitchResult r = sim->Run ();
  sim->WritePortCsv (outDir + "/cbfc_baseline_ports.csv", r);
  sim->WriteTimeCsv (outDir + "/cbfc_baseline_time.csv");

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << "num_ports=" << r.numPorts << "\n"
      << "line_rate_bps=" << r.perPortLineRateBps << "\n"
      << "distance_m=2000\n"
      << "total_buffer_bytes=" << r.totalBufferBytes << "\n"
      << "per_port_buffer_bytes=" << r.perPortBufferBytes << "\n"
      << "bdp_bytes=" << r.bdpBytes << "\n"
      << "buffer_over_bdp="
      << (static_cast<double> (r.perPortBufferBytes) / std::max<uint64_t> (1, r.bdpBytes))
      << "\n"
      << "line_rate_port_count=" << r.lineRatePortCount << "\n"
      << "per_port_ratio=" << r.perPortRatio << "\n"
      << "per_port_goodput_bps=" << r.perPortGoodputBps << "\n"
      << "aggregate_goodput_bps=" << r.aggregateGoodputBps << "\n"
      << "aggregate_line_rate_bps=" << r.aggregateLineRateBps << "\n";
  sum.close ();

  std::cout << "line-rate ports=" << r.lineRatePortCount
            << " per-port ratio=" << r.perPortRatio
            << " aggregate Tbps=" << (r.aggregateGoodputBps / 1e12) << std::endl;
  std::cout << "Plot with: python3 scratch/Uec-CBFC-Baseline/plot_cbfc_baseline.py --indir "
            << outDir << std::endl;
  return 0;
}
