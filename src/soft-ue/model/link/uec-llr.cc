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

#include "uec-llr.h"
#include "uec-llr-header.h"
#include "uec-llr-tag.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include "ns3/uinteger.h"
#include "ns3/boolean.h"
#include "ns3/nstime.h"

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("UecLlrManager");
NS_OBJECT_ENSURE_REGISTERED (UecLlrManager);

TypeId
UecLlrManager::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecLlrManager")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecLlrManager> ()
    .AddAttribute ("NumVcs",
                   "Number of virtual channels",
                   UintegerValue (4),
                   MakeUintegerAccessor (&UecLlrManager::m_numVcs),
                   MakeUintegerChecker<uint8_t> (1, 16))
    .AddAttribute ("WindowSize",
                   "Maximum outstanding LLR frames per VC (replay window)",
                   UintegerValue (16),
                   MakeUintegerAccessor (&UecLlrManager::m_windowSize),
                   MakeUintegerChecker<uint32_t> (1))
    .AddAttribute ("Timeout",
                   "LLR retransmission timeout (should be slightly above link RTT)",
                   TimeValue (MicroSeconds (10)),
                   MakeTimeAccessor (&UecLlrManager::m_timeout),
                   MakeTimeChecker ())
    .AddAttribute ("EnableLlr",
                   "Enable UEC Link-Level Retry",
                   BooleanValue (false),
                   MakeBooleanAccessor (&UecLlrManager::m_enabled),
                   MakeBooleanChecker ())
    .AddTraceSource ("Ack",
                     "Fired when an ACK is received",
                     MakeTraceSourceAccessor (&UecLlrManager::m_ackTrace),
                     "ns3::UecLlrManager::AckTracedCallback")
    .AddTraceSource ("Nack",
                     "Fired when a NACK is received",
                     MakeTraceSourceAccessor (&UecLlrManager::m_nackTrace),
                     "ns3::UecLlrManager::NackTracedCallback")
    .AddTraceSource ("Retransmit",
                     "Fired when a frame is retransmitted",
                     MakeTraceSourceAccessor (&UecLlrManager::m_retransmitTrace),
                     "ns3::UecLlrManager::RetransmitTracedCallback")
  ;
  return tid;
}

UecLlrManager::UecLlrManager ()
  : m_initialized (false),
    m_enabled (false),
    m_numVcs (4),
    m_windowSize (16),
    m_timeout (MicroSeconds (10)),
    m_localFep (0)
{
  NS_LOG_FUNCTION (this);
}

UecLlrManager::~UecLlrManager ()
{
  NS_LOG_FUNCTION (this);
}

void
UecLlrManager::DoDispose (void)
{
  NS_LOG_FUNCTION (this);
  for (auto& vc : m_vcs)
    {
      if (vc.timeoutEvent.IsPending ())
        {
          Simulator::Cancel (vc.timeoutEvent);
        }
      vc.replay.clear ();
    }
  m_sendFrame = SendFrameCallback ();
  m_deliver = DeliverCallback ();
  m_vcs.clear ();
  Object::DoDispose ();
}

void
UecLlrManager::Initialize (uint8_t numVcs,
                           uint32_t windowSize,
                           Time timeout,
                           bool enable)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (numVcs) << windowSize << timeout << enable);

  // Cancel any pending timeouts before reset
  for (auto& vc : m_vcs)
    {
      if (vc.timeoutEvent.IsPending ())
        {
          Simulator::Cancel (vc.timeoutEvent);
        }
    }

  m_numVcs = numVcs;
  m_windowSize = windowSize;
  m_timeout = timeout;
  m_enabled = enable;
  m_vcs.assign (m_numVcs, UecLlrVcState ());
  m_initialized = true;
  ResetStatistics ();

  NS_LOG_INFO ("[UEC-LLR] Initialized: VCs=" << static_cast<uint32_t> (m_numVcs)
               << " window=" << m_windowSize
               << " timeout=" << m_timeout
               << " enabled=" << (m_enabled ? "true" : "false"));
}

void
UecLlrManager::SetEnabled (bool enable)
{
  m_enabled = enable;
}

bool
UecLlrManager::IsEnabled (void) const
{
  return m_enabled;
}

