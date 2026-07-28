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
 * @file             uec-buffer-vs-distance.cc
 * @brief            Per-port buffer (MB) vs lossless distance (m) line chart
 *
 * Two rays from origin:
 *   - 博通 TH7:            (0,0) → (1 MB, 1000 m)
 *   - LLR与CBFC协同:       (0,0) → (1 MB, 2000 m)
 *
 * Figure size: 9.5 cm × 3 cm, no title.
 *
 *   ./ns3 run uec-buffer-vs-distance -- --outDir=results/buffer-distance
 */

#include "ns3/core-module.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecBufferVsDistance");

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

static void
WriteSvg (const std::string& path)
{
  // Physical size 9.5cm × 3cm; viewBox keeps a wide aspect for axis labels.
  const double W = 1520;
  const double H = 480;
  const char* physW = "9.5cm";
  const char* physH = "3cm";
  const double L = 90;
  const double R = 40;
  const double T = 25;
  const double B = 70;
  const double plotW = W - L - R;
  const double plotH = H - T - B;

  const double xMax = 1.0;     // MB
  const double yMax = 2000.0;  // m
  const double xStep = 0.25;
  const double yStep = 500.0;

  auto xMap = [&] (double mb) { return L + (mb / xMax) * plotW; };
  auto yMap = [&] (double m) { return T + plotH - (m / yMax) * plotH; };

  std::ofstream ofs (path.c_str ());
  ofs << std::fixed;
  ofs.precision (2);
  ofs << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << physW
      << "\" height=\"" << physH << "\" viewBox=\"0 0 " << W << " " << H << "\">\n"
      << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";

  // Axes
  ofs << "<line x1=\"" << L << "\" y1=\"" << (T + plotH) << "\" x2=\"" << (L + plotW)
      << "\" y2=\"" << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n"
      << "<line x1=\"" << L << "\" y1=\"" << T << "\" x2=\"" << L << "\" y2=\""
      << (T + plotH) << "\" stroke=\"#333\" stroke-width=\"2\"/>\n";

  // X grid/ticks: 0, 0.25, 0.5, 0.75, 1.0 MB
  ofs.precision (2);
  for (double x = 0.0; x <= xMax + 1e-9; x += xStep)
    {
      double px = xMap (x);
      ofs << "<line x1=\"" << px << "\" y1=\"" << T << "\" x2=\"" << px << "\" y2=\""
          << (T + plotH) << "\" stroke=\"#eee\" stroke-width=\"1\"/>\n"
          << "<line x1=\"" << px << "\" y1=\"" << (T + plotH) << "\" x2=\"" << px
          << "\" y2=\"" << (T + plotH + 6) << "\" stroke=\"#333\" stroke-width=\"1.5\"/>\n"
          << "<text x=\"" << px << "\" y=\"" << (T + plotH + 24)
          << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"16\">" << x << "</text>\n";
    }
  ofs << "<text x=\"" << (L + plotW / 2) << "\" y=\"" << (H - 16)
      << "\" text-anchor=\"middle\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"17\">" << XmlEscape ("每端口LLR+CBFC缓存 (MB)") << "</text>\n";

  // Y grid/ticks: 0, 500, 1000, 1500, 2000 m
  for (double y = 0.0; y <= yMax + 1e-9; y += yStep)
    {
      double py = yMap (y);
      ofs << "<line x1=\"" << L << "\" y1=\"" << py << "\" x2=\"" << (L + plotW)
          << "\" y2=\"" << py << "\" stroke=\"#eee\" stroke-width=\"1\"/>\n"
          << "<text x=\"" << (L - 8) << "\" y=\"" << (py + 5)
          << "\" text-anchor=\"end\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
          << "font-size=\"15\">" << static_cast<int> (y) << "</text>\n";
    }
  ofs << "<text x=\"26\" y=\"" << (T + plotH / 2)
      << "\" text-anchor=\"middle\" transform=\"rotate(-90 26 " << (T + plotH / 2)
      << ")\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" "
      << "font-size=\"17\">" << XmlEscape ("无损距离 (m)") << "</text>\n";

  // Blue: LLR与CBFC协同 (0,0) → (1, 2000)
  ofs << "<line x1=\"" << xMap (0) << "\" y1=\"" << yMap (0)
      << "\" x2=\"" << xMap (1.0) << "\" y2=\"" << yMap (2000.0)
      << "\" stroke=\"#1B4F72\" stroke-width=\"3.5\"/>\n"
      << "<circle cx=\"" << xMap (0) << "\" cy=\"" << yMap (0)
      << "\" r=\"4\" fill=\"#1B4F72\"/>\n"
      << "<circle cx=\"" << xMap (1.0) << "\" cy=\"" << yMap (2000.0)
      << "\" r=\"4\" fill=\"#1B4F72\"/>\n";

  // Red: 博通 TH7 (0,0) → (1, 1000)
  ofs << "<line x1=\"" << xMap (0) << "\" y1=\"" << yMap (0)
      << "\" x2=\"" << xMap (1.0) << "\" y2=\"" << yMap (1000.0)
      << "\" stroke=\"#C44536\" stroke-width=\"3.5\"/>\n"
      << "<circle cx=\"" << xMap (0) << "\" cy=\"" << yMap (0)
      << "\" r=\"4\" fill=\"#C44536\"/>\n"
      << "<circle cx=\"" << xMap (1.0) << "\" cy=\"" << yMap (1000.0)
      << "\" r=\"4\" fill=\"#C44536\"/>\n";

  // Legend (no figure title)
  double lx = L + 18;
  double ly = T + 18;
  ofs << "<rect x=\"" << lx << "\" y=\"" << ly << "\" width=\"22\" height=\"4\" fill=\"#1B4F72\"/>\n"
      << "<text x=\"" << (lx + 30) << "\" y=\"" << (ly + 6)
      << "\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"15\">"
      << XmlEscape ("LLR与CBFC协同") << "</text>\n"
      << "<rect x=\"" << lx << "\" y=\"" << (ly + 24) << "\" width=\"22\" height=\"4\" fill=\"#C44536\"/>\n"
      << "<text x=\"" << (lx + 30) << "\" y=\"" << (ly + 30)
      << "\" font-family=\"WenQuanYi Micro Hei, Droid Sans Fallback, DejaVu Sans, Arial, sans-serif\" font-size=\"15\">"
      << XmlEscape ("博通 TH7") << "</text>\n";

  ofs << "</svg>\n";
}

static void
MaybeRasterize (const std::string& svgPath, const std::string& pngPath)
{
  const int pxW = 1122; // round(9.5/2.54*300)
  const int pxH = 354;  // round(3/2.54*300)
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
  std::string outDir = "results/buffer-distance";
  CommandLine cmd;
  cmd.AddValue ("outDir", "Output directory", outDir);
  cmd.Parse (argc, argv);

  std::filesystem::create_directories (outDir);
  std::string svgPath = outDir + "/buffer_vs_lossless_distance.svg";
  std::string pngPath = outDir + "/buffer_vs_lossless_distance.png";
  WriteSvg (svgPath);
  MaybeRasterize (svgPath, pngPath);

  CopyArtifact (svgPath, "/opt/cursor/artifacts/buffer_vs_lossless_distance.svg");
  if (std::filesystem::exists (pngPath))
    {
      CopyArtifact (pngPath, "/opt/cursor/artifacts/buffer_vs_lossless_distance.png");
    }

  std::cout << "Wrote " << svgPath << " (9.5cm × 3cm, no title)\n";
  if (std::filesystem::exists (pngPath))
    {
      std::cout << "Wrote " << pngPath << "\n";
    }
  return 0;
}
