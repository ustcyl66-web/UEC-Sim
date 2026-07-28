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

#include "uec-cbfc-baseline.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include <algorithm>
#include <cmath>
#include <fstream>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("UecCbfcBaseline");
NS_OBJECT_ENSURE_REGISTERED (UecCbfcBaselineEndpoint);
NS_OBJECT_ENSURE_REGISTERED (UecCbfcBaselineLinkSim);
NS_OBJECT_ENSURE_REGISTERED (UecCbfcBaselineSwitchSim);

// ---------------------------------------------------------------------------
// Endpoint
// ---------------------------------------------------------------------------

TypeId
UecCbfcBaselineEndpoint::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecCbfcBaselineEndpoint")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecCbfcBaselineEndpoint> ()
  ;
  return tid;
}

UecCbfcBaselineEndpoint::UecCbfcBaselineEndpoint ()
  : m_bufferBytes (0),
    m_bytesPerCredit (64),
    m_creditBudget (0),
    m_availableCredits (0),
    m_rxOccupancyBytes (0)
{
}

UecCbfcBaselineEndpoint::~UecCbfcBaselineEndpoint ()
{
}

void
UecCbfcBaselineEndpoint::DoDispose (void)
{
  m_rxChunks.clear ();
  Object::DoDispose ();
}

void
UecCbfcBaselineEndpoint::Configure (uint64_t bufferBytes, uint32_t bytesPerCredit)
{
  m_bufferBytes = bufferBytes;
  m_bytesPerCredit = std::max (1u, bytesPerCredit);

  // Packet-align credit budget so CBFC can keep floor(buffer/MTU) packets in flight.
  const uint32_t mtuLike = 1024;
  uint64_t packets = bufferBytes / mtuLike;
  if (packets == 0 && bufferBytes > 0)
    {
      packets = 1;
    }
  m_creditBudget = static_cast<uint32_t> (packets * CreditsForBytes (mtuLike));
  if (m_creditBudget == 0)
    {
      m_creditBudget = 1;
    }
  Reset ();

  NS_LOG_INFO ("[CbfcBaseline] buffer=" << bufferBytes
               << "B credits=" << m_creditBudget
               << " packets=" << packets);
}

void
UecCbfcBaselineEndpoint::Reset (void)
{
  m_availableCredits = m_creditBudget;
  m_rxOccupancyBytes = 0;
  m_rxChunks.clear ();
  m_stats = CbfcBaselinePortStats ();
}

uint32_t
UecCbfcBaselineEndpoint::CreditsForBytes (uint32_t bytes) const
{
  if (bytes == 0)
    {
      return 1;
    }
  return (bytes + m_bytesPerCredit - 1) / m_bytesPerCredit;
}

uint64_t UecCbfcBaselineEndpoint::GetBufferBytes (void) const { return m_bufferBytes; }
uint32_t UecCbfcBaselineEndpoint::GetCreditBudget (void) const { return m_creditBudget; }
uint32_t UecCbfcBaselineEndpoint::GetAvailableCredits (void) const { return m_availableCredits; }
uint32_t UecCbfcBaselineEndpoint::GetRxOccupancy (void) const { return m_rxOccupancyBytes; }
CbfcBaselinePortStats UecCbfcBaselineEndpoint::GetStats (void) const { return m_stats; }

bool
UecCbfcBaselineEndpoint::TrySendData (uint32_t payloadSize, CbfcBaselineFrame& out)
{
  uint32_t need = CreditsForBytes (payloadSize);
  if (m_availableCredits < need)
    {
      m_stats.windowBlocks++;
      return false;
    }
  m_availableCredits -= need;
  m_stats.creditSends++;
  out.kind = CbfcBaselineFrameKind::DATA;
  out.size = payloadSize;
  return true;
}

void
UecCbfcBaselineEndpoint::NoteWireSend (const CbfcBaselineFrame& frame)
{
  if (frame.kind == CbfcBaselineFrameKind::DATA)
    {
      m_stats.bytesSent += frame.size;
    }
}