bool
UecLlrManager::IsInitialized (void) const
{
  return m_initialized;
}

uint8_t
UecLlrManager::GetNumVcs (void) const
{
  return m_numVcs;
}

uint32_t
UecLlrManager::GetWindowSize (void) const
{
  return m_windowSize;
}

Time
UecLlrManager::GetTimeout (void) const
{
  return m_timeout;
}

void
UecLlrManager::SetSendFrameCallback (SendFrameCallback cb)
{
  m_sendFrame = cb;
}

void
UecLlrManager::SetDeliverCallback (DeliverCallback cb)
{
  m_deliver = cb;
}

void
UecLlrManager::SetLocalFep (uint32_t fep)
{
  m_localFep = fep;
}

uint8_t
UecLlrManager::MapTrafficClassToVc (uint8_t tc) const
{
  if (m_numVcs == 0)
    {
      return 0;
    }
  return static_cast<uint8_t> (tc % m_numVcs);
}

bool
UecLlrManager::ValidVc (uint8_t vcId) const
{
  return m_initialized && vcId < m_numVcs;
}

bool
UecLlrManager::TrySendData (Ptr<Packet> packet, uint8_t vcId, uint32_t srcFep, uint32_t destFep)
{
  NS_LOG_FUNCTION (this << packet << static_cast<uint32_t> (vcId) << srcFep << destFep);

  if (!m_enabled)
    {
      // LLR off: send raw packet
      if (m_sendFrame)
        {
          m_sendFrame (packet, destFep, srcFep);
        }
      return true;
    }
  if (!packet || !ValidVc (vcId) || !m_sendFrame)
    {
      return false;
    }

  UecLlrVcState& vc = m_vcs[vcId];
  if (vc.outstanding >= m_windowSize)
    {
      m_stats.windowBlocks++;
      NS_LOG_INFO ("[UEC-LLR] TX window full VC=" << static_cast<uint32_t> (vcId)
                   << " outstanding=" << vc.outstanding
                   << " window=" << m_windowSize);
      return false;
    }

  uint32_t seq = vc.nextSendSeq++;
  UecLlrHeader hdr;
  hdr.SetVcId (vcId);
  hdr.SetMsgType (UecLlrMsgType::DATA);
  hdr.SetSequence (seq);

  Ptr<Packet> framed = packet->Copy ();
  framed->AddHeader (hdr);

  UecLlrReplayEntry entry;
  entry.packet = framed->Copy ();
  entry.sendTime = Simulator::Now ();
  entry.sequence = seq;
  entry.destFep = destFep;
  entry.srcFep = srcFep;
  vc.replay[seq] = entry;
  if (vc.outstanding == 0)
    {
      vc.oldestUnacked = seq;
    }
  vc.outstanding++;
  m_stats.dataSent++;

  NS_LOG_INFO ("[UEC-LLR] TX data VC=" << static_cast<uint32_t> (vcId)
               << " seq=" << seq
               << " outstanding=" << vc.outstanding
               << " to FEP " << destFep);

  m_sendFrame (framed, destFep, srcFep);
  EnsureTimeout (vcId);
  return true;
}

void
UecLlrManager::EnsureTimeout (uint8_t vcId)
{
  if (!ValidVc (vcId))
    {
      return;
    }
  UecLlrVcState& vc = m_vcs[vcId];
  if (vc.outstanding == 0)
    {
      if (vc.timeoutEvent.IsPending ())
        {
          Simulator::Cancel (vc.timeoutEvent);
        }
      return;
    }
  if (!vc.timeoutEvent.IsPending ())
    {
      vc.timeoutEvent = Simulator::Schedule (m_timeout,
                                             &UecLlrManager::OnTimeout,
                                             this,
                                             vcId);
    }
}

void
UecLlrManager::OnTimeout (uint8_t vcId)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId));
  if (!ValidVc (vcId) || !m_enabled)
    {
      return;
    }
  UecLlrVcState& vc = m_vcs[vcId];
  if (vc.outstanding == 0 || vc.replay.empty ())
    {
      return;
    }

  m_stats.timeouts++;
  uint32_t fromSeq = vc.replay.begin ()->first;
  NS_LOG_INFO ("[UEC-LLR] Timeout VC=" << static_cast<uint32_t> (vcId)
               << " go-back-N from seq=" << fromSeq);
  RetransmitFrom (vcId, fromSeq);
  // Restart timeout for remaining outstanding frames
  EnsureTimeout (vcId);
}

