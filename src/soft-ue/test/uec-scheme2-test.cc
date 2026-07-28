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
 * @file             uec-scheme2-test.cc
 * @brief            Scheme 2 (CBFC 0.8 BDP + LLR speculative 0.2 BDP) verification
 *
 * Validates:
 *  A) No congestion (drain = C): ~1.0 line-rate, 0 loss, no (or negligible) NACK
 *  B) Congestion (drain = 0.8 C): ~0.8 line-rate (↓≈20%), 0 loss
 *
 * Writes CSV under results/scheme2/ for plotting.
 */

#include "ns3/core-module.h"
#include "ns3/uec-scheme2.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecScheme2Test");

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

static void
ExpectNear (double actual, double expected, double tol, const std::string& msg)
{
  if (std::fabs (actual - expected) > tol)
    {
      ++g_failures;
      std::cerr << "FAIL: " << msg << " (got " << actual
                << ", expected " << expected << " ±" << tol << ")" << std::endl;
    }
  else
    {
      std::cout << "PASS: " << msg << " (" << actual << ")" << std::endl;
    }
}

struct ScenarioResult
{
  double lineRateRatio;
  uint64_t drops;
  uint64_t nacks;
  uint64_t speculativeSends;
  uint64_t creditSends;
  uint32_t bdpBytes;
  std::string csvPath;
};

static ScenarioResult
RunScenario (const std::string& name,
             DataRate lineRate,
             DataRate drainRate,
             Time rtt,
             Time duration,
             const std::string& outDir)
{
  std::cout << "\n=== Scenario: " << name << " ===" << std::endl;
  std::cout << "  lineRate=" << lineRate << " drain=" << drainRate
            << " RTT=" << rtt << " duration=" << duration << std::endl;

  Ptr<UecScheme2LinkSim> sim = CreateObject<UecScheme2LinkSim> ();
  sim->Configure (lineRate,
                  rtt,
                  drainRate,
                  /*mtu*/ 1024,
                  /*real*/ 0.8,
                  /*spec*/ 0.2,
                  /*replay*/ 1.2,
                  /*sample*/ MicroSeconds (20),
                  duration);
  sim->Run ();

  ScenarioResult r;
  r.lineRateRatio = sim->GetFinalLineRateRatio ();
  r.drops = sim->GetRxStats ().bytesDropped;
  r.nacks = sim->GetRxStats ().nacks;
  r.speculativeSends = sim->GetTxStats ().speculativeSends;
  r.creditSends = sim->GetTxStats ().creditSends;
  r.bdpBytes = sim->GetBdpBytes ();
  r.csvPath = outDir + "/scheme2_" + name + ".csv";
  sim->WriteCsv (r.csvPath);

  Scheme2Stats tx = sim->GetTxStats ();
  Scheme2Stats rx = sim->GetRxStats ();
  std::cout << "  BDP=" << r.bdpBytes << "B"
            << " ratio=" << r.lineRateRatio
            << " delivered=" << rx.bytesDeliveredUnique
            << " firstSent=" << tx.bytesSentFirst
            << " retran=" << tx.bytesRetransmitted
            << " nacks=" << r.nacks
            << " drops=" << r.drops
            << " creditSends=" << r.creditSends
            << " specSends=" << r.speculativeSends
            << std::endl;
  std::cout << "  CSV → " << r.csvPath << std::endl;
  return r;
}

int
main (int argc, char* argv[])
{
  std::string outDir = "results/scheme2";
  bool quiet = false;

  CommandLine cmd;
  cmd.AddValue ("outDir", "Directory for CSV outputs", outDir);
  cmd.AddValue ("quiet", "Reduce logging", quiet);
  cmd.Parse (argc, argv);

  if (!quiet)
    {
      LogComponentEnable ("UecScheme2Test", LOG_LEVEL_INFO);
      LogComponentEnable ("UecScheme2", LOG_LEVEL_WARN);
    }

  std::filesystem::create_directories (outDir);

  std::cout << "=== UEC Scheme2 (CBFC 0.8 + LLR speculative 0.2) Verification ==="
            << std::endl;

  // Use a BDP-friendly setting: 100Gbps × 2µs RTT ≈ 25KB
  DataRate C ("100Gbps");
  Time rtt = MicroSeconds (2);
  Time duration = MilliSeconds (5);

  // A) Non-congested: drain = C → expect ~1.0 line-rate, 0 loss
  ScenarioResult normal = RunScenario ("normal",
                                       C,
                                       C,
                                       rtt,
                                       duration,
                                       outDir);

  ExpectTrue (normal.drops == 0, "normal: zero true drops");
  ExpectNear (normal.lineRateRatio, 1.0, 0.08,
              "normal: line-rate ratio ≈ 1.00 (±0.08)");
  ExpectTrue (normal.speculativeSends > 0,
              "normal: speculative quota actually spent (needed for line-rate)");
  // Allow a few transient NACKs at startup; should not dominate
  ExpectTrue (normal.nacks < 50, "normal: NACK count stays low");

  // B) Congested: drain = 0.8 C → expect ~0.80 line-rate (↓20%), 0 loss
  ScenarioResult cong = RunScenario ("congested",
                                     C,
                                     DataRate ("80Gbps"),
                                     rtt,
                                     duration,
                                     outDir);

  ExpectTrue (cong.drops == 0, "congested: zero true drops");
  ExpectNear (cong.lineRateRatio, 0.80, 0.10,
              "congested: line-rate ratio ≈ 0.80 (±0.10) i.e. ↓≈20%");
  ExpectTrue (cong.nacks > 0, "congested: bounce/NACK engaged");
  ExpectTrue (cong.lineRateRatio < normal.lineRateRatio - 0.05,
              "congested throughput clearly below normal");

  double dropPct = (1.0 - cong.lineRateRatio / std::max (normal.lineRateRatio, 1e-9)) * 100.0;
  std::cout << "\n=== Throughput delta ===" << std::endl;
  std::cout << "  normal ratio   = " << normal.lineRateRatio << std::endl;
  std::cout << "  congested ratio= " << cong.lineRateRatio << std::endl;
  std::cout << "  relative drop  = " << dropPct << "%" << std::endl;

  // Summary JSON-ish sidecar for the plotter
  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << "normal_ratio=" << normal.lineRateRatio << "\n"
      << "congested_ratio=" << cong.lineRateRatio << "\n"
      << "relative_drop_pct=" << dropPct << "\n"
      << "normal_nacks=" << normal.nacks << "\n"
      << "congested_nacks=" << cong.nacks << "\n"
      << "normal_drops=" << normal.drops << "\n"
      << "congested_drops=" << cong.drops << "\n"
      << "bdp_bytes=" << normal.bdpBytes << "\n";
  sum.close ();

  std::cout << "\n=== Summary ===" << std::endl;
  if (g_failures == 0)
    {
      std::cout << "All Scheme2 tests PASSED" << std::endl;
      return 0;
    }
  std::cerr << g_failures << " assertion(s) FAILED" << std::endl;
  return 1;
}
