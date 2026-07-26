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
 * @file             uec-scheme3-test.cc
 * @brief            Scheme 3 (CBFC + fused L1/L2) verification
 *
 * Validates:
 *  A) Normal (drain = C): ~1.0 line-rate, 0 loss
 *  B) Congested (temporary drain slowdown engaging L1→L2 spill, then recover):
 *     steady-state ~1.0 line-rate, 0 loss, L2 spill engaged
 */

#include "ns3/core-module.h"
#include "ns3/uec-scheme3.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecScheme3Test");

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
  uint64_t spillBytes;
  uint64_t spillEvents;
  uint64_t fillBytes;
  uint64_t peakL2;
  uint64_t peakFused;
  uint32_t bdpBytes;
  uint32_t l1Cap;
  uint32_t l2Cap;
  std::string csvPath;
};

static ScenarioResult
RunScenario (const std::string& name,
             DataRate lineRate,
             DataRate drainRate,
             Time rtt,
             Time duration,
             const std::string& outDir,
             DataRate congestDrain = DataRate ("0bps"),
             Time congestStart = Seconds (0),
             Time congestEnd = Seconds (0))
{
  std::cout << "\n=== Scenario: " << name << " ===" << std::endl;
  std::cout << "  lineRate=" << lineRate << " drain=" << drainRate
            << " RTT=" << rtt << " duration=" << duration;
  if (congestEnd > congestStart)
    {
      std::cout << " congestDrain=" << congestDrain
                << " window=[" << congestStart << "," << congestEnd << "]";
    }
  std::cout << std::endl;

  Ptr<UecScheme3LinkSim> sim = CreateObject<UecScheme3LinkSim> ();
  sim->Configure (lineRate,
                  rtt,
                  drainRate,
                  /*mtu*/ 1024,
                  /*l1*/ 0.8,
                  /*l2*/ 0.2,
                  /*highWM*/ 0.70,
                  /*lowWM*/ 0.35,
                  /*sample*/ MicroSeconds (20),
                  duration,
                  congestDrain,
                  congestStart,
                  congestEnd);
  sim->Run ();

  ScenarioResult r;
  r.lineRateRatio = sim->GetFinalLineRateRatio ();
  Scheme3Stats rx = sim->GetRxStats ();
  Scheme3Stats tx = sim->GetTxStats ();
  r.drops = rx.bytesDropped;
  r.spillBytes = rx.spillBytes;
  r.spillEvents = rx.spillEvents;
  r.fillBytes = rx.fillBytes;
  r.peakL2 = rx.peakL2Occupancy;
  r.peakFused = rx.peakFusedOccupancy;
  r.bdpBytes = sim->GetBdpBytes ();
  r.l1Cap = static_cast<uint32_t> (std::llround (r.bdpBytes * 0.8));
  r.l2Cap = static_cast<uint32_t> (std::llround (r.bdpBytes * 0.2));
  r.csvPath = outDir + "/scheme3_" + name + ".csv";
  sim->WriteCsv (r.csvPath);

  std::cout << "  BDP=" << r.bdpBytes << "B L1≈" << r.l1Cap << "B L2≈" << r.l2Cap << "B"
            << " ratio=" << r.lineRateRatio
            << " delivered=" << rx.bytesDeliveredUnique
            << " sent=" << tx.bytesSentFirst
            << " drops=" << r.drops
            << " spillBytes=" << r.spillBytes
            << " spillEvents=" << r.spillEvents
            << " fillBytes=" << r.fillBytes
            << " peakL2=" << r.peakL2
            << " peakFused=" << r.peakFused
            << std::endl;
  std::cout << "  CSV → " << r.csvPath << std::endl;
  return r;
}

int
main (int argc, char* argv[])
{
  std::string outDir = "results/scheme3";
  bool quiet = false;

  CommandLine cmd;
  cmd.AddValue ("outDir", "Directory for CSV outputs", outDir);
  cmd.AddValue ("quiet", "Reduce logging", quiet);
  cmd.Parse (argc, argv);

  if (!quiet)
    {
      LogComponentEnable ("UecScheme3Test", LOG_LEVEL_INFO);
      LogComponentEnable ("UecScheme3", LOG_LEVEL_WARN);
    }

  std::filesystem::create_directories (outDir);

  std::cout << "=== UEC Scheme3 (CBFC + fused L1 0.8 / L2 0.2) Verification ==="
            << std::endl;

  DataRate C ("100Gbps");
  Time rtt = MicroSeconds (2);
  Time duration = MilliSeconds (5);

  // A) Non-congested: drain = C → expect ~1.0 line-rate, 0 loss
  ScenarioResult normal = RunScenario ("normal", C, C, rtt, duration, outDir);

  ExpectTrue (normal.drops == 0, "normal: zero true drops");
  ExpectNear (normal.lineRateRatio, 1.0, 0.08,
              "normal: line-rate ratio ≈ 1.00 (±0.08)");

  // B) Congested: temporary drain slowdown fills L1 and spills to L2, then
  //    recover to drain=C → steady-state still ~1.0 line-rate, 0 loss.
  // Window sized to exceed L1 high-watermark (~0.7×0.8 BDP) so L2 engages.
  Time cStart = MicroSeconds (200);
  Time cEnd = MicroSeconds (800);
  ScenarioResult cong = RunScenario ("congested",
                                     C,
                                     C,
                                     rtt,
                                     duration,
                                     outDir,
                                     DataRate ("20Gbps"),
                                     cStart,
                                     cEnd);

  ExpectTrue (cong.drops == 0, "congested: zero true drops");
  ExpectNear (cong.lineRateRatio, 1.0, 0.10,
              "congested: post-recovery line-rate ratio ≈ 1.00 (±0.10)");
  ExpectTrue (cong.spillBytes > 0, "congested: L1→L2 spill engaged");
  ExpectTrue (cong.peakL2 > 0, "congested: L2 occupancy peaked above 0");
  ExpectTrue (cong.peakFused > cong.l1Cap / 2,
              "congested: fused occupancy rose under pressure");

  double deltaPct =
      (1.0 - cong.lineRateRatio / std::max (normal.lineRateRatio, 1e-9)) * 100.0;
  std::cout << "\n=== Throughput comparison ===" << std::endl;
  std::cout << "  normal ratio     = " << normal.lineRateRatio << std::endl;
  std::cout << "  congested ratio  = " << cong.lineRateRatio << std::endl;
  std::cout << "  relative delta   = " << deltaPct << "% (expect ≈0)" << std::endl;
  std::cout << "  congested spill  = " << cong.spillBytes << "B"
            << " events=" << cong.spillEvents << std::endl;

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << "normal_ratio=" << normal.lineRateRatio << "\n"
      << "congested_ratio=" << cong.lineRateRatio << "\n"
      << "relative_delta_pct=" << deltaPct << "\n"
      << "normal_drops=" << normal.drops << "\n"
      << "congested_drops=" << cong.drops << "\n"
      << "normal_spill_bytes=" << normal.spillBytes << "\n"
      << "congested_spill_bytes=" << cong.spillBytes << "\n"
      << "congested_peak_l2=" << cong.peakL2 << "\n"
      << "bdp_bytes=" << normal.bdpBytes << "\n"
      << "l1_frac=0.8\n"
      << "l2_frac=0.2\n";
  sum.close ();

  std::cout << "\n=== Summary ===" << std::endl;
  if (g_failures == 0)
    {
      std::cout << "All Scheme3 tests PASSED" << std::endl;
      return 0;
    }
  std::cerr << g_failures << " assertion(s) FAILED" << std::endl;
  return 1;
}