void
UecLlrManager::StartGoBackN (uint8_t vcId, uint32_t fromSeq)
{
  RetransmitFrom (vcId, fromSeq);
}

void
UecLlrManager::RetransmitFrom (uint8_t vcId, uint32_t fromSeq)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId) << fromSeq);
  if (!ValidVc (vcId) || !m_sendFrame)
    {
      return;
    }

  UecLlrVcState& vc = m_vcs[vcId];
  vc.resending = true;

  // Snapshot first: send callbacks may process ACKs and erase replay entries
  std::vector<UecLlrReplayEntry> toResend;
  for (auto it = vc.replay.lower_bound (fromSeq); it != vc.replay.end (); ++it)
    {
      toResend.push_back (it->second);
    }

  for (auto& entry : toResend)
    {
      // Refresh send time if the entry is still outstanding
      auto live = vc.replay.find (entry.sequence);
      if (live != vc.replay.end ())
        {
          live->second.sendTime = Simulator::Now ();
        }
      m_stats.retranmissions++;
      m_retransmitTrace (vcId, entry.sequence);
      NS_LOG_INFO ("[UEC-LLR] Retransmit VC=" << static_cast<uint32_t> (vcId)
                   << " seq=" << entry.sequence);
      m_sendFrame (entry.packet->Copy (), entry.destFep, entry.srcFep);
    }
  vc.resending = false;
}

Ptr<Packet>
UecLlrManager::BuildControlPacket (uint8_t vcId, UecLlrMsgType type, uint32_t seq) const
{
  UecLlrHeader hdr;
  hdr.SetVcId (vcId);
  hdr.SetMsgType (type);
  hdr.SetSequence (seq);

  Ptr<Packet> pkt = Create<Packet> ();
  pkt->AddHeader (hdr);

  UecLlrControlTag tag;
  tag.SetVcId (vcId);
  pkt->AddPacketTag (tag);
  return pkt;
}

void
UecLlrManager::SendAck (uint8_t vcId, uint32_t seq, uint32_t peerFep)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId) << seq << peerFep);
  if (!m_sendFrame)
    {
      return;
    }
  Ptr<Packet> ack = BuildControlPacket (vcId, UecLlrMsgType::ACK, seq);
  m_stats.acksSent++;
  NS_LOG_INFO ("[UEC-LLR] Send ACK VC=" << static_cast<uint32_t> (vcId)
               << " seq=" << seq << " to FEP " << peerFep);
  m_sendFrame (ack, peerFep, m_localFep);
}

void
UecLlrManager::SendNack (uint8_t vcId, uint32_t seq, uint32_t peerFep)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId) << seq << peerFep);
  if (!m_sendFrame)
    {
      return;
    }
  Ptr<Packet> nack = BuildControlPacket (vcId, UecLlrMsgType::NACK, seq);
  m_stats.nacksSent++;
  m_nackTrace (vcId, seq);
  NS_LOG_INFO ("[UEC-LLR] Send NACK VC=" << static_cast<uint32_t> (vcId)
               << " seq=" << seq << " to FEP " << peerFep);
  m_sendFrame (nack, peerFep, m_localFep);
}

void
UecLlrManager::ProcessAck (uint8_t vcId, uint32_t seq)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId) << seq);
  if (!ValidVc (vcId))
    {
      return;
    }

  UecLlrVcState& vc = m_vcs[vcId];
  m_stats.acksReceived++;
  m_ackTrace (vcId, seq);

  // Cumulative ACK: release all replay entries with sequence <= seq
  while (!vc.replay.empty () && vc.replay.begin ()->first <= seq)
    {
      NS_LOG_DEBUG ("[UEC-LLR] Release replay seq=" << vc.replay.begin ()->first);
      vc.replay.erase (vc.replay.begin ());
      if (vc.outstanding > 0)
        {
          vc.outstanding--;
        }
    }

  if (!vc.replay.empty ())
    {
      vc.oldestUnacked = vc.replay.begin ()->first;
    }
  else
    {
      vc.oldestUnacked = vc.nextSendSeq;
      if (vc.timeoutEvent.IsPending ())
        {
          Simulator::Cancel (vc.timeoutEvent);
        }
    }

  NS_LOG_INFO ("[UEC-LLR] ACK processed VC=" << static_cast<uint32_t> (vcId)
               << " upto=" << seq
               << " outstanding=" << vc.outstanding);
  EnsureTimeout (vcId);
}

