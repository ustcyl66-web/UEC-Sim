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
 * @file             uec-scheme2-ports-compare.cc
 * @brief            ns-3: Scheme2 vs 博通 TH7 line-rate port count bar chart
 *
 * Scenario: 512×400G, total buffer 480 MB, distance 2 km (BDP≈1 MB).
 * Equal split → 0.9375 MB/port.
 *   - 博通 TH7 (classic CBFC ≈1 BDP): 0.9375 < 1 → 0 line-rate ports
 *   - Scheme2 (RX 0.8 BDP + LLR speculative 0.2): 0.9375 ≥ 0.8 → 512 ports
 *
 *   ./ns3 run uec-scheme2-ports-compare -- --outDir=results/scheme2-ports
 */

#include "ns3/core-module.h"
#include "ns3/uec-cbfc-baseline.h"
#include "ns3/uec-scheme2.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecScheme2PortsCompare");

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

/**
 * @brief Two-bar chart: Scheme2 (512) vs 博通 TH7 (0), physical size 3.41×3.73 cm
 */
static void
WritePortsBarSvg (const std::string& path,
                  uint32_t scheme2Ports,
                  uint32_t th7Ports,
                  uint32_t numPorts)
{
  const double W = 900;
  const double H = 980; // taller aspect to match 3.41×3.73 cm
  const char* physW = "3.41cm";
  const char* physH = "3.73cm";
  const double L = 90;
  const double R = 40;
  const double T = 60;
  const double B = 80;
  const double plotW = W - L - R;
  const double plotH = H - T - B;
  double yTop = std::max ({scheme2Ports, th7Ports, numPorts, 1u}) * 1.18;

  std::ofstream ofs (path.c_str ());
  ofs << std::fixed << std::setprecision (2);
  ofs << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << physW
      << "\" height=\"" << physH << "\" viewBox=\"0 0 " << W << " " << H << "\">\n"
      << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n"
      << "<text x=\"" << (W / 2) << "\" y=\"34\" text-anchor=\"middle\" "
      << "font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"26\" font-weight=\"bold\">"
      << XmlEscape ("线速端口数对比") << "</text>\n";

  // Axes
  ofs << "<line x1=\"" << L << "\" y1=\"" << (T + plotH) << "\" x2=\"" << (L + plotW)
      << "\" y2=\"" << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n"
      << "<line x1=\"" << L << "\" y1=\"" << T << "\" x2=\"" << L << "\" y2=\""
      << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n";

  for (int i = 0; i <= 4; ++i)
    {
      double v = yTop * i / 4.0;
      double y = T + plotH - (v / yTop) * plotH;
      ofs << "<line x1=\"" << L << "\" y1=\"" << y << "\" x2=\"" << (L + plotW)
          << "\" y2=\"" << y << "\" stroke=\"#ddd\" stroke-width=\"1\"/>\n"
          << "<text x=\"" << (L - 10) << "\" y=\"" << (y + 5)
          << "\" text-anchor=\"end\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"16\">" << static_cast<int> (std::lround (v)) << "</text>\n";
    }
  ofs << "<text x=\"26\" y=\"" << (T + plotH / 2)
      << "\" text-anchor=\"middle\" transform=\"rotate(-90 26 " << (T + plotH / 2)
      << ")\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"18\">线速端口数</text>\n";

  auto drawBar = [&] (double cx, uint32_t ports, const std::string& label, const std::string& color)
  {
    double barW = plotW * 0.22;
    double h = std::max (4.0, (ports / yTop) * plotH);
    double x = cx - barW / 2;
    double y = T + plotH - h;
    ofs << "<rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << barW
        << "\" height=\"" << h << "\" fill=\"" << color << "\"/>\n"
        << "<text x=\"" << cx << "\" y=\"" << (y - 10)
        << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
        << "font-size=\"22\" font-weight=\"bold\" fill=\"" << color << "\">"
        << ports << "</text>\n"
        << "<text x=\"" << cx << "\" y=\"" << (T + plotH + 28)
        << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
        << "font-size=\"18\">" << XmlEscape (label) << "</text>\n";
  };

  drawBar (L + plotW * 0.35, scheme2Ports, "方案二", "#1B4F72");
  drawBar (L + plotW * 0.70, th7Ports, "博通 TH7", "#C44536");

  ofs << "</svg>\n";
}

