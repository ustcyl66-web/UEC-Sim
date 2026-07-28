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

#include "uec-scheme3.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include <algorithm>
#include <cmath>
#include <fstream>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("UecScheme3");
NS_OBJECT_ENSURE_REGISTERED (UecScheme3Endpoint);
NS_OBJECT_ENSURE_REGISTERED (UecScheme3LinkSim);

TypeId
UecScheme3Endpoint::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecScheme3Endpoint")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecScheme3Endpoint> ()
  ;
  return tid;
}

UecScheme3Endpoint::UecScheme3Endpoint ()
  : m_bdpBytes (0),
    m_bytesPerCredit (64),
    m_l1CapacityBytes (0),
    m_l2CapacityBytes (0),
    m_highWatermarkBytes (0),
    m_lowWatermarkBytes (0),
    m_creditBudget (0),
    m_availableCredits (0),
    m_nextSendSeq (0),
    m_nextId (1),
    m_l1OccupancyBytes (0),
    m_l2OccupancyBytes (0)
{
}

UecScheme3Endpoint::~UecScheme3Endpoint ()
{
}

void
UecScheme3Endpoint::DoDispose (void)
{
  m_l1Chunks.clear ();
  m_l2Chunks.clear ();
  m_deliveredIds.clear ();
  Object::DoDispose ();
}

void
UecScheme3Endpoint::Configure (uint32_t bdpBytes,
                               double l1Frac,
                               double l2Frac,
                               double highWatermarkFrac,
                               double lowWatermarkFrac,
                               uint32_t bytesPerCredit)
{
  m_bdpBytes = bdpBytes;
  m_bytesPerCredit = std::max (1u, bytesPerCredit);

  // Align the fused pool to whole packets so CBFC credits can cover a full
  // BDP in flight without fractional-credit bubbles or oversubscription.
  const uint32_t mtuLike = 1024;
  uint32_t packets = (bdpBytes + mtuLike - 1) / mtuLike;
  if (packets == 0)
    {
      packets = 1;
    }
  uint32_t alignedBdp = packets * mtuLike;

  m_l1CapacityBytes = static_cast<uint32_t> (std::llround (alignedBdp * l1Frac));
  m_l2CapacityBytes = static_cast<uint32_t> (std::llround (alignedBdp * l2Frac));
  // Keep exact fused capacity = aligned BDP (absorb rounding into L2)
  if (m_l1CapacityBytes + m_l2CapacityBytes != alignedBdp)
    {
      m_l2CapacityBytes = alignedBdp - m_l1CapacityBytes;
    }
  if (m_l2CapacityBytes == 0)
    {
      m_l2CapacityBytes = mtuLike;
      if (m_l1CapacityBytes > mtuLike)
        {
          m_l1CapacityBytes -= mtuLike;
        }
    }

  highWatermarkFrac = std::min (1.0, std::max (0.0, highWatermarkFrac));
  lowWatermarkFrac = std::min (highWatermarkFrac, std::max (0.0, lowWatermarkFrac));
  m_highWatermarkBytes =
      static_cast<uint32_t> (std::llround (m_l1CapacityBytes * highWatermarkFrac));
  m_lowWatermarkBytes =
      static_cast<uint32_t> (std::llround (m_l1CapacityBytes * lowWatermarkFrac));

  m_creditBudget = packets * CreditsForBytes (mtuLike);
  if (m_creditBudget == 0)
    {
      m_creditBudget = 1;
    }

  Reset ();

  NS_LOG_INFO ("[Scheme3] Configure BDP=" << bdpBytes
               << "B aligned=" << alignedBdp
               << "B L1=" << m_l1CapacityBytes << "B L2=" << m_l2CapacityBytes
               << "B highWM=" << m_highWatermarkBytes
               << "B lowWM=" << m_lowWatermarkBytes
               << "B creditBudget=" << m_creditBudget);
}

void
UecScheme3Endpoint::Reset (void)
{
  m_availableCredits = m_creditBudget;
  m_nextSendSeq = 0;
  m_nextId = 1;
  m_l1OccupancyBytes = 0;
  m_l2OccupancyBytes = 0;
  m_l1Chunks.clear ();
  m_l2Chunks.clear ();
  m_deliveredIds.clear ();
  m_stats = Scheme3Stats ();
}

uint32_t
UecScheme3Endpoint::CreditsForBytes (uint32_t bytes) const
{
  if (bytes == 0)
    {
      return 1;
    }
  return (bytes + m_bytesPerCredit - 1) / m_bytesPerCredit;
}

