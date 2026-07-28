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
 * @file             uec-scheme1-vs-th7-distance.cc
 * @brief            Scheme1 vs 博通 TH7 throughput vs link distance (ns-3)
 *
 * Scenario:
 *   - 512 × 400G ports, total buffer 480 MB
 *   - Distance sweep: 1000 m → 3000 m, step 200 m
 *   - 博通 TH7 = baseline CBFC with fixed equal per-port buffer
 *   - Scheme1 = reserved + shared; hot port funded to 1 BDP
 *
 * Expectation:
 *   - Beyond ~equal-split distance (BDP ≈ per-port buffer), TH7 goodput falls
 *   - Scheme1 hot-port goodput stays at line-rate across the sweep
 *
 *   ./ns3 run uec-scheme1-vs-th7-distance -- --outDir=results/scheme1-distance
 */

#include "ns3/core-module.h"
#include "ns3/uec-cbfc-baseline.h"
#include "ns3/uec-scheme1.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecScheme1VsTh7Distance");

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
XmlEscape (const std::string& s)
{
  std::string o;
  for (char c : s)
    {
      switch (c)
        {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        default: o += c; break;
        }
    }
  return o;
}

struct DistancePoint
{
  double distanceM;
  double bdpBytes;
  double th7Gbps;
  double scheme1Gbps;
  double lineRateGbps;
  double th7Ratio;
  double scheme1Ratio;
};

static void
WriteCsv (const std::string& path, const std::vector<DistancePoint>& pts)
{
  std::ofstream ofs (path.c_str ());
  ofs << "distance_m,bdp_bytes,line_rate_gbps,th7_gbps,scheme1_gbps,th7_ratio,scheme1_ratio\n";
  ofs << std::fixed << std::setprecision (6);
  for (const auto& p : pts)
    {
      ofs << p.distanceM << ","
          << p.bdpBytes << ","
          << p.lineRateGbps << ","
          << p.th7Gbps << ","
          << p.scheme1Gbps << ","
          << p.th7Ratio << ","
          << p.scheme1Ratio << "\n";
    }
}

/**
 * @brief Line chart: distance (m) vs throughput (Gbps), 5.94×3.35 cm
 */
