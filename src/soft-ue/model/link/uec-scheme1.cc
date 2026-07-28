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

#include "uec-scheme1.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include <algorithm>
#include <cmath>
#include <fstream>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("UecScheme1");
NS_OBJECT_ENSURE_REGISTERED (UecScheme1Allocator);
NS_OBJECT_ENSURE_REGISTERED (UecScheme1SwitchSim);

TypeId
UecScheme1Allocator::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecScheme1Allocator")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecScheme1Allocator> ()
  ;
  return tid;
}

UecScheme1Allocator::UecScheme1Allocator ()
{
}

UecScheme1Allocator::~UecScheme1Allocator ()
{
}

Scheme1Allocation
UecScheme1Allocator::Allocate (uint64_t totalBufferBytes,
                               uint64_t sharedBufferBytes,
                               uint32_t numPorts,
                               uint64_t bdpBytes,
                               uint32_t hotDemandPorts) const
{
  Scheme1Allocation a;
  a.numPorts = std::max (1u, numPorts);
  a.totalBufferBytes = totalBufferBytes;
  a.bdpBytes = std::max<uint64_t> (1, bdpBytes);

  if (sharedBufferBytes > totalBufferBytes)
    {
      sharedBufferBytes = totalBufferBytes;
    }
  a.sharedBufferBytes = sharedBufferBytes;
  a.reservedTotalBytes = totalBufferBytes - sharedBufferBytes;
  a.reservedPerPortBytes = a.reservedTotalBytes / a.numPorts;

  // Grant needed from shared to bring a reserved port up to 1 BDP.
  if (a.reservedPerPortBytes >= a.bdpBytes)
    {
      // Reserved alone already covers BDP — every port can be line-rate.
      a.grantPerHotPortBytes = 0;
      a.hotPortBufferBytes = a.reservedPerPortBytes;
      a.hotLineRatePorts = a.numPorts;
      a.coldPorts = 0;
      return a;
    }

  a.grantPerHotPortBytes = a.bdpBytes - a.reservedPerPortBytes;
  uint32_t fundable = 0;
  if (a.grantPerHotPortBytes > 0)
    {
      fundable = static_cast<uint32_t> (a.sharedBufferBytes / a.grantPerHotPortBytes);
    }
  // Also cannot exceed total-buffer / BDP (hard resource ceiling).
  uint32_t byTotal = static_cast<uint32_t> (a.totalBufferBytes / a.bdpBytes);
  fundable = std::min (fundable, byTotal);
  fundable = std::min (fundable, a.numPorts);

  uint32_t demand = std::min (hotDemandPorts, a.numPorts);
  a.hotLineRatePorts = std::min (fundable, demand);
  a.hotPortBufferBytes = a.reservedPerPortBytes + a.grantPerHotPortBytes; // == BDP
  a.coldPorts = a.numPorts - a.hotLineRatePorts;

  NS_LOG_INFO ("[Scheme1] shared=" << a.sharedBufferBytes
               << " reserved/port=" << a.reservedPerPortBytes
               << " grant=" << a.grantPerHotPortBytes
               << " hotLineRate=" << a.hotLineRatePorts
               << "/" << a.numPorts);
  return a;
}

// ---------------------------------------------------------------------------
// Switch sim
// ---------------------------------------------------------------------------

TypeId
UecScheme1SwitchSim::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecScheme1SwitchSim")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecScheme1SwitchSim> ()
  ;
  return tid;
}

UecScheme1SwitchSim::UecScheme1SwitchSim ()
  : m_lineRate (DataRate ("400Gbps")),
    m_distanceMeters (2000.0),
    m_numPorts (512),
    m_totalBufferBytes (400ull * 1000ull * 1000ull),
    m_bdpBytes (0),
    m_rtt (MicroSeconds (20)),
    m_mtu (1024),
    m_samplePeriod (MicroSeconds (20)),
    m_simDuration (MilliSeconds (2)),
    m_lineRateThreshold (0.99),
    m_fiberMps (2.0e8)
{
  m_allocator = CreateObject<UecScheme1Allocator> ();
}

UecScheme1SwitchSim::~UecScheme1SwitchSim ()
{
}

void
UecScheme1SwitchSim::DoDispose (void)
{
  m_allocator = nullptr;
  Object::DoDispose ();
}

void
UecScheme1SwitchSim::Configure (DataRate lineRatePerPort,
                                double distanceMeters,
                                uint32_t numPorts,
                                uint64_t totalBufferBytes,
                                uint32_t mtu,
                                Time samplePeriod,
                                Time simDuration,
                                double lineRateThreshold,
                                double fiberMetersPerSecond)
{
  m_lineRate = lineRatePerPort;
  m_distanceMeters = distanceMeters;
  m_numPorts = std::max (1u, numPorts);
  m_totalBufferBytes = totalBufferBytes;
  m_mtu = mtu;
  m_samplePeriod = samplePeriod;
  m_simDuration = simDuration;
  m_lineRateThreshold = lineRateThreshold;
  m_fiberMps = (fiberMetersPerSecond > 0.0) ? fiberMetersPerSecond : 2.0e8;

  double oneWaySec = m_distanceMeters / m_fiberMps;
  m_rtt = Seconds (2.0 * oneWaySec);
  double bdp = (m_rtt.GetSeconds () * m_lineRate.GetBitRate ()) / 8.0;
  m_bdpBytes = static_cast<uint64_t> (std::llround (bdp));

  NS_LOG_INFO ("[Scheme1Switch] ports=" << m_numPorts
               << " C=" << m_lineRate
               << " dist=" << m_distanceMeters << "m"
               << " RTT=" << m_rtt
               << " BDP=" << m_bdpBytes << "B"
               << " totalBuf=" << m_totalBufferBytes << "B");
}