uint32_t UecScheme3Endpoint::GetL1Capacity (void) const { return m_l1CapacityBytes; }
uint32_t UecScheme3Endpoint::GetL2Capacity (void) const { return m_l2CapacityBytes; }
uint32_t
UecScheme3Endpoint::GetFusedCapacity (void) const
{
  return m_l1CapacityBytes + m_l2CapacityBytes;
}
uint32_t UecScheme3Endpoint::GetL1Occupancy (void) const { return m_l1OccupancyBytes; }
uint32_t UecScheme3Endpoint::GetL2Occupancy (void) const { return m_l2OccupancyBytes; }
uint32_t
UecScheme3Endpoint::GetFusedOccupancy (void) const
{
  return m_l1OccupancyBytes + m_l2OccupancyBytes;
}
uint32_t UecScheme3Endpoint::GetAvailableCredits (void) const { return m_availableCredits; }
uint32_t UecScheme3Endpoint::GetCreditBudget (void) const { return m_creditBudget; }
Scheme3Stats UecScheme3Endpoint::GetStats (void) const { return m_stats; }

void
UecScheme3Endpoint::UpdatePeaks (void)
{
  m_stats.peakL1Occupancy = std::max<uint64_t> (m_stats.peakL1Occupancy, m_l1OccupancyBytes);
  m_stats.peakL2Occupancy = std::max<uint64_t> (m_stats.peakL2Occupancy, m_l2OccupancyBytes);
  m_stats.peakFusedOccupancy =
      std::max<uint64_t> (m_stats.peakFusedOccupancy, GetFusedOccupancy ());
}

void
UecScheme3Endpoint::SpillToL2 (void)
{
  // Move whole chunks from L1 tail/front until L1 is at/under high watermark
  // or L2 is full. Prefer dequeuing from the front of L1 (oldest) into L2.
  uint32_t moved = 0;
  while (m_l1OccupancyBytes > m_highWatermarkBytes && !m_l1Chunks.empty ())
    {
      uint32_t chunk = m_l1Chunks.front ();
      if (m_l2OccupancyBytes + chunk > m_l2CapacityBytes)
        {
          break; // L2 cannot accept more
        }
      m_l1Chunks.pop_front ();
      m_l1OccupancyBytes -= chunk;
      m_l2Chunks.push_back (chunk);
      m_l2OccupancyBytes += chunk;
      moved += chunk;
    }
  if (moved > 0)
    {
      m_stats.spillEvents++;
      m_stats.spillBytes += moved;
      UpdatePeaks ();
      NS_LOG_INFO ("[Scheme3] Spill L1→L2 moved=" << moved
                   << " L1=" << m_l1OccupancyBytes
                   << " L2=" << m_l2OccupancyBytes);
    }
}

void
UecScheme3Endpoint::FillFromL2 (void)
{
  uint32_t moved = 0;
  while (m_l1OccupancyBytes < m_lowWatermarkBytes && !m_l2Chunks.empty ())
    {
      uint32_t chunk = m_l2Chunks.front ();
      if (m_l1OccupancyBytes + chunk > m_l1CapacityBytes)
        {
          break;
        }
      m_l2Chunks.pop_front ();
      m_l2OccupancyBytes -= chunk;
      m_l1Chunks.push_back (chunk);
      m_l1OccupancyBytes += chunk;
      moved += chunk;
    }
  if (moved > 0)
    {
      m_stats.fillEvents++;
      m_stats.fillBytes += moved;
      UpdatePeaks ();
      NS_LOG_INFO ("[Scheme3] Fill L2→L1 moved=" << moved
                   << " L1=" << m_l1OccupancyBytes
                   << " L2=" << m_l2OccupancyBytes);
    }
}

void
UecScheme3Endpoint::Rebalance (void)
{
  if (m_l1OccupancyBytes > m_highWatermarkBytes)
    {
      SpillToL2 ();
    }
  else if (m_l1OccupancyBytes < m_lowWatermarkBytes && !m_l2Chunks.empty ())
    {
      FillFromL2 ();
    }
}

bool
UecScheme3Endpoint::TrySendData (uint32_t payloadSize, Scheme3Frame& out)
{
  uint32_t need = CreditsForBytes (payloadSize);
  if (m_availableCredits < need)
    {
      m_stats.windowBlocks++;
      return false;
    }
  m_availableCredits -= need;
  m_stats.creditSends++;

  out.kind = Scheme3FrameKind::DATA;
  out.seq = m_nextSendSeq++;
  out.size = payloadSize;
  out.id = m_nextId++;
  return true;
}

