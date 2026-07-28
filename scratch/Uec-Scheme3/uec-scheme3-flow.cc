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
 * @file             uec-scheme3-flow.cc
 * @brief            Demo: Scheme3 CBFC + fused L1/L2 line-rate under congestion
 */

#include "ns3/core-module.h"
#include "ns3/uec-scheme3.h"
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecScheme3Flow");

int
main (int argc, char* argv[])
{
  std::string outDir = "results/scheme3";
  std::string lineRate = "100Gbps";
  double rttUs = 2.0;
  double durationMs = 5.0;

  CommandLine cmd;
  cmd.AddValue ("outDir", "CSV output directory", outDir);
  cmd.AddValue ("lineRate", "Line rate", lineRate);
  cmd.AddValue ("rttUs", "RTT in microseconds", rttUs);
  cmd.AddValue ("durationMs", "Simulation duration in ms", durationMs);
  cmd.Parse (argc, argv);

  LogComponentEnable ("UecScheme3Flow", LOG_LEVEL_INFO);
  std::filesystem::create_directories (outDir);

  DataRate C (lineRate);
  Time rtt = MicroSeconds (rttUs);
  Time dur = MilliSeconds (durationMs);

  auto runOne = [&] (const std::string& name,
                     DataRate drain,
                     DataRate congestDrain,
                     Time c0,
                     Time c1) {
    Ptr<UecScheme3LinkSim> sim = CreateObject<UecScheme3LinkSim> ();
    sim->Configure (C, rtt, drain, 1024, 0.8, 0.2, 0.70, 0.35,
                    MicroSeconds (20), dur, congestDrain, c0, c1);
    sim->Run ();
    std::string csv = outDir + "/scheme3_" + name + ".csv";
    sim->WriteCsv (csv);
    Scheme3Stats rx = sim->GetRxStats ();
    std::cout << name << ": ratio=" << sim->GetFinalLineRateRatio ()
              << " drops=" << rx.bytesDropped
              << " spill=" << rx.spillBytes
              << " peakL2=" << rx.peakL2Occupancy
              << " csv=" << csv << std::endl;
    return sim->GetFinalLineRateRatio ();
  };

  double n = runOne ("normal", C, DataRate ("0bps"), Seconds (0), Seconds (0));
  double c = runOne ("congested",
                     C,
                     DataRate ("20Gbps"),
                     MicroSeconds (200),
                     MicroSeconds (800));

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << "normal_ratio=" << n << "\n"
      << "congested_ratio=" << c << "\n"
      << "relative_delta_pct=" << ((1.0 - c / std::max (n, 1e-9)) * 100.0) << "\n";
  sum.close ();

  std::cout << "Scheme3 demo done. Plot with:\n"
            << "  python3 scratch/Uec-Scheme3/plot_scheme3.py --indir " << outDir
            << std::endl;
  return 0;
}
