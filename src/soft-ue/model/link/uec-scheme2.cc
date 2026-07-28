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

#include "uec-scheme2.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include "ns3/uinteger.h"
#include "ns3/double.h"
#include "ns3/string.h"
#include "ns3/boolean.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("UecScheme2");
NS_OBJECT_ENSURE_REGISTERED (UecScheme2Endpoint);
NS_OBJECT_ENSURE_REGISTERED (UecScheme2LinkSim);

TypeId
UecScheme2Endpoint::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecScheme2Endpoint")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecScheme2Endpoint> ()
  ;
  return tid;
}

UecScheme2Endpoint::UecScheme2Endpoint ()
  : m_bdpBytes (0),
    m_bytesPerCredit (64),
    m_realCreditBudget (0),
    m_speculativeBudget (0),
    m_replayCapacityBytes (0),
    m_bounceTimeout (MicroSeconds (100)),
    m_availableCredits (0),
    m_speculativeUsed (0),
    m_nextSendSeq (0),
    m_bounceMode (false),
    m_bounceFromSeq (0),
    m_replayCursor (0),
    m_replaying (false),
    m_nextId (1),
    m_rxOccupancyBytes (0),
    m_nextExpectedSeq (0),
    m_rxBounceActive (false),
    m_resumeThreshold (0)
{
}

UecScheme2Endpoint::~UecScheme2Endpoint ()
{
}

void
UecScheme2Endpoint::DoDispose (void)
{
  m_replay.clear ();
  m_rxBufferChunks.clear ();
  m_deliveredIds.clear ();
  Object::DoDispose ();
}

void
UecScheme2Endpoint::Configure (uint32_t bdpBytes,
                               double realCreditFrac,
                               double speculativeFrac,
                               double replayFrac,
                               uint32_t bytesPerCredit,
                               Time bounceTimeout)
{
  m_bdpBytes = bdpBytes;
  m_bytesPerCredit = std::max (1u, bytesPerCredit);
  m_bounceTimeout = bounceTimeout;

  uint32_t realBytes = static_cast<uint32_t> (std::llround (bdpBytes * realCreditFrac));
  uint32_t specBytes = static_cast<uint32_t> (std::llround (bdpBytes * speculativeFrac));
  m_replayCapacityBytes = static_cast<uint32_t> (std::llround (bdpBytes * replayFrac));

  m_realCreditBudget = CreditsForBytes (realBytes);
  m_speculativeBudget = CreditsForBytes (specBytes);
  // Ensure at least 1 credit each when BDP is non-trivial
  if (bdpBytes > 0 && m_realCreditBudget == 0)
    {
      m_realCreditBudget = 1;
    }
  if (bdpBytes > 0 && m_speculativeBudget == 0)
    {
      m_speculativeBudget = 1;
    }

  m_resumeThreshold = realBytes / 2; // hysteresis: resume below 50% of real buffer
  Reset ();

  NS_LOG_INFO ("[Scheme2] Configure BDP=" << bdpBytes
               << "B realCredits=" << m_realCreditBudget
               << " (" << realBytes << "B)"
               << " speculative=" << m_speculativeBudget
               << " (" << specBytes << "B)"
               << " replayCap=" << m_replayCapacityBytes << "B");
}

void
UecScheme2Endpoint::Reset (void)
{
  m_availableCredits = m_realCreditBudget;
  m_speculativeUsed = 0;
  m_nextSendSeq = 0;
  m_bounceMode = false;
  m_bounceFromSeq = 0;
  m_replayCursor = 0;
  m_replaying = false;
  m_replay.clear ();
  m_nextId = 1;
  m_rxOccupancyBytes = 0;
  m_nextExpectedSeq = 0;
  m_rxBounceActive = false;
  m_rxBufferChunks.clear ();
  m_deliveredIds.clear ();
  m_stats = Scheme2Stats ();
}

uint32_t
UecScheme2Endpoint::CreditsForBytes (uint32_t bytes) const
{
  if (bytes == 0)
    {
      return 1;
    }
  return (bytes + m_bytesPerCredit - 1) / m_bytesPerCredit;
}

uint32_t
UecScheme2Endpoint::BytesForCredits (uint32_t credits) const
{
  return credits * m_bytesPerCredit;
}