bool
UecCbfcBaselineEndpoint::ReceiveData (const CbfcBaselineFrame& data)
{
  if (data.kind != CbfcBaselineFrameKind::DATA)
    {
      return false;
    }
  if (static_cast<uint64_t> (m_rxOccupancyBytes) + data.size > m_bufferBytes)
    {
      m_stats.bytesDropped += data.size;
      return false;
    }
  m_rxChunks.push_back (data.size);
  m_rxOccupancyBytes += data.size;
  m_stats.bytesDelivered += data.size;
  return true;
}

uint32_t
UecCbfcBaselineEndpoint::Drain (uint32_t maxBytes, std::vector<CbfcBaselineFrame>& creditOut)
{
  uint32_t drained = 0;
  while (!m_rxChunks.empty ())
    {
      uint32_t chunk = m_rxChunks.front ();
      if (drained + chunk > maxBytes)
        {
          break;
        }
      m_rxChunks.pop_front ();
      m_rxOccupancyBytes -= chunk;
      drained += chunk;

      CbfcBaselineFrame cr;
      cr.kind = CbfcBaselineFrameKind::CREDIT;
      cr.size = CreditsForBytes (chunk);
      creditOut.push_back (cr);
      m_stats.creditReturns++;
    }
  return drained;
}

void
UecCbfcBaselineEndpoint::ReceiveControl (const CbfcBaselineFrame& ctrl)
{
  if (ctrl.kind != CbfcBaselineFrameKind::CREDIT)
    {
      return;
    }
  m_availableCredits += ctrl.size;
  if (m_availableCredits > m_creditBudget)
    {
      m_availableCredits = m_creditBudget;
    }
}

// ---------------------------------------------------------------------------
// Link simulator
// ---------------------------------------------------------------------------

TypeId
UecCbfcBaselineLinkSim::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecCbfcBaselineLinkSim")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecCbfcBaselineLinkSim> ()
  ;
  return tid;
}

UecCbfcBaselineLinkSim::UecCbfcBaselineLinkSim ()
  : m_lineRate (DataRate ("400Gbps")),
    m_drainRate (DataRate ("400Gbps")),
    m_rtt (MicroSeconds (20)),
    m_oneWay (MicroSeconds (10)),
    m_mtu (1024),
    m_bdpBytes (0),
    m_bufferBytes (0),
    m_samplePeriod (MicroSeconds (50)),
    m_simDuration (MilliSeconds (2)),
    m_offerInterval (NanoSeconds (0)),
    m_nextTxTime (Seconds (0)),
    m_deliveredAtStart (0),
    m_drainBudgetBytes (0.0)
{
}

UecCbfcBaselineLinkSim::~UecCbfcBaselineLinkSim ()
{
}

void
UecCbfcBaselineLinkSim::DoDispose (void)
{
  m_tx = nullptr;
  m_rx = nullptr;
  Object::DoDispose ();
}

void
UecCbfcBaselineLinkSim::Configure (DataRate lineRate,
                                   Time rtt,
                                   uint64_t bufferBytes,
                                   uint32_t mtu,
                                   Time samplePeriod,
                                   Time simDuration)
{
  m_lineRate = lineRate;
  m_drainRate = lineRate; // egress can drain at line-rate; CBFC window is the limit
  m_rtt = rtt;
  m_oneWay = rtt / 2;
  m_bufferBytes = bufferBytes;
  m_mtu = mtu;
  m_samplePeriod = samplePeriod;
  m_simDuration = simDuration;

  double bdp = (rtt.GetSeconds () * lineRate.GetBitRate ()) / 8.0;
  m_bdpBytes = static_cast<uint64_t> (std::llround (bdp));

  double secondsPerPacket = (m_mtu * 8.0) / lineRate.GetBitRate ();
  m_offerInterval = Seconds (secondsPerPacket);

  m_tx = CreateObject<UecCbfcBaselineEndpoint> ();
  m_rx = CreateObject<UecCbfcBaselineEndpoint> ();
  m_tx->Configure (bufferBytes, 64);
  m_rx->Configure (bufferBytes, 64);

  m_samples.clear ();
  m_drainBudgetBytes = 0.0;
  m_nextTxTime = Seconds (0);

  NS_LOG_INFO ("[CbfcBaselineLink] C=" << lineRate << " RTT=" << rtt
               << " BDP=" << m_bdpBytes << "B buffer=" << bufferBytes << "B");
}