void
UecScheme3Endpoint::NoteWireSend (const Scheme3Frame& frame)
{
  if (frame.kind == Scheme3FrameKind::DATA)
    {
      m_stats.bytesSentFirst += frame.size;
    }
}

bool
UecScheme3Endpoint::ReceiveData (const Scheme3Frame& data)
{
  if (data.kind != Scheme3FrameKind::DATA)
    {
      return false;
    }

  // Duplicate: ignore without consuming fused space / credits again
  if (m_deliveredIds.count (data.id))
    {
      return false;
    }

  // Prefer L1; if L1 full, try spill first then accept into L1; if still full,
  // accept into L2 directly (cross-chip overflow path).
  if (m_l1OccupancyBytes + data.size <= m_l1CapacityBytes)
    {
      m_l1Chunks.push_back (data.size);
      m_l1OccupancyBytes += data.size;
    }
  else
    {
      // Try to make room in L1 by spilling
      SpillToL2 ();
      if (m_l1OccupancyBytes + data.size <= m_l1CapacityBytes)
        {
          m_l1Chunks.push_back (data.size);
          m_l1OccupancyBytes += data.size;
        }
      else if (m_l2OccupancyBytes + data.size <= m_l2CapacityBytes)
        {
          m_l2Chunks.push_back (data.size);
          m_l2OccupancyBytes += data.size;
          m_stats.spillEvents++;
          m_stats.spillBytes += data.size;
        }
      else
        {
          // Fused pool exhausted — true drop (should be rare with correct CBFC)
          m_stats.bytesDropped += data.size;
          NS_LOG_WARN ("[Scheme3] DROP seq=" << data.seq
                       << " fusedOcc=" << GetFusedOccupancy ()
                       << " cap=" << GetFusedCapacity ());
          return false;
        }
    }

  m_deliveredIds[data.id] = true;
  m_stats.bytesDeliveredUnique += data.size;
  UpdatePeaks ();
  Rebalance ();
  return true;
}

uint32_t
UecScheme3Endpoint::Drain (uint32_t maxBytes, std::vector<Scheme3Frame>& creditOut)
{
  // Ensure L1 has data to drain when L2 holds backlog
  if (m_l1Chunks.empty () && !m_l2Chunks.empty ())
    {
      FillFromL2 ();
    }

  uint32_t drained = 0;
  while (!m_l1Chunks.empty ())
    {
      uint32_t chunk = m_l1Chunks.front ();
      if (drained + chunk > maxBytes)
        {
          break;
        }
      m_l1Chunks.pop_front ();
      m_l1OccupancyBytes -= chunk;
      drained += chunk;

      Scheme3Frame cr;
      cr.kind = Scheme3FrameKind::CREDIT;
      cr.seq = 0;
      cr.size = CreditsForBytes (chunk);
      cr.id = 0;
      creditOut.push_back (cr);
      m_stats.creditReturns++;
    }

  // After draining L1, pull from L2 if below low watermark
  Rebalance ();
  return drained;
}

void
UecScheme3Endpoint::ReceiveControl (const Scheme3Frame& ctrl)
{
  if (ctrl.kind != Scheme3FrameKind::CREDIT)
    {
      return;
    }
  m_availableCredits += ctrl.size;
  if (m_availableCredits > m_creditBudget)
    {
      m_availableCredits = m_creditBudget;
    }
  NS_LOG_INFO ("[Scheme3] TX credit +" << ctrl.size
               << " avail=" << m_availableCredits);
}

// ---------------------------------------------------------------------------
// Link simulator
// ---------------------------------------------------------------------------

TypeId
UecScheme3LinkSim::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecScheme3LinkSim")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecScheme3LinkSim> ()
  ;
  return tid;
}

UecScheme3LinkSim::UecScheme3LinkSim ()
  : m_lineRate (DataRate ("100Gbps")),
    m_drainRate (DataRate ("100Gbps")),
    m_congestDrainRate (DataRate ("0bps")),
    m_congestStart (Seconds (0)),
    m_congestEnd (Seconds (0)),
    m_rtt (MicroSeconds (2)),
    m_oneWay (MicroSeconds (1)),
    m_mtu (1024),
    m_bdpBytes (0),
    m_samplePeriod (MicroSeconds (50)),
    m_simDuration (MilliSeconds (2)),
    m_offerInterval (NanoSeconds (0)),
    m_uniqueDeliveredAtStart (0),
    m_running (false),
    m_drainBudgetBytes (0.0),
    m_nextTxTime (Seconds (0))
{
}