uint32_t UecScheme2Endpoint::GetRealCreditBudget (void) const { return m_realCreditBudget; }
uint32_t UecScheme2Endpoint::GetSpeculativeBudget (void) const { return m_speculativeBudget; }
uint32_t UecScheme2Endpoint::GetReplayCapacity (void) const { return m_replayCapacityBytes; }
uint32_t UecScheme2Endpoint::GetAvailableCredits (void) const { return m_availableCredits; }
uint32_t UecScheme2Endpoint::GetSpeculativeUsed (void) const { return m_speculativeUsed; }
uint32_t UecScheme2Endpoint::GetRxOccupancy (void) const { return m_rxOccupancyBytes; }
uint32_t UecScheme2Endpoint::GetReplayOccupancy (void) const
{
  uint32_t bytes = 0;
  for (const auto& kv : m_replay)
    {
      bytes += kv.second.frame.size;
    }
  return bytes;
}
bool UecScheme2Endpoint::IsBounceMode (void) const { return m_bounceMode; }
Scheme2Stats UecScheme2Endpoint::GetStats (void) const { return m_stats; }

bool
UecScheme2Endpoint::TrySendData (uint32_t payloadSize, Scheme2Frame& out)
{
  NS_LOG_FUNCTION (this << payloadSize);

  if (m_bounceMode || m_replaying)
    {
      // Pause new frames while bounced / replaying continuous suffix
      m_stats.windowBlocks++;
      return false;
    }

  uint32_t need = CreditsForBytes (payloadSize);
  uint32_t replayOcc = GetReplayOccupancy ();
  if (replayOcc + payloadSize > m_replayCapacityBytes)
    {
      m_stats.windowBlocks++;
      NS_LOG_INFO ("[Scheme2] TX blocked: replay full occ=" << replayOcc);
      return false;
    }

  bool speculative = false;
  if (m_availableCredits >= need)
    {
      m_availableCredits -= need;
      m_stats.creditSends++;
    }
  else if (m_speculativeUsed + need <= m_speculativeBudget)
    {
      m_speculativeUsed += need;
      speculative = true;
      m_stats.speculativeSends++;
    }
  else
    {
      m_stats.windowBlocks++;
      NS_LOG_LOGIC ("[Scheme2] TX blocked: no credit/spec need=" << need
                    << " avail=" << m_availableCredits
                    << " specUsed=" << m_speculativeUsed);
      return false;
    }

  Scheme2Frame fr;
  fr.kind = Scheme2FrameKind::DATA;
  fr.seq = m_nextSendSeq++;
  fr.size = payloadSize;
  fr.speculative = speculative;
  fr.id = m_nextId++;

  Scheme2ReplayEntry entry;
  entry.frame = fr;
  entry.sendTime = Simulator::Now ();
  entry.bounced = false;
  m_replay[fr.seq] = entry;

  out = fr;
  NS_LOG_INFO ("[Scheme2] TX DATA seq=" << fr.seq
               << " size=" << payloadSize
               << (speculative ? " SPEC" : " CREDIT")
               << " availCred=" << m_availableCredits
               << " specUsed=" << m_speculativeUsed);
  return true;
}

bool
UecScheme2Endpoint::TryReplayNext (Scheme2Frame& out)
{
  if (!m_replaying)
    {
      return false;
    }
  auto it = m_replay.find (m_replayCursor);
  if (it == m_replay.end ())
    {
      // Finished continuous suffix currently in replay
      m_replaying = false;
      m_bounceMode = false;
      NS_LOG_INFO ("[Scheme2] Replay complete; resume new sends");
      return false;
    }

  out = it->second.frame;
  it->second.bounced = false;
  it->second.sendTime = Simulator::Now ();
  m_replayCursor++;
  // Retransmit does NOT consume credit (credit conservation)
  NS_LOG_INFO ("[Scheme2] Replay DATA seq=" << out.seq);
  return true;
}

void
UecScheme2Endpoint::NoteWireSend (const Scheme2Frame& frame, bool isRetransmit)
{
  if (frame.kind != Scheme2FrameKind::DATA)
    {
      return;
    }
  if (isRetransmit)
    {
      m_stats.bytesRetransmitted += frame.size;
    }
  else
    {
      m_stats.bytesSentFirst += frame.size;
    }
}