uint64_t UecScheme1SwitchSim::GetBdpBytes (void) const { return m_bdpBytes; }
Time UecScheme1SwitchSim::GetRtt (void) const { return m_rtt; }
uint64_t UecScheme1SwitchSim::GetTotalBufferBytes (void) const { return m_totalBufferBytes; }
uint32_t UecScheme1SwitchSim::GetNumPorts (void) const { return m_numPorts; }

double
UecScheme1SwitchSim::RunPortRatio (uint64_t bufferBytes)
{
  // Each call needs a clean simulator context.
  Ptr<UecCbfcBaselineLinkSim> link = CreateObject<UecCbfcBaselineLinkSim> ();
  link->Configure (m_lineRate,
                   m_rtt,
                   bufferBytes,
                   m_mtu,
                   m_samplePeriod,
                   m_simDuration);
  link->Run ();
  return link->GetFinalLineRateRatio ();
}

Scheme1SweepPoint
UecScheme1SwitchSim::EvaluateShared (uint64_t sharedBufferBytes)
{
  // Full upstream demand: as many hot ports as resources allow.
  Scheme1Allocation alloc = m_allocator->Allocate (m_totalBufferBytes,
                                                   sharedBufferBytes,
                                                   m_numPorts,
                                                   m_bdpBytes,
                                                   m_numPorts);

  uint64_t staticPerPort = m_totalBufferBytes / m_numPorts;

  double hotRatio = 0.0;
  double hotGoodput = 0.0;
  if (alloc.hotLineRatePorts > 0)
    {
      hotRatio = RunPortRatio (alloc.hotPortBufferBytes);
      hotGoodput = hotRatio * m_lineRate.GetBitRate ();
    }

  double coldRatio = 0.0;
  double coldGoodput = 0.0;
  if (alloc.coldPorts > 0 && alloc.reservedPerPortBytes > 0)
    {
      coldRatio = RunPortRatio (alloc.reservedPerPortBytes);
      coldGoodput = coldRatio * m_lineRate.GetBitRate ();
    }

  double staticRatio = RunPortRatio (staticPerPort);

  // Count line-rate ports from measured ratio (not only allocator intent).
  uint32_t measuredHot = 0;
  if (hotRatio >= m_lineRateThreshold)
    {
      measuredHot = alloc.hotLineRatePorts;
    }
  // If reserved alone somehow hits line-rate, cold ports would count too.
  if (coldRatio >= m_lineRateThreshold)
    {
      measuredHot = m_numPorts;
    }

  uint32_t staticLineRate = (staticRatio >= m_lineRateThreshold) ? m_numPorts : 0;

  Scheme1SweepPoint p;
  p.sharedBufferBytes = sharedBufferBytes;
  p.reservedPerPortBytes = alloc.reservedPerPortBytes;
  p.bdpBytes = m_bdpBytes;
  p.lineRatePorts = measuredHot;
  p.staticLineRatePorts = staticLineRate;
  p.hotPortRatio = hotRatio;
  p.coldPortRatio = coldRatio;
  p.staticPortRatio = staticRatio;
  p.hotGoodputBps = hotGoodput;
  p.coldGoodputBps = coldGoodput;
  return p;
}

std::vector<Scheme1SweepPoint>
UecScheme1SwitchSim::SweepShared (const std::vector<uint64_t>& sharedBytesList)
{
  // Static equal-split baseline is independent of the shared-pool size.
  uint64_t staticPerPort = m_totalBufferBytes / m_numPorts;
  double staticRatio = RunPortRatio (staticPerPort);
  uint32_t staticLineRate = (staticRatio >= m_lineRateThreshold) ? m_numPorts : 0;

  std::vector<Scheme1SweepPoint> out;
  out.reserve (sharedBytesList.size ());
  for (uint64_t shared : sharedBytesList)
    {
      Scheme1SweepPoint p = EvaluateShared (shared);
      // Overwrite with the once-measured static baseline for consistency.
      p.staticPortRatio = staticRatio;
      p.staticLineRatePorts = staticLineRate;
      out.push_back (p);
    }
  return out;
}

void
UecScheme1SwitchSim::WriteSweepCsv (const std::string& path,
                                    const std::vector<Scheme1SweepPoint>& points) const
{
  std::ofstream ofs (path.c_str ());
  ofs << "shared_buffer_bytes,shared_buffer_mb,reserved_per_port_bytes,bdp_bytes,"
         "line_rate_ports,static_line_rate_ports,hot_port_ratio,cold_port_ratio,"
         "static_port_ratio,hot_goodput_bps,cold_goodput_bps\n";
  for (const auto& p : points)
    {
      ofs << p.sharedBufferBytes << ","
          << (p.sharedBufferBytes / 1.0e6) << ","
          << p.reservedPerPortBytes << ","
          << p.bdpBytes << ","
          << p.lineRatePorts << ","
          << p.staticLineRatePorts << ","
          << p.hotPortRatio << ","
          << p.coldPortRatio << ","
          << p.staticPortRatio << ","
          << p.hotGoodputBps << ","
          << p.coldGoodputBps << "\n";
    }
}

} // namespace ns3