static void
WriteDistanceSvg (const std::string& path,
                  const std::vector<DistancePoint>& pts,
                  double lineRateGbps)
{
  const double W = 1100;
  const double H = 620;
  const char* physW = "5.94cm";
  const char* physH = "3.35cm";
  const double L = 85;
  const double R = 35;
  const double T = 50;
  const double B = 70;
  const double plotW = W - L - R;
  const double plotH = H - T - B;

  double xMin = pts.front ().distanceM;
  double xMax = pts.back ().distanceM;
  double yMax = lineRateGbps * 1.15;

  auto xMap = [&] (double d) {
    return L + (d - xMin) / (xMax - xMin) * plotW;
  };
  auto yMap = [&] (double g) {
    return T + plotH - (g / yMax) * plotH;
  };

  std::ofstream ofs (path.c_str ());
  ofs << std::fixed << std::setprecision (2);
  ofs << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << physW
      << "\" height=\"" << physH << "\" viewBox=\"0 0 " << W << " " << H << "\">\n"
      << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n"
      << "<text x=\"" << (W / 2) << "\" y=\"32\" text-anchor=\"middle\" "
      << "font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"22\" font-weight=\"bold\">"
      << XmlEscape ("方案1 vs 博通 TH7：吞吐随链路距离") << "</text>\n";

  // Axes + grid
  ofs << "<line x1=\"" << L << "\" y1=\"" << (T + plotH) << "\" x2=\"" << (L + plotW)
      << "\" y2=\"" << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n"
      << "<line x1=\"" << L << "\" y1=\"" << T << "\" x2=\"" << L << "\" y2=\""
      << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n";

  for (int i = 0; i <= 4; ++i)
    {
      double v = yMax * i / 4.0;
      double y = yMap (v);
      ofs << "<line x1=\"" << L << "\" y1=\"" << y << "\" x2=\"" << (L + plotW)
          << "\" y2=\"" << y << "\" stroke=\"#eee\" stroke-width=\"1\"/>\n"
          << "<text x=\"" << (L - 8) << "\" y=\"" << (y + 4)
          << "\" text-anchor=\"end\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"14\">" << static_cast<int> (std::lround (v)) << "</text>\n";
    }
  ofs << "<text x=\"24\" y=\"" << (T + plotH / 2)
      << "\" text-anchor=\"middle\" transform=\"rotate(-90 24 " << (T + plotH / 2)
      << ")\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"16\">吞吐 (Gbps)</text>\n";

  // X ticks every 400 m for readability
  for (double d = 1000; d <= 3000 + 1e-6; d += 400)
    {
      double x = xMap (d);
      ofs << "<line x1=\"" << x << "\" y1=\"" << (T + plotH) << "\" x2=\"" << x
          << "\" y2=\"" << (T + plotH + 6) << "\" stroke=\"#333\" stroke-width=\"1.5\"/>\n"
          << "<text x=\"" << x << "\" y=\"" << (T + plotH + 24)
          << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"13\">" << static_cast<int> (d) << "</text>\n";
    }
  ofs << "<text x=\"" << (L + plotW / 2) << "\" y=\"" << (H - 18)
      << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"16\">链路距离 (m)</text>\n";

  // Line-rate reference
  double yC = yMap (lineRateGbps);
  ofs << "<line x1=\"" << L << "\" y1=\"" << yC << "\" x2=\"" << (L + plotW)
      << "\" y2=\"" << yC << "\" stroke=\"#888\" stroke-dasharray=\"6,4\" stroke-width=\"1.5\"/>\n"
      << "<text x=\"" << (L + plotW - 4) << "\" y=\"" << (yC - 6)
      << "\" text-anchor=\"end\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"12\" fill=\"#666\">线速 " << static_cast<int> (lineRateGbps)
      << "G</text>\n";

  auto poly = [&] (auto getter, const std::string& color, const std::string& /*name*/) {
    ofs << "<polyline fill=\"none\" stroke=\"" << color << "\" stroke-width=\"3\" points=\"";
    for (size_t i = 0; i < pts.size (); ++i)
      {
        double x = xMap (pts[i].distanceM);
        double y = yMap (getter (pts[i]));
        ofs << x << "," << y;
        if (i + 1 < pts.size ())
          {
            ofs << " ";
          }
      }
    ofs << "\"/>\n";
    for (const auto& p : pts)
      {
        ofs << "<circle cx=\"" << xMap (p.distanceM) << "\" cy=\"" << yMap (getter (p))
            << "\" r=\"3.5\" fill=\"" << color << "\"/>\n";
      }
  };

  poly ([] (const DistancePoint& p) { return p.scheme1Gbps; }, "#1B4F72", "方案1");
  poly ([] (const DistancePoint& p) { return p.th7Gbps; }, "#C44536", "博通 TH7");

  // Legend
  double lx = L + 12;
  double ly = T + 14;
  ofs << "<rect x=\"" << lx << "\" y=\"" << ly << "\" width=\"18\" height=\"4\" fill=\"#1B4F72\"/>\n"
      << "<text x=\"" << (lx + 26) << "\" y=\"" << (ly + 6)
      << "\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"14\">"
      << XmlEscape ("方案1（保持线速）") << "</text>\n"
      << "<rect x=\"" << lx << "\" y=\"" << (ly + 22) << "\" width=\"18\" height=\"4\" fill=\"#C44536\"/>\n"
      << "<text x=\"" << (lx + 26) << "\" y=\"" << (ly + 28)
      << "\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"14\">"
      << XmlEscape ("博通 TH7（超距后下降）") << "</text>\n";

  ofs << "</svg>\n";
}

static void
MaybeRasterize (const std::string& svgPath, const std::string& pngPath)
{
  const int pxW = 701; // 5.94cm @ 300DPI
  const int pxH = 396; // 3.35cm @ 300DPI
  std::string cmd1 = "rsvg-convert -w " + std::to_string (pxW) + " -h " + std::to_string (pxH)
                     + " \"" + svgPath + "\" -o \"" + pngPath + "\" 2>/dev/null";
  if (std::system (cmd1.c_str ()) == 0)
    {
      return;
    }
  std::string cmd2 = "convert -density 300 -resize " + std::to_string (pxW) + "x"
                     + std::to_string (pxH) + "! \"" + svgPath + "\" \"" + pngPath
                     + "\" 2>/dev/null";
  (void) std::system (cmd2.c_str ());
}