void
UecScheme2Endpoint::EnterBounce (uint32_t fromSeq)
{
  if (!m_bounceMode)
    {
      m_stats.bounceEvents++;
    }
  m_bounceMode = true;
  m_bounceFromSeq = fromSeq;
  m_replaying = false;
  // Mark all seq >= fromSeq as bounced in replay
  for (auto& kv : m_replay)
    {
      if (kv.first >= fromSeq)
        {
          kv.second.bounced = true;
        }
    }
  NS_LOG_INFO ("[Scheme2] Enter bounce mode fromSeq=" << fromSeq);
}

bool
UecScheme2Endpoint::ReceiveData (const Scheme2Frame& data, std::vector<Scheme2Frame>& ctrlOut)
{
  NS_LOG_FUNCTION (this << data.seq << data.size);

  if (data.kind != Scheme2FrameKind::DATA)
    {
      return false;
    }

  // Duplicate / already delivered id: ACK but no credit return, no deliver
  if (m_deliveredIds.count (data.id))
    {
      Scheme2Frame ack;
      ack.kind = Scheme2FrameKind::ACK;
      ack.seq = data.seq;
      ack.size = 0;
      ack.speculative = false;
      ack.id = 0;
      ctrlOut.push_back (ack);
      m_stats.acks++;
      NS_LOG_INFO ("[Scheme2] RX duplicate id=" << data.id << " seq=" << data.seq);
      return false;
    }

  // Continuous bounce until resume: do not buffer, do not return credit
  uint32_t realBufBytes = BytesForCredits (m_realCreditBudget);
  bool bufferFull = (m_rxOccupancyBytes + data.size > realBufBytes) || m_rxBounceActive;

  if (bufferFull)
    {
      if (!m_rxBounceActive)
        {
          m_rxBounceActive = true;
          m_stats.bounceEvents++;
        }
      Scheme2Frame nack;
      nack.kind = Scheme2FrameKind::NACK;
      nack.seq = m_nextExpectedSeq; // ask go-back-N from expected
      // If this frame is the expected one but buffer full, NACK this seq
      if (data.seq == m_nextExpectedSeq)
        {
          nack.seq = data.seq;
        }
      nack.size = 0;
      nack.speculative = false;
      nack.id = 0;
      ctrlOut.push_back (nack);
      m_stats.nacks++;
      NS_LOG_INFO ("[Scheme2] RX bounce NACK seq=" << nack.seq
                   << " occ=" << m_rxOccupancyBytes
                   << "/" << realBufBytes);
      return false;
    }

  // Gap: out-of-order → NACK expected (go-back-N), continuous bounce semantics
  if (data.seq > m_nextExpectedSeq)
    {
      m_rxBounceActive = true;
      Scheme2Frame nack;
      nack.kind = Scheme2FrameKind::NACK;
      nack.seq = m_nextExpectedSeq;
      nack.size = 0;
      nack.speculative = false;
      nack.id = 0;
      ctrlOut.push_back (nack);
      m_stats.nacks++;
      NS_LOG_INFO ("[Scheme2] RX gap NACK expected=" << m_nextExpectedSeq
                   << " got=" << data.seq);
      return false;
    }

  if (data.seq < m_nextExpectedSeq)
    {
      // Old retransmit after we moved on: ACK only
      Scheme2Frame ack;
      ack.kind = Scheme2FrameKind::ACK;
      ack.seq = data.seq;
      ack.size = 0;
      ack.speculative = false;
      ack.id = 0;
      ctrlOut.push_back (ack);
      m_stats.acks++;
      return false;
    }

  // In-order accept
  m_nextExpectedSeq++;
  m_rxOccupancyBytes += data.size;
  m_rxBufferChunks.push_back (data.size);
  m_deliveredIds[data.id] = true;
  m_stats.bytesDeliveredUnique += data.size;

  Scheme2Frame ack;
  ack.kind = Scheme2FrameKind::ACK;
  ack.seq = data.seq;
  ack.size = 0;
  ack.speculative = false;
  ack.id = 0;
  ctrlOut.push_back (ack);
  m_stats.acks++;

  NS_LOG_INFO ("[Scheme2] RX accept seq=" << data.seq
               << " occ=" << m_rxOccupancyBytes
               << " nextExpected=" << m_nextExpectedSeq);
  return true;
}

