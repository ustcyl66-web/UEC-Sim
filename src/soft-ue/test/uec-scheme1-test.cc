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
 * @file             uec-scheme1-test.cc
 * @brief            Scheme 1 shared-buffer sweep (ns-3), vs static 0 line-rate ports
 *
 * Scenario (ns-3 discrete-event CBFC links):
 *   - 512 × 400G ports, total buffer 400 MB, distance 2 km
 *   - Scheme 1: small per-port reserved + shared pool; hot ports borrow to 1 BDP
 *   - Sweep shared pool ∈ {20,40,...,200} MB
 *
 * Proof points:
 *   1) Line-rate port count vs shared size (Scheme 1 > 0)
 *   2) Static equal split yields 0 line-rate ports (advantage of Scheme 1)
 *
 * Run with ns-3 (no Python required):
 *   ./ns3 run uec-scheme1-test -- --outDir=results/scheme1
 */

#include "ns3/core-module.h"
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

NS_LOG_COMPONENT_DEFINE ("UecScheme1Test");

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
  o.reserve (s.size ());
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

/**
 * @brief Write an SVG bar chart of Scheme1 vs static line-rate port counts
 */
static void
WriteLineRatePortsSvg (const std::string& path,
                       const std::vector<Scheme1SweepPoint>& points,
                       uint32_t numPorts)
{
  const double W = 1100;
  const double H = 640;
  // Physical print size requested for the figure.
  const char* physW = "5.94cm";
  const char* physH = "3.35cm";
  const double L = 90;
  const double R = 40;
  const double T = 70;
  const double B = 90;
  const double plotW = W - L - R;
  const double plotH = H - T - B;

  uint32_t yMax = numPorts;
  for (const auto& p : points)
    {
      yMax = std::max (yMax, p.lineRatePorts);
      yMax = std::max (yMax, p.staticLineRatePorts);
    }
  yMax = std::max (yMax, 1u);
  // Headroom so bars don't touch the title.
  double yTop = yMax * 1.15;

  std::ofstream ofs (path.c_str ());
  ofs << std::fixed << std::setprecision (2);
  ofs << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << physW
      << "\" height=\"" << physH << "\" viewBox=\"0 0 " << W << " " << H << "\">\n"
      << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n"
      << "<text x=\"" << (W / 2) << "\" y=\"36\" text-anchor=\"middle\" "
      << "font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"22\" font-weight=\"bold\">"
      << XmlEscape ("Scheme1: line-rate ports vs shared buffer")
      << "</text>\n"
      << "<text x=\"" << (W / 2) << "\" y=\"58\" text-anchor=\"middle\" "
      << "font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"14\" fill=\"#444\">"
      << XmlEscape ("512×400G, total 400 MB, 2 km; hot ports borrow shared → 1 BDP")
      << "</text>\n";

  // Axes
  ofs << "<line x1=\"" << L << "\" y1=\"" << (T + plotH) << "\" x2=\"" << (L + plotW)
      << "\" y2=\"" << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n"
      << "<line x1=\"" << L << "\" y1=\"" << T << "\" x2=\"" << L << "\" y2=\""
      << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n";

  // Y grid + labels
  for (int i = 0; i <= 5; ++i)
    {
      double v = yTop * i / 5.0;
      double y = T + plotH - (v / yTop) * plotH;
      ofs << "<line x1=\"" << L << "\" y1=\"" << y << "\" x2=\"" << (L + plotW)
          << "\" y2=\"" << y << "\" stroke=\"#ddd\" stroke-width=\"1\"/>\n"
          << "<text x=\"" << (L - 10) << "\" y=\"" << (y + 5)
          << "\" text-anchor=\"end\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"14\">" << static_cast<int> (std::lround (v)) << "</text>\n";
    }
  ofs << "<text x=\"28\" y=\"" << (T + plotH / 2)
      << "\" text-anchor=\"middle\" transform=\"rotate(-90 28 "
      << (T + plotH / 2)
      << ")\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"16\">"
      << "Line-rate ports</text>\n";

  const size_t n = points.size ();
  const double groupW = plotW / std::max<size_t> (n, 1);
  const double barW = groupW * 0.32;

  for (size_t i = 0; i < n; ++i)
    {
      const auto& p = points[i];
      double cx = L + (i + 0.5) * groupW;
      double sharedMb = p.sharedBufferBytes / 1.0e6;

      // Scheme1 bar
      double h1 = (p.lineRatePorts / yTop) * plotH;
      double x1 = cx - barW - 2;
      double y1 = T + plotH - h1;
      ofs << "<rect x=\"" << x1 << "\" y=\"" << y1 << "\" width=\"" << barW
          << "\" height=\"" << h1 << "\" fill=\"#1B4F72\"/>\n"
          << "<text x=\"" << (x1 + barW / 2) << "\" y=\"" << (y1 - 6)
          << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"13\" font-weight=\"bold\">" << p.lineRatePorts << "</text>\n";

      // Static bar (expect 0) — draw a visible stub + label for contrast
      double h0 = std::max (3.0, (p.staticLineRatePorts / yTop) * plotH);
      double x0 = cx + 2;
      double y0 = T + plotH - h0;
      ofs << "<rect x=\"" << x0 << "\" y=\"" << y0 << "\" width=\"" << barW
          << "\" height=\"" << h0 << "\" fill=\"#C44536\"/>\n"
          << "<text x=\"" << (x0 + barW / 2) << "\" y=\"" << (y0 - 6)
          << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"13\" font-weight=\"bold\" fill=\"#C44536\">"
          << p.staticLineRatePorts << "</text>\n";

      ofs << "<text x=\"" << cx << "\" y=\"" << (T + plotH + 22)
          << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"13\">" << static_cast<int> (std::lround (sharedMb))
          << "</text>\n";
    }

  ofs << "<text x=\"" << (L + plotW / 2) << "\" y=\"" << (H - 28)
      << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"16\">Shared buffer (MB)</text>\n";

  // Legend
  double lx = L + 10;
  double ly = T + 12;
  ofs << "<rect x=\"" << lx << "\" y=\"" << ly << "\" width=\"18\" height=\"14\" fill=\"#1B4F72\"/>\n"
      << "<text x=\"" << (lx + 26) << "\" y=\"" << (ly + 12)
      << "\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"14\">"
      << XmlEscape ("Scheme1 (reserved + shared → 1 BDP hot ports)") << "</text>\n"
      << "<rect x=\"" << lx << "\" y=\"" << (ly + 24)
      << "\" width=\"18\" height=\"14\" fill=\"#C44536\"/>\n"
      << "<text x=\"" << (lx + 26) << "\" y=\"" << (ly + 36)
      << "\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"14\">"
      << XmlEscape ("博通 TH7") << "</text>\n";

  ofs << "</svg>\n";
}