void
UecCbfcBaselineLinkSim::Run (void)
{
  m_deliveredAtStart = m_rx->GetStats ().bytesDelivered;
  Simulator::Schedule (Seconds (0), &UecCbfcBaselineLinkSim::StartOffer, this);
  Simulator::Schedule (m_samplePeriod, &UecCbfcBaselineLinkSim::SampleTick, this);
  Simulator::Schedule (m_offerInterval, &UecCbfcBaselineLinkSim::DrainTick, this);
  Simulator::Stop (m_simDuration);
  Simulator::Run ();
  Simulator::Destroy ();
}

void
UecCbfcBaselineLinkSim::StartOffer (void)
{
  OfferTick ();
}

void
UecCbfcBaselineLinkSim::TryOfferOnce (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }
  if (Simulator::Now () < m_nextTxTime)
    {
      return;
    }
  CbfcBaselineFrame fr;
  if (m_tx->TrySendData (m_mtu, fr))
    {
      ScheduleWire (fr);
      m_nextTxTime = Simulator::Now () + m_offerInterval;
    }
}

void
UecCbfcBaselineLinkSim::OfferTick (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }
  TryOfferOnce ();
  Simulator::Schedule (m_offerInterval, &UecCbfcBaselineLinkSim::OfferTick, this);
}

void
UecCbfcBaselineLinkSim::ScheduleWire (const CbfcBaselineFrame& frame)
{
  m_tx->NoteWireSend (frame);
  Simulator::Schedule (m_oneWay, &UecCbfcBaselineLinkSim::OnWireArrive, this, frame);
}

void
UecCbfcBaselineLinkSim::ScheduleCtrl (const CbfcBaselineFrame& frame)
{
  Simulator::Schedule (m_oneWay, &UecCbfcBaselineLinkSim::OnCtrlArrive, this, frame);
}

void
UecCbfcBaselineLinkSim::OnWireArrive (CbfcBaselineFrame frame)
{
  m_rx->ReceiveData (frame);
}

void
UecCbfcBaselineLinkSim::OnCtrlArrive (CbfcBaselineFrame frame)
{
  m_tx->ReceiveControl (frame);
  TryOfferOnce ();
}

void
UecCbfcBaselineLinkSim::DrainTick (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }

  double seconds = m_offerInterval.GetSeconds ();
  m_drainBudgetBytes += (m_drainRate.GetBitRate () * seconds) / 8.0;
  uint32_t maxBytes = static_cast<uint32_t> (std::min (m_drainBudgetBytes, 1.0e12));
  if (maxBytes > 0)
    {
      std::vector<CbfcBaselineFrame> credits;
      uint32_t drained = m_rx->Drain (maxBytes, credits);
      m_drainBudgetBytes -= static_cast<double> (drained);
      if (m_drainBudgetBytes < 0)
        {
          m_drainBudgetBytes = 0;
        }
      for (const auto& c : credits)
        {
          ScheduleCtrl (c);
        }
    }

  Simulator::Schedule (m_offerInterval, &UecCbfcBaselineLinkSim::DrainTick, this);
}

void
UecCbfcBaselineLinkSim::SampleTick (void)
{
  Time now = Simulator::Now ();
  if (now > m_simDuration)
    {
      return;
    }

  CbfcBaselinePortStats rx = m_rx->GetStats ();
  double elapsed = std::max (now.GetSeconds (), 1e-12);
  double deliveredBits = (rx.bytesDelivered - m_deliveredAtStart) * 8.0;
  double goodput = deliveredBits / elapsed;

  CbfcBaselineSample s;
  s.timeSec = elapsed;
  s.goodputBps = goodput;
  s.lineRateRatio = goodput / m_lineRate.GetBitRate ();
  s.rxOccupancy = m_rx->GetRxOccupancy ();
  s.availableCredits = m_tx->GetAvailableCredits ();
  m_samples.push_back (s);

  Simulator::Schedule (m_samplePeriod, &UecCbfcBaselineLinkSim::SampleTick, this);
}