uint32_t
UecScheme2Endpoint::Drain (uint32_t maxBytes, std::vector<Scheme2Frame>& creditOut)
{
  uint32_t drained = 0;
  while (!m_rxBufferChunks.empty ())
    {
      uint32_t chunk = m_rxBufferChunks.front ();
      if (drained + chunk > maxBytes)
        {
          break; // wait until budget covers the next full chunk
        }
      m_rxBufferChunks.pop_front ();
      m_rxOccupancyBytes -= chunk;
      drained += chunk;

      Scheme2Frame cr;
      cr.kind = Scheme2FrameKind::CREDIT;
      cr.seq = 0;
      cr.size = CreditsForBytes (chunk);
      cr.speculative = false;
      cr.id = 0;
      creditOut.push_back (cr);
      m_stats.creditReturns++;
    }
  return drained;
}

bool
UecScheme2Endpoint::MaybeResume (uint32_t resumeThresholdBytes, Scheme2Frame& resumeOut)
{
  if (!m_rxBounceActive)
    {
      return false;
    }
  uint32_t thr = resumeThresholdBytes ? resumeThresholdBytes : m_resumeThreshold;
  if (m_rxOccupancyBytes > thr)
    {
      return false;
    }
  m_rxBounceActive = false;
  resumeOut.kind = Scheme2FrameKind::RESUME;
  resumeOut.seq = m_nextExpectedSeq;
  resumeOut.size = 0;
  resumeOut.speculative = false;
  resumeOut.id = 0;
  m_stats.resumes++;
  NS_LOG_INFO ("[Scheme2] RX RESUME at occ=" << m_rxOccupancyBytes
               << " nextExpected=" << m_nextExpectedSeq);
  return true;
}

void
UecScheme2Endpoint::ReleaseReplayUpTo (uint32_t ackSeq)
{
  while (!m_replay.empty () && m_replay.begin ()->first <= ackSeq)
    {
      m_replay.erase (m_replay.begin ());
    }
}

void
UecScheme2Endpoint::ReceiveControl (const Scheme2Frame& ctrl)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (ctrl.kind) << ctrl.seq);

  switch (ctrl.kind)
    {
    case Scheme2FrameKind::ACK:
      ReleaseReplayUpTo (ctrl.seq);
      break;

    case Scheme2FrameKind::NACK:
      EnterBounce (ctrl.seq);
      break;

    case Scheme2FrameKind::CREDIT:
      {
        uint32_t credits = ctrl.size;
        m_availableCredits += credits;
        if (m_availableCredits > m_realCreditBudget)
          {
            m_availableCredits = m_realCreditBudget;
          }
        // Speculative quota rolls as credits return
        if (m_speculativeUsed >= credits)
          {
            m_speculativeUsed -= credits;
          }
        else
          {
            m_speculativeUsed = 0;
          }
        NS_LOG_INFO ("[Scheme2] TX credit return +" << credits
                     << " avail=" << m_availableCredits
                     << " specUsed=" << m_speculativeUsed);
      }
      break;

    case Scheme2FrameKind::RESUME:
      // Start continuous suffix replay from bounceFromSeq
      m_replaying = true;
      m_replayCursor = m_bounceFromSeq;
      m_bounceMode = true; // stay paused for new frames until replay finishes
      NS_LOG_INFO ("[Scheme2] TX RESUME → replay from seq=" << m_replayCursor);
      break;

    default:
      break;
    }
}

// ---------------------------------------------------------------------------
// Link simulator
// ---------------------------------------------------------------------------

TypeId
UecScheme2LinkSim::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecScheme2LinkSim")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecScheme2LinkSim> ()
  ;
  return tid;
}

UecScheme2LinkSim::UecScheme2LinkSim ()
  : m_lineRate (DataRate ("100Gbps")),
    m_drainRate (DataRate ("100Gbps")),
    m_rtt (MicroSeconds (2)),
    m_oneWay (MicroSeconds (1)),
    m_mtu (1024),
    m_bdpBytes (0),
    m_samplePeriod (MicroSeconds (50)),
    m_simDuration (MilliSeconds (2)),
    m_offerInterval (NanoSeconds (0)),
    m_uniqueDeliveredAtStart (0),
    m_running (false),
    m_drainBudgetBytes (0.0)
{
}

UecScheme2LinkSim::~UecScheme2LinkSim ()
{
}

void
UecScheme2LinkSim::DoDispose (void)
{
  m_tx = nullptr;
  m_rx = nullptr;
  Object::DoDispose ();
}