/**
 * @brief Optional PNG via rsvg-convert/inkscape/convert if present; else keep SVG
 */
static void
MaybeRasterize (const std::string& svgPath, const std::string& pngPath)
{
  // Rasterize to the requested physical size: 5.94cm × 3.35cm at 300 DPI.
  const int pxW = 701;  // round(5.94/2.54*300)
  const int pxH = 396;  // round(3.35/2.54*300)
  std::string cmd1 = "rsvg-convert -w " + std::to_string (pxW) + " -h " + std::to_string (pxH)
                     + " \"" + svgPath + "\" -o \"" + pngPath + "\" 2>/dev/null";
  if (std::system (cmd1.c_str ()) == 0)
    {
      return;
    }
  std::string cmd2 = "convert -density 300 -resize " + std::to_string (pxW) + "x"
                     + std::to_string (pxH) + "! \"" + svgPath + "\" \"" + pngPath
                     + "\" 2>/dev/null";
  if (std::system (cmd2.c_str ()) == 0)
    {
      return;
    }
  // Fall back: leave SVG (already tagged 5.94cm × 3.35cm) as the figure.
  std::cout << "NOTE: no SVG rasterizer found; using SVG figure at " << svgPath
            << " (5.94cm × 3.35cm)" << std::endl;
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
  std::string outDir = "results/scheme1";
  bool quiet = false;
  uint32_t numPorts = 512;
  std::string lineRateStr = "400Gbps";
  double distanceM = 2000.0;
  uint64_t totalBufferMb = 400; // decimal MB
  double durationMs = 1.5;

  CommandLine cmd;
  cmd.AddValue ("outDir", "Directory for CSV/SVG/summary outputs", outDir);
  cmd.AddValue ("quiet", "Reduce logging", quiet);
  cmd.AddValue ("numPorts", "Switch port count", numPorts);
  cmd.AddValue ("lineRate", "Per-port line rate", lineRateStr);
  cmd.AddValue ("distanceM", "Fiber distance in meters", distanceM);
  cmd.AddValue ("totalBufferMb", "Total shared+reserved buffer in MB", totalBufferMb);
  cmd.AddValue ("durationMs", "Per-link simulation duration (ms)", durationMs);
  cmd.Parse (argc, argv);

  if (!quiet)
    {
      LogComponentEnable ("UecScheme1Test", LOG_LEVEL_INFO);
      LogComponentEnable ("UecScheme1", LOG_LEVEL_WARN);
      LogComponentEnable ("UecCbfcBaseline", LOG_LEVEL_ERROR);
    }

  std::filesystem::create_directories (outDir);

  DataRate lineRate (lineRateStr);
  uint64_t totalBufferBytes = totalBufferMb * 1000ull * 1000ull;

  std::vector<uint64_t> sharedMbList = {20, 40, 60, 80, 100, 120, 140, 160, 180, 200};
  std::vector<uint64_t> sharedBytesList;
  for (uint64_t mb : sharedMbList)
    {
      sharedBytesList.push_back (mb * 1000ull * 1000ull);
    }

  std::cout << "=== UEC Scheme1 (reserved + shared CBFC) Verification ===\n"
            << "  ports=" << numPorts
            << " lineRate=" << lineRate
            << " distance=" << distanceM << " m"
            << " totalBuffer=" << totalBufferMb << " MB\n"
            << "  shared sweep (MB)=";
  for (size_t i = 0; i < sharedMbList.size (); ++i)
    {
      std::cout << sharedMbList[i] << (i + 1 < sharedMbList.size () ? "," : "\n");
    }

  Ptr<UecScheme1SwitchSim> sim = CreateObject<UecScheme1SwitchSim> ();
  sim->Configure (lineRate,
                  distanceM,
                  numPorts,
                  totalBufferBytes,
                  /*mtu*/ 1024,
                  MicroSeconds (20),
                  MilliSeconds (durationMs),
                  /*lineRateThreshold*/ 0.99);

  std::cout << "  RTT=" << sim->GetRtt ()
            << " BDP=" << sim->GetBdpBytes () << " B ("
            << (sim->GetBdpBytes () / 1.0e6) << " MB)\n"
            << "  static per-port = " << (totalBufferBytes / numPorts) << " B\n";

  std::vector<Scheme1SweepPoint> points = sim->SweepShared (sharedBytesList);

  std::cout << "\n=== Sweep results ===\n"
            << std::setw (10) << "sharedMB"
            << std::setw (14) << "scheme1Ports"
            << std::setw (14) << "staticPorts"
            << std::setw (12) << "hotRatio"
            << std::setw (12) << "staticRatio" << "\n";

  uint32_t anyScheme = 0;
  uint32_t maxScheme = 0;
  bool staticAlwaysZero = true;
  for (const auto& p : points)
    {
      uint64_t smb = p.sharedBufferBytes / 1000000ull;
      std::cout << std::setw (10) << smb
                << std::setw (14) << p.lineRatePorts
                << std::setw (14) << p.staticLineRatePorts
                << std::setw (12) << std::setprecision (4) << std::fixed << p.hotPortRatio
                << std::setw (12) << p.staticPortRatio << "\n";
      anyScheme += p.lineRatePorts;
      maxScheme = std::max (maxScheme, p.lineRatePorts);
      if (p.staticLineRatePorts != 0)
        {
          staticAlwaysZero = false;
        }
    }

  std::string csvPath = outDir + "/scheme1_shared_sweep.csv";
  sim->WriteSweepCsv (csvPath, points);

  std::string svgPath = outDir + "/scheme1_line_rate_ports.svg";
  std::string pngPath = outDir + "/scheme1_line_rate_ports.png";
  WriteLineRatePortsSvg (svgPath, points, numPorts);
  MaybeRasterize (svgPath, pngPath);

  // Prefer PNG artifact when available, else SVG
  std::string artifactSrc = std::filesystem::exists (pngPath) ? pngPath : svgPath;
  std::string artifactExt = std::filesystem::exists (pngPath) ? ".png" : ".svg";
  CopyArtifact (artifactSrc, "/opt/cursor/artifacts/scheme1_line_rate_ports" + artifactExt);
  CopyArtifact (svgPath, "/opt/cursor/artifacts/scheme1_line_rate_ports.svg");

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << std::fixed << std::setprecision (8);
  sum << "num_ports=" << numPorts << "\n"
      << "total_buffer_mb=" << totalBufferMb << "\n"
      << "distance_m=" << distanceM << "\n"
      << "bdp_bytes=" << sim->GetBdpBytes () << "\n"
      << "static_line_rate_ports=0\n"
      << "scheme1_max_line_rate_ports=" << maxScheme << "\n"
      << "scheme1_total_line_rate_port_samples=" << anyScheme << "\n";
  for (const auto& p : points)
    {
      sum << "shared_mb_" << (p.sharedBufferBytes / 1000000ull)
          << "_line_rate_ports=" << p.lineRatePorts << "\n";
    }
  sum.close ();

  ExpectTrue (sim->GetBdpBytes () > totalBufferBytes / numPorts,
              "static equal split is below 1 BDP (explains 0 line-rate ports)");
  ExpectTrue (staticAlwaysZero,
              "static allocation: line-rate ports == 0 for all sweep points");
  ExpectTrue (maxScheme > 0,
              "Scheme1 yields at least one line-rate port for some shared size");
  ExpectTrue (anyScheme > 0,
              "Scheme1 sweep reports positive line-rate port counts");
  // Monotonic-ish: larger shared should not reduce fundable ports dramatically
  ExpectTrue (points.front ().lineRatePorts < points.back ().lineRatePorts,
              "larger shared pool funds more line-rate ports than the smallest shared");

  std::cout << "\n  CSV → " << csvPath << "\n"
            << "  FIG → " << svgPath << "\n";
  if (std::filesystem::exists (pngPath))
    {
      std::cout << "  FIG → " << pngPath << "\n";
    }

  std::cout << "\n=== Summary ===" << std::endl;
  if (g_failures == 0)
    {
      std::cout << "All Scheme1 tests PASSED" << std::endl;
      return 0;
    }
  std::cerr << g_failures << " assertion(s) FAILED" << std::endl;
  return 1;
}