static void
CopyArtifact (const std::string& src, const std::string& dst)
{
  std::error_code ec;
  std::filesystem::create_directories (std::filesystem::path (dst).parent_path (), ec);
  std::filesystem::copy_file (src, dst, std::filesystem::copy_options::overwrite_existing, ec);
}

int
main (int argc, char* argv[])
{
  std::string outDir = "results/scheme1-distance";
  uint32_t numPorts = 512;
  std::string lineRateStr = "400Gbps";
  uint64_t totalBufferMb = 480;
  uint64_t sharedBufferMb = 240; // half pool as shared for Scheme1
  double distStartM = 1000.0;
  double distEndM = 3000.0;
  double distStepM = 200.0;
  double durationMs = 1.0;

  CommandLine cmd;
  cmd.AddValue ("outDir", "Output directory", outDir);
  cmd.AddValue ("numPorts", "Switch port count", numPorts);
  cmd.AddValue ("lineRate", "Per-port line rate", lineRateStr);
  cmd.AddValue ("totalBufferMb", "Total buffer MB (decimal)", totalBufferMb);
  cmd.AddValue ("sharedBufferMb", "Scheme1 shared pool MB", sharedBufferMb);
  cmd.AddValue ("distStartM", "Start distance (m)", distStartM);
  cmd.AddValue ("distEndM", "End distance (m)", distEndM);
  cmd.AddValue ("distStepM", "Distance step (m)", distStepM);
  cmd.AddValue ("durationMs", "Per-link sim duration (ms)", durationMs);
  cmd.Parse (argc, argv);

  std::filesystem::create_directories (outDir);
  LogComponentEnable ("UecScheme1VsTh7Distance", LOG_LEVEL_INFO);
  LogComponentEnable ("UecScheme1", LOG_LEVEL_ERROR);
  LogComponentEnable ("UecCbfcBaseline", LOG_LEVEL_ERROR);

  DataRate lineRate (lineRateStr);
  double lineRateGbps = lineRate.GetBitRate () / 1e9;
  uint64_t totalBufferBytes = totalBufferMb * 1000ull * 1000ull;
  uint64_t sharedBufferBytes = sharedBufferMb * 1000ull * 1000ull;
  uint64_t perPortEqual = totalBufferBytes / numPorts;

  std::cout << "=== Scheme1 vs 博通 TH7 distance sweep ===\n"
            << "  ports=" << numPorts << " C=" << lineRate
            << " totalBuf=" << totalBufferMb << " MB"
            << " shared=" << sharedBufferMb << " MB\n"
            << "  equal-split/port=" << perPortEqual << " B\n"
            << "  distance=" << distStartM << ".." << distEndM
            << " step " << distStepM << " m\n";

  Ptr<UecScheme1Allocator> allocator = CreateObject<UecScheme1Allocator> ();
  std::vector<DistancePoint> points;

  for (double dist = distStartM; dist <= distEndM + 1e-6; dist += distStepM)
    {
      double oneWay = dist / 2.0e8;
      Time rtt = Seconds (2.0 * oneWay);
      uint64_t bdp = static_cast<uint64_t> (
          std::llround (rtt.GetSeconds () * lineRate.GetBitRate () / 8.0));

      // --- 博通 TH7: fixed equal buffer ---
      Ptr<UecCbfcBaselineLinkSim> th7 = CreateObject<UecCbfcBaselineLinkSim> ();
      th7->Configure (lineRate, rtt, perPortEqual, 1024,
                      MicroSeconds (20), MilliSeconds (durationMs));
      th7->Run ();
      double th7Ratio = th7->GetFinalLineRateRatio ();
      double th7Gbps = th7Ratio * lineRateGbps;

      // --- Scheme1: fund a hot port to 1 BDP from reserved+shared ---
      Scheme1Allocation alloc = allocator->Allocate (totalBufferBytes,
                                                     sharedBufferBytes,
                                                     numPorts,
                                                     bdp,
                                                     /*hotDemand*/ 1);
      uint64_t hotBuf = alloc.hotPortBufferBytes;
      if (alloc.hotLineRatePorts == 0)
        {
          // Shared too small for this BDP — fall back to reserved only
          hotBuf = alloc.reservedPerPortBytes;
        }

      Ptr<UecCbfcBaselineLinkSim> s1 = CreateObject<UecCbfcBaselineLinkSim> ();
      s1->Configure (lineRate, rtt, hotBuf, 1024,
                     MicroSeconds (20), MilliSeconds (durationMs));
      s1->Run ();
      double s1Ratio = s1->GetFinalLineRateRatio ();
      double s1Gbps = s1Ratio * lineRateGbps;

      DistancePoint p;
      p.distanceM = dist;
      p.bdpBytes = static_cast<double> (bdp);
      p.lineRateGbps = lineRateGbps;
      p.th7Gbps = th7Gbps;
      p.scheme1Gbps = s1Gbps;
      p.th7Ratio = th7Ratio;
      p.scheme1Ratio = s1Ratio;
      points.push_back (p);

      std::cout << std::fixed << std::setprecision (1)
                << "  dist=" << dist << "m BDP=" << (bdp / 1e6) << "MB"
                << " TH7=" << th7Gbps << "G (" << std::setprecision (3) << th7Ratio << ")"
                << " Scheme1=" << std::setprecision (1) << s1Gbps << "G ("
                << std::setprecision (3) << s1Ratio << ")\n";
    }

  WriteCsv (outDir + "/scheme1_vs_th7_distance.csv", points);

  std::string svgPath = outDir + "/scheme1_vs_th7_distance.svg";
  std::string pngPath = outDir + "/scheme1_vs_th7_distance.png";
  WriteDistanceSvg (svgPath, points, lineRateGbps);
  MaybeRasterize (svgPath, pngPath);

  // Assertions
  // Early distances (BDP << equal buffer): both near line-rate
  ExpectTrue (points.front ().scheme1Ratio >= 0.95,
              "Scheme1 near line-rate at shortest distance");
  ExpectTrue (points.front ().th7Ratio >= 0.95,
              "TH7 near line-rate at shortest distance (BDP < equal buffer)");

  // Longest distance: Scheme1 still line-rate, TH7 clearly below
  ExpectTrue (points.back ().scheme1Ratio >= 0.95,
              "Scheme1 stays near line-rate at 3000 m");
  ExpectTrue (points.back ().th7Ratio < 0.90,
              "TH7 throughput drops at 3000 m");
  ExpectTrue (points.back ().scheme1Gbps > points.back ().th7Gbps + 20.0,
              "Scheme1 goodput exceeds TH7 by a clear margin at long distance");

  // Find first distance where TH7 falls below 0.95 while Scheme1 stays high
  bool sawTh7Drop = false;
  for (const auto& p : points)
    {
      if (p.th7Ratio < 0.95 && p.scheme1Ratio >= 0.95)
        {
          sawTh7Drop = true;
          break;
        }
    }
  ExpectTrue (sawTh7Drop, "beyond a threshold distance, TH7 drops while Scheme1 holds line-rate");

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << std::fixed << std::setprecision (8);
  sum << "num_ports=" << numPorts << "\n"
      << "total_buffer_mb=" << totalBufferMb << "\n"
      << "shared_buffer_mb=" << sharedBufferMb << "\n"
      << "per_port_equal_bytes=" << perPortEqual << "\n"
      << "line_rate_gbps=" << lineRateGbps << "\n"
      << "dist_start_m=" << distStartM << "\n"
      << "dist_end_m=" << distEndM << "\n"
      << "dist_step_m=" << distStepM << "\n";
  for (const auto& p : points)
    {
      sum << "d" << static_cast<int> (p.distanceM)
          << "_th7_gbps=" << p.th7Gbps
          << " scheme1_gbps=" << p.scheme1Gbps << "\n";
    }
  sum.close ();

  CopyArtifact (svgPath, "/opt/cursor/artifacts/scheme1_vs_th7_distance.svg");
  if (std::filesystem::exists (pngPath))
    {
      CopyArtifact (pngPath, "/opt/cursor/artifacts/scheme1_vs_th7_distance.png");
    }

  std::cout << "\n  CSV → " << outDir << "/scheme1_vs_th7_distance.csv\n"
            << "  FIG → " << svgPath << "\n";
  if (std::filesystem::exists (pngPath))
    {
      std::cout << "  FIG → " << pngPath << "\n";
    }

  if (g_failures == 0)
    {
      std::cout << "All Scheme1 vs TH7 distance tests PASSED\n";
      return 0;
    }
  std::cerr << g_failures << " assertion(s) FAILED\n";
  return 1;
}