void
UecScheme2LinkSim::Configure (DataRate lineRate,
                              Time rtt,
                              DataRate drainRate,
                              uint32_t mtu,
                              double realCreditFrac,
                              double speculativeFrac,
                              double replayFrac,
                              Time samplePeriod,
                              Time simDuration)
{
  m_lineRate = lineRate;
  m_rtt = rtt;
  m_oneWay = rtt / 2;
  m_drainRate = drainRate;
  m_mtu = mtu;
  m_samplePeriod = samplePeriod;
  m_simDuration = simDuration;

  // BDP = RTT * C (bytes)
  double bdp = (rtt.GetSeconds () * lineRate.GetBitRate ()) / 8.0;
  m_bdpBytes = static_cast<uint32_t> (std::llround (bdp));
  if (m_bdpBytes < mtu * 4)
    {
      // Ensure a usable BDP for short-RTT experiments
      m_bdpBytes = mtu * 16;
    }

  double secondsPerPacket = (m_mtu * 8.0) / lineRate.GetBitRate ();
  m_offerInterval = Seconds (secondsPerPacket);

  m_tx = CreateObject<UecScheme2Endpoint> ();
  m_rx = CreateObject<UecScheme2Endpoint> ();
  // TX endpoint holds credit/spec/replay budgets; RX holds buffer budget (same real size)
  m_tx->Configure (m_bdpBytes, realCreditFrac, speculativeFrac, replayFrac, 64,
                   m_rtt * 4);
  m_rx->Configure (m_bdpBytes, realCreditFrac, speculativeFrac, replayFrac, 64,
                   m_rtt * 4);

  m_samples.clear ();
  m_drainBudgetBytes = 0.0;
  NS_LOG_INFO ("[Scheme2Sim] C=" << lineRate << " RTT=" << rtt
               << " BDP=" << m_bdpBytes << "B drain=" << drainRate
               << " MTU=" << mtu);
}

void
UecScheme2LinkSim::Run (void)
{
  m_running = true;
  m_uniqueDeliveredAtStart = m_rx->GetStats ().bytesDeliveredUnique;
  Simulator::Schedule (Seconds (0), &UecScheme2LinkSim::StartOffer, this);
  Simulator::Schedule (m_samplePeriod, &UecScheme2LinkSim::SampleTick, this);
  Simulator::Schedule (m_offerInterval, &UecScheme2LinkSim::DrainTick, this);
  Simulator::Stop (m_simDuration);
  Simulator::Run ();
  Simulator::Destroy ();
  m_running = false;
}

void
UecScheme2LinkSim::StartOffer (void)
{
  OfferTick ();
}

void
UecScheme2LinkSim::OfferTick (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }

  // Prefer finishing replay suffix before new data
  Scheme2Frame fr;
  if (m_tx->TryReplayNext (fr))
    {
      ScheduleWire (fr, true);
    }
  else if (m_tx->TrySendData (m_mtu, fr))
    {
      ScheduleWire (fr, false);
    }

  Simulator::Schedule (m_offerInterval, &UecScheme2LinkSim::OfferTick, this);
}

void
UecScheme2LinkSim::ScheduleWire (const Scheme2Frame& frame, bool isRetransmit)
{
  m_tx->NoteWireSend (frame, isRetransmit);
  Simulator::Schedule (m_oneWay, &UecScheme2LinkSim::OnWireArrive, this, frame);
}

void
UecScheme2LinkSim::ScheduleCtrl (const Scheme2Frame& frame)
{
  Simulator::Schedule (m_oneWay, &UecScheme2LinkSim::OnCtrlArrive, this, frame);
}

void
UecScheme2LinkSim::OnWireArrive (Scheme2Frame frame)
{
  std::vector<Scheme2Frame> ctrl;
  m_rx->ReceiveData (frame, ctrl);
  for (const auto& c : ctrl)
    {
      ScheduleCtrl (c);
    }
}

void
UecScheme2LinkSim::OnCtrlArrive (Scheme2Frame frame)
{
  m_tx->ReceiveControl (frame);
  // OfferTick preferentially drains replay after RESUME
}