static void
MaybeRasterize (const std::string& svgPath, const std::string& pngPath)
{
  // Rasterize to the requested physical size: 3.41cm × 3.73cm at 300 DPI.
  const int pxW = 403; // round(3.41/2.54*300)
  const int pxH = 440; // round(3.73/2.54*300)
  std::string cmd1 = "rsvg-convert -w " + std::to_string (pxW) + " -h " + std::to_string (pxH)
                     + " \"" + svgPath + "\" -o \"" + pngPath + "\" 2>/dev/null";
  if (std::system (cmd1.c_str ()) == 0)
    {
      return;
    }
  std::string cmd2 = "convert -density 300 -resize " + std::to_string (pxW) + "x"
                     + std::to_string (pxH) + "! \"" + svgPath + "\" \"" + pngPath
                     + "\" 2>/dev/null";
  std::system (cmd2.c_str ());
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
  std::string outDir = "results/scheme2-ports";
  uint32_t numPorts = 512;
  std::string lineRateStr = "400Gbps";
  double distanceM = 2000.0;
  uint64_t totalBufferMb = 480; // decimal MB — equal split > 0.8 BDP, < 1 BDP
  double durationMs = 1.5;
  double lineRateThreshold = 0.99;

  CommandLine cmd;
  cmd.AddValue ("outDir", "Output directory", outDir);
  cmd.AddValue ("numPorts", "Switch port count", numPorts);
  cmd.AddValue ("lineRate", "Per-port line rate", lineRateStr);
  cmd.AddValue ("distanceM", "Fiber distance (m)", distanceM);
  cmd.AddValue ("totalBufferMb", "Total buffer (MB, decimal)", totalBufferMb);
  cmd.AddValue ("durationMs", "Per-link sim duration (ms)", durationMs);
  cmd.Parse (argc, argv);

  std::filesystem::create_directories (outDir);
  LogComponentEnable ("UecScheme2PortsCompare", LOG_LEVEL_INFO);

  DataRate lineRate (lineRateStr);
  uint64_t totalBufferBytes = totalBufferMb * 1000ull * 1000ull;
  uint64_t perPortBuffer = totalBufferBytes / numPorts;

  double oneWay = distanceM / 2.0e8;
  Time rtt = Seconds (2.0 * oneWay);
  uint64_t bdpBytes = static_cast<uint64_t> (
      std::llround (rtt.GetSeconds () * lineRate.GetBitRate () / 8.0));
  uint64_t scheme2Need = static_cast<uint64_t> (std::llround (bdpBytes * 0.8)); // RX real buffer

  std::cout << "=== Scheme2 vs 博通 TH7 line-rate ports ===\n"
            << "  ports=" << numPorts << " C=" << lineRate
            << " dist=" << distanceM << "m totalBuf=" << totalBufferMb << " MB\n"
            << "  RTT=" << rtt << " BDP=" << bdpBytes << " B\n"
            << "  equal-split/port=" << perPortBuffer << " B\n"
            << "  Scheme2 RX need (0.8 BDP)=" << scheme2Need << " B\n"
            << "  TH7 need (1 BDP)=" << bdpBytes << " B\n";

  // --- Verify TH7 / classic CBFC with equal-split buffer ---
  Ptr<UecCbfcBaselineLinkSim> th7 = CreateObject<UecCbfcBaselineLinkSim> ();
  th7->Configure (lineRate, rtt, perPortBuffer, 1024,
                  MicroSeconds (20), MilliSeconds (durationMs));
  th7->Run ();
  double th7Ratio = th7->GetFinalLineRateRatio ();
  uint32_t th7Ports = (th7Ratio >= lineRateThreshold
                       && perPortBuffer >= bdpBytes)
                          ? numPorts
                          : 0;

  // --- Verify Scheme2 achieves line-rate with 0.8+0.2 speculative ---
  Ptr<UecScheme2LinkSim> s2 = CreateObject<UecScheme2LinkSim> ();
  s2->Configure (lineRate, rtt, lineRate, 1024,
                 /*real*/ 0.8, /*spec*/ 0.2, /*replay*/ 1.2,
                 MicroSeconds (20), MilliSeconds (durationMs));
  s2->Run ();
  double s2Ratio = s2->GetFinalLineRateRatio ();
  uint32_t scheme2Ports = (s2Ratio >= lineRateThreshold
                           && perPortBuffer >= scheme2Need)
                              ? numPorts
                              : 0;

  std::cout << std::fixed << std::setprecision (4)
            << "\n  TH7 ratio=" << th7Ratio << " → line-rate ports=" << th7Ports << "\n"
            << "  Scheme2 ratio=" << s2Ratio << " → line-rate ports=" << scheme2Ports << "\n";

  ExpectTrue (perPortBuffer < bdpBytes,
              "equal-split buffer < 1 BDP (TH7 cannot fund line-rate)");
  ExpectTrue (perPortBuffer >= scheme2Need,
              "equal-split buffer ≥ 0.8 BDP (Scheme2 can fund line-rate)");
  ExpectTrue (th7Ports == 0, "博通 TH7 line-rate ports == 0");
  ExpectTrue (scheme2Ports == numPorts, "方案二 line-rate ports == 512");
  ExpectTrue (s2Ratio >= lineRateThreshold, "Scheme2 representative link is line-rate");
  ExpectTrue (th7Ratio < lineRateThreshold, "TH7 representative link is below line-rate");

  std::string svgPath = outDir + "/scheme2_vs_th7_line_rate_ports.svg";
  std::string pngPath = outDir + "/scheme2_vs_th7_line_rate_ports.png";
  WritePortsBarSvg (svgPath, scheme2Ports, th7Ports, numPorts);
  MaybeRasterize (svgPath, pngPath);

  std::ofstream sum ((outDir + "/summary.txt").c_str ());
  sum << std::fixed << std::setprecision (8);
  sum << "num_ports=" << numPorts << "\n"
      << "total_buffer_mb=" << totalBufferMb << "\n"
      << "per_port_buffer_bytes=" << perPortBuffer << "\n"
      << "bdp_bytes=" << bdpBytes << "\n"
      << "scheme2_need_bytes=" << scheme2Need << "\n"
      << "scheme2_ratio=" << s2Ratio << "\n"
      << "th7_ratio=" << th7Ratio << "\n"
      << "scheme2_line_rate_ports=" << scheme2Ports << "\n"
      << "th7_line_rate_ports=" << th7Ports << "\n";
  sum.close ();

  CopyArtifact (svgPath, "/opt/cursor/artifacts/scheme2_vs_th7_line_rate_ports.svg");
  if (std::filesystem::exists (pngPath))
    {
      CopyArtifact (pngPath, "/opt/cursor/artifacts/scheme2_vs_th7_line_rate_ports.png");
    }

  std::cout << "\n  FIG → " << svgPath << "\n";
  if (std::filesystem::exists (pngPath))
    {
      std::cout << "  FIG → " << pngPath << "\n";
    }

  if (g_failures == 0)
    {
      std::cout << "All Scheme2 vs TH7 port-count checks PASSED\n";
      return 0;
    }
  std::cerr << g_failures << " assertion(s) FAILED\n";
  return 1;
}