UecScheme3LinkSim::~UecScheme3LinkSim ()
{
}

void
UecScheme3LinkSim::DoDispose (void)
{
  m_tx = nullptr;
  m_rx = nullptr;
  Object::DoDispose ();
}

void
UecScheme3LinkSim::Configure (DataRate lineRate,
                              Time rtt,
                              DataRate drainRate,
                              uint32_t mtu,
                              double l1Frac,
                              double l2Frac,
                              double highWatermarkFrac,
                              double lowWatermarkFrac,
                              Time samplePeriod,
                              Time simDuration,
                              DataRate congestDrainRate,
                              Time congestStart,
                              Time congestEnd)
{
  m_lineRate = lineRate;
  m_rtt = rtt;
  m_oneWay = rtt / 2;
  m_drainRate = drainRate;
  m_mtu = mtu;
  m_samplePeriod = samplePeriod;
  m_simDuration = simDuration;
  m_congestDrainRate = congestDrainRate;
  m_congestStart = congestStart;
  m_congestEnd = congestEnd;

  double bdp = (rtt.GetSeconds () * lineRate.GetBitRate ()) / 8.0;
  m_bdpBytes = static_cast<uint32_t> (std::llround (bdp));
  if (m_bdpBytes < mtu * 4)
    {
      m_bdpBytes = mtu * 16;
    }

  double secondsPerPacket = (m_mtu * 8.0) / lineRate.GetBitRate ();
  m_offerInterval = Seconds (secondsPerPacket);

  m_tx = CreateObject<UecScheme3Endpoint> ();
  m_rx = CreateObject<UecScheme3Endpoint> ();
  m_tx->Configure (m_bdpBytes, l1Frac, l2Frac, highWatermarkFrac, lowWatermarkFrac, 64);
  m_rx->Configure (m_bdpBytes, l1Frac, l2Frac, highWatermarkFrac, lowWatermarkFrac, 64);

  m_samples.clear ();
  m_drainBudgetBytes = 0.0;
  m_nextTxTime = Seconds (0);

  NS_LOG_INFO ("[Scheme3Sim] C=" << lineRate << " RTT=" << rtt
               << " BDP=" << m_bdpBytes << "B drain=" << drainRate
               << " congestDrain=" << congestDrainRate
               << " window=[" << congestStart << "," << congestEnd << "]");
}

DataRate
UecScheme3LinkSim::CurrentDrainRate (void) const
{
  Time now = Simulator::Now ();
  if (m_congestEnd > m_congestStart
      && now >= m_congestStart
      && now < m_congestEnd
      && m_congestDrainRate.GetBitRate () > 0)
    {
      return m_congestDrainRate;
    }
  return m_drainRate;
}

void
UecScheme3LinkSim::Run (void)
{
  m_running = true;
  m_uniqueDeliveredAtStart = m_rx->GetStats ().bytesDeliveredUnique;
  Simulator::Schedule (Seconds (0), &UecScheme3LinkSim::StartOffer, this);
  Simulator::Schedule (m_samplePeriod, &UecScheme3LinkSim::SampleTick, this);
  Simulator::Schedule (m_offerInterval, &UecScheme3LinkSim::DrainTick, this);
  Simulator::Stop (m_simDuration);
  Simulator::Run ();
  Simulator::Destroy ();
  m_running = false;
}

void
UecScheme3LinkSim::StartOffer (void)
{
  OfferTick ();
}

void
UecScheme3LinkSim::TryOfferOnce (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }
  if (Simulator::Now () < m_nextTxTime)
    {
      return;
    }

  Scheme3Frame fr;
  if (m_tx->TrySendData (m_mtu, fr))
    {
      ScheduleWire (fr);
      m_nextTxTime = Simulator::Now () + m_offerInterval;
    }
}

void
UecScheme3LinkSim::OfferTick (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }

  TryOfferOnce ();
  Simulator::Schedule (m_offerInterval, &UecScheme3LinkSim::OfferTick, this);
}

void
UecScheme3LinkSim::ScheduleWire (const Scheme3Frame& frame)
{
  m_tx->NoteWireSend (frame);
  Simulator::Schedule (m_oneWay, &UecScheme3LinkSim::OnWireArrive, this, frame);
}

void
UecScheme3LinkSim::ScheduleCtrl (const Scheme3Frame& frame)
{
  Simulator::Schedule (m_oneWay, &UecScheme3LinkSim::OnCtrlArrive, this, frame);
}