void
UecScheme2LinkSim::DrainTick (void)
{
  if (Simulator::Now () >= m_simDuration)
    {
      return;
    }

  // Accumulate fractional drain allowance so drain=0.8C is honored even when
  // MTU-sized chunks do not divide the per-tick budget evenly.
  double seconds = m_offerInterval.GetSeconds ();
  m_drainBudgetBytes += (m_drainRate.GetBitRate () * seconds) / 8.0;

  uint32_t maxBytes = static_cast<uint32_t> (m_drainBudgetBytes);
  if (maxBytes > 0)
    {
      std::vector<Scheme2Frame> credits;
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

  Scheme2Frame resume;
  if (m_rx->MaybeResume (0, resume))
    {
      ScheduleCtrl (resume);
    }

  Simulator::Schedule (m_offerInterval, &UecScheme2LinkSim::DrainTick, this);
}

void
UecScheme2LinkSim::SampleTick (void)
{
  Time now = Simulator::Now ();
  if (now > m_simDuration)
    {
      return;
    }

  Scheme2Stats rx = m_rx->GetStats ();
  Scheme2Stats tx = m_tx->GetStats ();
  double elapsed = std::max (now.GetSeconds (), 1e-12);
  double deliveredBits = (rx.bytesDeliveredUnique - m_uniqueDeliveredAtStart) * 8.0;
  double goodput = deliveredBits / elapsed;
  double ratio = goodput / m_lineRate.GetBitRate ();

  Scheme2Sample s;
  s.timeSec = elapsed;
  s.goodputBps = goodput;
  s.lineRateRatio = ratio;
  s.rxOccupancy = m_rx->GetRxOccupancy ();
  s.availableCredits = m_tx->GetAvailableCredits ();
  s.speculativeUsed = m_tx->GetSpeculativeUsed ();
  s.replayOccupancy = m_tx->GetReplayOccupancy ();
  s.nacks = rx.nacks;
  s.retranBytes = tx.bytesRetransmitted;
  m_samples.push_back (s);

  Simulator::Schedule (m_samplePeriod, &UecScheme2LinkSim::SampleTick, this);
}

Scheme2Stats UecScheme2LinkSim::GetTxStats (void) const { return m_tx->GetStats (); }
Scheme2Stats UecScheme2LinkSim::GetRxStats (void) const { return m_rx->GetStats (); }
const std::vector<Scheme2Sample>& UecScheme2LinkSim::GetSamples (void) const { return m_samples; }
double UecScheme2LinkSim::GetLineRateBps (void) const { return m_lineRate.GetBitRate (); }
uint32_t UecScheme2LinkSim::GetBdpBytes (void) const { return m_bdpBytes; }

double
UecScheme2LinkSim::GetFinalLineRateRatio (void) const
{
  if (m_samples.empty ())
    {
      return 0.0;
    }
  // Average the second half of samples to reflect steady-state behaviour
  size_t start = m_samples.size () / 2;
  double sum = 0.0;
  size_t n = 0;
  for (size_t i = start; i < m_samples.size (); ++i)
    {
      // Instantaneous ratio from consecutive delivered deltas would be better;
      // approximate using sample lineRateRatio growth: recompute from sample fields.
      sum += m_samples[i].lineRateRatio;
      ++n;
    }
  // Prefer end-to-end goodput over the second half via sample endpoints
  if (m_samples.size () >= 4)
    {
      const auto& a = m_samples[start];
      const auto& b = m_samples.back ();
      double dt = b.timeSec - a.timeSec;
      if (dt > 0)
        {
          // Recover delivered bytes from goodput*time at endpoints
          double bytesA = (a.goodputBps * a.timeSec) / 8.0;
          double bytesB = (b.goodputBps * b.timeSec) / 8.0;
          double goodput = ((bytesB - bytesA) * 8.0) / dt;
          return goodput / m_lineRate.GetBitRate ();
        }
    }
  return (n > 0) ? (sum / n) : m_samples.back ().lineRateRatio;
}

void
UecScheme2LinkSim::WriteCsv (const std::string& path) const
{
  std::ofstream ofs (path.c_str ());
  ofs << "time_s,goodput_bps,line_rate_ratio,rx_occupancy,available_credits,"
         "speculative_used,replay_occupancy,nacks,retran_bytes\n";
  for (const auto& s : m_samples)
    {
      ofs << s.timeSec << ","
          << s.goodputBps << ","
          << s.lineRateRatio << ","
          << s.rxOccupancy << ","
          << s.availableCredits << ","
          << s.speculativeUsed << ","
          << s.replayOccupancy << ","
          << s.nacks << ","
          << s.retranBytes << "\n";
    }
}

} // namespace ns3
