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
 * @file             uec-scheme2-flow.cc
 * @brief            Demo: Scheme2 CBFC(0.8)+LLR speculative(0.2) line-rate vs congestion
 */

#include "ns3/core-module.h"
#include "ns3/uec-scheme2.h"
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecScheme2Flow");

int
main (int argc, char* argv[])
{
  std::string outDir = "results/scheme2";
  std::string lineRate = "100Gbps";
  double rttUs = 2.0;
  double durationMs = 1.0;

  CommandLine cmd;
  cmd.AddValue ("outDir", "CSV output directory", outDir);
  cmd.AddValue ("lineRate", "Line rate", lineRate);
  cmd.AddValue ("rttUs", "RTT in microseconds", rttUs);
  cmd.AddValue ("durationMs", "Simulation duration in ms", durationMs);
  cmd.Parse (argc, argv);

  LogComponentEnable ("UecScheme2Flow", LOG_LEVEL_INFO);
  std::filesystem::create_directories (outDir);

  DataRate C (lineRate);
  Time rtt = MicroSeconds (rttUs);
  Time dur = MilliSeconds (durationMs);

  auto runOne = [&] (const std::string& name, DataRate drain)
  {
    Ptr<UecScheme2LinkSim> sim = CreateObject<UecScheme2LinkSim> ();
    sim->Configure (C, rtt, drain, 1024, 0.8, 0.2, 1.2,
                    MicroSeconds (20), dur);
    sim->Run ();
    std::string csv = outDir + "/scheme2_" + name + ".csv";
    sim->WriteCsv (csv);
    std::cout << name << ": ratio=" << sim->GetFinalLineRateRatio ()
              << " nacks=" << sim->GetRxStats ().nacks
              << " drops=" << sim->GetRxStats ().bytesDropped
              << " csv=" << csv << std::endl;
    return sim->GetFinalLineRateRatio ();
  };

  double n = runOne ("normal", C);
  double c = runOne ("congested", DataRate (static_cast<uint64_t> (C.GetBitRate () * 0.8)));
  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << "normal_ratio=" << n << "\n"
      << "congested_ratio=" << c << "\n"
      << "relative_drop_pct=" << ((1.0 - c / std::max (n, 1e-9)) * 100.0) << "\n";
  sum.close ();

  std::cout << "Scheme2 demo done. Plot with:\n"
            << "  python3 scratch/Uec-Scheme2/plot_scheme2.py --indir " << outDir
            << std::endl;
  return 0;
}