CbfcBaselinePortStats UecCbfcBaselineLinkSim::GetTxStats (void) const { return m_tx->GetStats (); }
CbfcBaselinePortStats UecCbfcBaselineLinkSim::GetRxStats (void) const { return m_rx->GetStats (); }
const std::vector<CbfcBaselineSample>& UecCbfcBaselineLinkSim::GetSamples (void) const { return m_samples; }
double UecCbfcBaselineLinkSim::GetLineRateBps (void) const { return m_lineRate.GetBitRate (); }
uint64_t UecCbfcBaselineLinkSim::GetBdpBytes (void) const { return m_bdpBytes; }
uint64_t UecCbfcBaselineLinkSim::GetBufferBytes (void) const { return m_bufferBytes; }

double
UecCbfcBaselineLinkSim::GetFinalLineRateRatio (void) const
{
  if (m_samples.size () < 4)
    {
      return m_samples.empty () ? 0.0 : m_samples.back ().lineRateRatio;
    }
  size_t start = (m_samples.size () * 3) / 5;
  const auto& a = m_samples[start];
  const auto& b = m_samples.back ();
  double dt = b.timeSec - a.timeSec;
  if (dt <= 0)
    {
      return b.lineRateRatio;
    }
  double bytesA = (a.goodputBps * a.timeSec) / 8.0;
  double bytesB = (b.goodputBps * b.timeSec) / 8.0;
  double goodput = ((bytesB - bytesA) * 8.0) / dt;
  return goodput / m_lineRate.GetBitRate ();
}

double
UecCbfcBaselineLinkSim::GetFinalGoodputBps (void) const
{
  return GetFinalLineRateRatio () * m_lineRate.GetBitRate ();
}

void
UecCbfcBaselineLinkSim::WriteCsv (const std::string& path) const
{
  std::ofstream ofs (path.c_str ());
  ofs << "time_s,goodput_bps,line_rate_ratio,rx_occupancy,available_credits\n";
  for (const auto& s : m_samples)
    {
      ofs << s.timeSec << ","
          << s.goodputBps << ","
          << s.lineRateRatio << ","
          << s.rxOccupancy << ","
          << s.availableCredits << "\n";
    }
}

// ---------------------------------------------------------------------------
// Switch simulator (fixed equal allocation)
// ---------------------------------------------------------------------------

TypeId
UecCbfcBaselineSwitchSim::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecCbfcBaselineSwitchSim")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecCbfcBaselineSwitchSim> ()
  ;
  return tid;
}

UecCbfcBaselineSwitchSim::UecCbfcBaselineSwitchSim ()
  : m_lineRate (DataRate ("400Gbps")),
    m_distanceMeters (2000.0),
    m_numPorts (512),
    m_totalBufferBytes (480ull * 1000ull * 1000ull),
    m_perPortBufferBytes (0),
    m_bdpBytes (0),
    m_rtt (MicroSeconds (20)),
    m_mtu (1024),
    m_samplePeriod (MicroSeconds (50)),
    m_simDuration (MilliSeconds (2)),
    m_lineRateThreshold (0.99),
    m_fiberMps (2.0e8)
{
}

UecCbfcBaselineSwitchSim::~UecCbfcBaselineSwitchSim ()
{
}

void
UecCbfcBaselineSwitchSim::DoDispose (void)
{
  m_repLink = nullptr;
  Object::DoDispose ();
}