void
UecScheme3LinkSim::OnWireArrive (Scheme3Frame frame)
{
  m_rx->ReceiveData (frame);
  m_rx->Rebalance ();
}

void
UecScheme3LinkSim::OnCtrlArrive (Scheme3Frame frame)
{
  m_tx->ReceiveControl (frame);
  // Close CBFC credit-loop bubbles: send as soon as credits return, still
  // gated by m_nextTxTime so the wire never exceeds line-rate.
  TryOfferOnce ();
}

void
UecScheme3LinkSim::DrainTick (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }

  DataRate drain = CurrentDrainRate ();
  double seconds = m_offerInterval.GetSeconds ();
  m_drainBudgetBytes += (drain.GetBitRate () * seconds) / 8.0;

  uint32_t maxBytes = static_cast<uint32_t> (m_drainBudgetBytes);
  if (maxBytes > 0)
    {
      std::vector<Scheme3Frame> credits;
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
  else
    {
      // Still rebalance during congestion (spill as L1 rises)
      m_rx->Rebalance ();
    }

  Simulator::Schedule (m_offerInterval, &UecScheme3LinkSim::DrainTick, this);
}

void
UecScheme3LinkSim::SampleTick (void)
{
  Time now = Simulator::Now ();
  if (now > m_simDuration)
    {
      return;
    }

  Scheme3Stats rx = m_rx->GetStats ();
  double elapsed = std::max (now.GetSeconds (), 1e-12);
  double deliveredBits = (rx.bytesDeliveredUnique - m_uniqueDeliveredAtStart) * 8.0;
  double goodput = deliveredBits / elapsed;
  double ratio = goodput / m_lineRate.GetBitRate ();

  Scheme3Sample s;
  s.timeSec = elapsed;
  s.goodputBps = goodput;
  s.lineRateRatio = ratio;
  s.l1Occupancy = m_rx->GetL1Occupancy ();
  s.l2Occupancy = m_rx->GetL2Occupancy ();
  s.fusedOccupancy = m_rx->GetFusedOccupancy ();
  s.availableCredits = m_tx->GetAvailableCredits ();
  s.spillBytes = rx.spillBytes;
  s.fillBytes = rx.fillBytes;
  s.drops = rx.bytesDropped;
  m_samples.push_back (s);

  Simulator::Schedule (m_samplePeriod, &UecScheme3LinkSim::SampleTick, this);
}

Scheme3Stats UecScheme3LinkSim::GetTxStats (void) const { return m_tx->GetStats (); }
Scheme3Stats UecScheme3LinkSim::GetRxStats (void) const { return m_rx->GetStats (); }
const std::vector<Scheme3Sample>& UecScheme3LinkSim::GetSamples (void) const { return m_samples; }
double UecScheme3LinkSim::GetLineRateBps (void) const { return m_lineRate.GetBitRate (); }
uint32_t UecScheme3LinkSim::GetBdpBytes (void) const { return m_bdpBytes; }

double
UecScheme3LinkSim::GetFinalLineRateRatio (void) const
{
  if (m_samples.empty ())
    {
      return 0.0;
    }
  // Prefer post-congestion steady state: last 40% of samples
  size_t start = (m_samples.size () * 3) / 5;
  if (m_samples.size () >= 4)
    {
      const auto& a = m_samples[start];
      const auto& b = m_samples.back ();
      double dt = b.timeSec - a.timeSec;
      if (dt > 0)
        {
          double bytesA = (a.goodputBps * a.timeSec) / 8.0;
          double bytesB = (b.goodputBps * b.timeSec) / 8.0;
          double goodput = ((bytesB - bytesA) * 8.0) / dt;
          return goodput / m_lineRate.GetBitRate ();
        }
    }
  return m_samples.back ().lineRateRatio;
}

void
UecScheme3LinkSim::WriteCsv (const std::string& path) const
{
  std::ofstream ofs (path.c_str ());
  ofs << "time_s,goodput_bps,line_rate_ratio,l1_occupancy,l2_occupancy,"
         "fused_occupancy,available_credits,spill_bytes,fill_bytes,drops\n";
  for (const auto& s : m_samples)
    {
      ofs << s.timeSec << ","
          << s.goodputBps << ","
          << s.lineRateRatio << ","
          << s.l1Occupancy << ","
          << s.l2Occupancy << ","
          << s.fusedOccupancy << ","
          << s.availableCredits << ","
          << s.spillBytes << ","
          << s.fillBytes << ","
          << s.drops << "\n";
    }
}

} // namespace ns3