void
UecLlrManager::ProcessNack (uint8_t vcId, uint32_t seq)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId) << seq);
  if (!ValidVc (vcId))
    {
      return;
    }

  m_stats.nacksReceived++;
  NS_LOG_INFO ("[UEC-LLR] NACK received VC=" << static_cast<uint32_t> (vcId)
               << " fromSeq=" << seq << " -> go-back-N");
  RetransmitFrom (vcId, seq);
  EnsureTimeout (vcId);
}

bool
UecLlrManager::HandleReceivedFrame (Ptr<Packet> packet, uint32_t sourceFep, uint32_t destFep)
{
  NS_LOG_FUNCTION (this << packet << sourceFep << destFep);

  if (!m_enabled || !packet)
    {
      return false;
    }
  if (packet->GetSize () < 6)
    {
      return false;
    }

  // Control path: ACK/NACK tagged packets
  UecLlrControlTag ctrlTag;
  bool isControl = packet->PeekPacketTag (ctrlTag);

  UecLlrHeader hdr;
  packet->RemoveHeader (hdr);
  uint8_t vcId = hdr.GetVcId ();
  if (!ValidVc (vcId))
    {
      NS_LOG_WARN ("[UEC-LLR] Invalid VC in frame: " << static_cast<uint32_t> (vcId));
      return true;
    }

  UecLlrMsgType type = hdr.GetMsgType ();
  uint32_t seq = hdr.GetSequence ();

  if (isControl || type == UecLlrMsgType::ACK || type == UecLlrMsgType::NACK)
    {
      if (isControl)
        {
          packet->RemovePacketTag (ctrlTag);
        }
      if (type == UecLlrMsgType::ACK)
        {
          ProcessAck (vcId, seq);
        }
      else if (type == UecLlrMsgType::NACK)
        {
          ProcessNack (vcId, seq);
        }
      return true;
    }

  // DATA path
  UecLlrVcState& vc = m_vcs[vcId];
  if (seq == vc.nextExpectedSeq)
    {
      vc.nextExpectedSeq++;
      m_stats.dataDelivered++;
      SendAck (vcId, seq, sourceFep);

      NS_LOG_INFO ("[UEC-LLR] RX in-order VC=" << static_cast<uint32_t> (vcId)
                   << " seq=" << seq
                   << " nextExpected=" << vc.nextExpectedSeq);

      if (m_deliver)
        {
          m_deliver (packet, sourceFep, destFep);
        }
      return true;
    }

  if (seq < vc.nextExpectedSeq)
    {
      // Duplicate — ACK and drop
      m_stats.dataDroppedDuplicate++;
      SendAck (vcId, seq, sourceFep);
      NS_LOG_INFO ("[UEC-LLR] RX duplicate VC=" << static_cast<uint32_t> (vcId)
                   << " seq=" << seq);
      return true;
    }

  // Gap — NACK expected sequence and drop out-of-order frame (go-back-N)
  m_stats.dataDroppedGap++;
  SendNack (vcId, vc.nextExpectedSeq, sourceFep);
  NS_LOG_INFO ("[UEC-LLR] RX gap VC=" << static_cast<uint32_t> (vcId)
               << " got=" << seq
               << " expected=" << vc.nextExpectedSeq);
  return true;
}

UecLlrVcState
UecLlrManager::GetVcState (uint8_t vcId) const
{
  if (!ValidVc (vcId))
    {
      return UecLlrVcState ();
    }
  return m_vcs[vcId];
}

UecLlrStats
UecLlrManager::GetStatistics (void) const
{
  return m_stats;
}

void
UecLlrManager::ResetStatistics (void)
{
  m_stats = UecLlrStats ();
}

} // namespace ns3