void
UecCbfcBaselineSwitchSim::Configure (DataRate lineRatePerPort,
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

  // One-way propagation; CBFC credit loop ≈ RTT = 2 × one-way.
  double oneWaySec = m_distanceMeters / m_fiberMps;
  m_rtt = Seconds (2.0 * oneWaySec);

  double bdp = (m_rtt.GetSeconds () * m_lineRate.GetBitRate ()) / 8.0;
  m_bdpBytes = static_cast<uint64_t> (std::llround (bdp));
  m_perPortBufferBytes = m_totalBufferBytes / m_numPorts;

  NS_LOG_INFO ("[CbfcBaselineSwitch] ports=" << m_numPorts
               << " C=" << m_lineRate
               << " dist=" << m_distanceMeters << "m"
               << " RTT=" << m_rtt
               << " BDP=" << m_bdpBytes << "B"
               << " totalBuf=" << m_totalBufferBytes << "B"
               << " perPort=" << m_perPortBufferBytes << "B");
}

uint64_t UecCbfcBaselineSwitchSim::GetPerPortBufferBytes (void) const { return m_perPortBufferBytes; }
uint64_t UecCbfcBaselineSwitchSim::GetBdpBytes (void) const { return m_bdpBytes; }
Time UecCbfcBaselineSwitchSim::GetRtt (void) const { return m_rtt; }

CbfcBaselineSwitchResult
UecCbfcBaselineSwitchSim::Run (void)
{
  m_repLink = CreateObject<UecCbfcBaselineLinkSim> ();
  m_repLink->Configure (m_lineRate,
                        m_rtt,
                        m_perPortBufferBytes,
                        m_mtu,
                        m_samplePeriod,
                        m_simDuration);
  m_repLink->Run ();
  m_samples = m_repLink->GetSamples ();

  double ratio = m_repLink->GetFinalLineRateRatio ();
  double goodput = m_repLink->GetFinalGoodputBps ();
  uint64_t drops = m_repLink->GetRxStats ().bytesDropped;
  bool lineRate = (ratio >= m_lineRateThreshold);

  CbfcBaselineSwitchResult out;
  out.numPorts = m_numPorts;
  out.totalBufferBytes = m_totalBufferBytes;
  out.perPortBufferBytes = m_perPortBufferBytes;
  out.bdpBytes = m_bdpBytes;
  out.perPortGoodputBps = goodput;
  out.aggregateGoodputBps = goodput * m_numPorts;
  out.perPortLineRateBps = m_lineRate.GetBitRate ();
  out.aggregateLineRateBps = m_lineRate.GetBitRate () * static_cast<double> (m_numPorts);
  out.perPortRatio = ratio;
  out.lineRatePortCount = 0;
  out.ports.reserve (m_numPorts);

  for (uint32_t i = 0; i < m_numPorts; ++i)
    {
      CbfcBaselinePortResult p;
      p.portId = i;
      p.bufferBytes = m_perPortBufferBytes;
      p.bdpBytes = m_bdpBytes;
      p.lineRateRatio = ratio;
      p.goodputBps = goodput;
      p.achievesLineRate = lineRate;
      p.drops = drops;
      if (p.achievesLineRate)
        {
          out.lineRatePortCount++;
        }
      out.ports.push_back (p);
    }
  return out;
}

void
UecCbfcBaselineSwitchSim::WritePortCsv (const std::string& path,
                                        const CbfcBaselineSwitchResult& result) const
{
  std::ofstream ofs (path.c_str ());
  ofs << "port_id,buffer_bytes,bdp_bytes,line_rate_ratio,goodput_bps,achieves_line_rate,drops\n";
  for (const auto& p : result.ports)
    {
      ofs << p.portId << ","
          << p.bufferBytes << ","
          << p.bdpBytes << ","
          << p.lineRateRatio << ","
          << p.goodputBps << ","
          << (p.achievesLineRate ? 1 : 0) << ","
          << p.drops << "\n";
    }
}

void
UecCbfcBaselineSwitchSim::WriteTimeCsv (const std::string& path) const
{
  std::ofstream ofs (path.c_str ());
  ofs << "time_s,goodput_bps,line_rate_ratio,rx_occupancy,available_credits\n";
  for (const auto& s : m_samples)
    {
      ofs << s.timeSec << ","
          << s.goodputBps << ","
          << s.lineRateRatio << ","
          << s.rxOccupancy << ","
          << s.availableCredits << "\n";
    }
}

} // namespace ns3
