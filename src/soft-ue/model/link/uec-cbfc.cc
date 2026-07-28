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

#include "uec-cbfc.h"
#include "uec-cbfc-header.h"
#include "uec-cbfc-tag.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include "ns3/uinteger.h"
#include "ns3/boolean.h"

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("UecCbfcManager");
NS_OBJECT_ENSURE_REGISTERED (UecCbfcManager);

TypeId
UecCbfcManager::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecCbfcManager")
    .SetParent<Object> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecCbfcManager> ()
    .AddAttribute ("NumVcs",
                   "Number of virtual channels",
                   UintegerValue (4),
                   MakeUintegerAccessor (&UecCbfcManager::m_numVcs),
                   MakeUintegerChecker<uint8_t> (1, 16))
    .AddAttribute ("InitialCredits",
                   "Initial credits granted per VC",
                   UintegerValue (64),
                   MakeUintegerAccessor (&UecCbfcManager::m_initialCredits),
                   MakeUintegerChecker<uint32_t> (1))
    .AddAttribute ("BytesPerCredit",
                   "Bytes covered by a single credit unit",
                   UintegerValue (64),
                   MakeUintegerAccessor (&UecCbfcManager::m_bytesPerCredit),
                   MakeUintegerChecker<uint32_t> (1))
    .AddAttribute ("CreditBatchSize",
                   "Minimum credits to accumulate before sending an RX→TX update",
                   UintegerValue (1),
                   MakeUintegerAccessor (&UecCbfcManager::m_creditBatchSize),
                   MakeUintegerChecker<uint32_t> (1))
    .AddAttribute ("EnableCbfc",
                   "Enable UEC CBFC",
                   BooleanValue (false),
                   MakeBooleanAccessor (&UecCbfcManager::m_enabled),
                   MakeBooleanChecker ())
    .AddTraceSource ("CreditChange",
                     "Fired when TX credits are consumed or updated",
                     MakeTraceSourceAccessor (&UecCbfcManager::m_creditChangeTrace),
                     "ns3::UecCbfcManager::CreditChangeTracedCallback")
    .AddTraceSource ("CreditUpdate",
                     "Fired when a credit update message is sent",
                     MakeTraceSourceAccessor (&UecCbfcManager::m_creditUpdateTrace),
                     "ns3::UecCbfcManager::CreditUpdateTracedCallback")
  ;
  return tid;
}

UecCbfcManager::UecCbfcManager ()
  : m_initialized (false),
    m_enabled (false),
    m_numVcs (4),
    m_initialCredits (64),
    m_bytesPerCredit (64),
    m_creditBatchSize (1),
    m_creditGenerateDelay (NanoSeconds (0))
{
  NS_LOG_FUNCTION (this);
}

UecCbfcManager::~UecCbfcManager ()
{
  NS_LOG_FUNCTION (this);
}

void
UecCbfcManager::DoDispose (void)
{
  NS_LOG_FUNCTION (this);
  m_sendControl = SendControlCallback ();
  m_vcs.clear ();
  Object::DoDispose ();
}

void
UecCbfcManager::Initialize (uint8_t numVcs,
                            uint32_t initialCredits,
                            uint32_t bytesPerCredit,
                            uint32_t creditBatchSize,
                            bool enable)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (numVcs) << initialCredits
                   << bytesPerCredit << creditBatchSize << enable);

  m_numVcs = numVcs;
  m_initialCredits = initialCredits;
  m_bytesPerCredit = bytesPerCredit;
  m_creditBatchSize = creditBatchSize;
  m_enabled = enable;

  m_vcs.assign (m_numVcs, UecCbfcVcState ());
  for (uint8_t vc = 0; vc < m_numVcs; ++vc)
    {
      // At link bring-up the receiver grants initialCredits by advertising
      // a released counter of initialCredits while consumed starts at 0.
      m_vcs[vc].remoteReleased = initialCredits & UEC_CBFC_COUNTER_MASK;
      m_vcs[vc].localReleased = initialCredits & UEC_CBFC_COUNTER_MASK;
      m_vcs[vc].localConsumed = 0;
      m_vcs[vc].remoteConsumed = 0;
      m_vcs[vc].pendingReturn = 0;
    }

  m_initialized = true;
  ResetStatistics ();

  NS_LOG_INFO ("[UEC-CBFC] Initialized: VCs=" << static_cast<uint32_t> (m_numVcs)
               << " initialCredits=" << m_initialCredits
               << " bytesPerCredit=" << m_bytesPerCredit
               << " batch=" << m_creditBatchSize
               << " enabled=" << (m_enabled ? "true" : "false"));
}

void
UecCbfcManager::SetEnabled (bool enable)
{
  m_enabled = enable;
}

bool
UecCbfcManager::IsEnabled (void) const
{
  return m_enabled;
}

bool
UecCbfcManager::IsInitialized (void) const
{
  return m_initialized;
}

uint8_t
UecCbfcManager::GetNumVcs (void) const
{
  return m_numVcs;
}

uint32_t
UecCbfcManager::GetInitialCredits (void) const
{
  return m_initialCredits;
}

uint32_t
UecCbfcManager::GetBytesPerCredit (void) const
{
  return m_bytesPerCredit;
}

uint32_t
UecCbfcManager::GetCreditBatchSize (void) const
{
  return m_creditBatchSize;
}

void
UecCbfcManager::SetSendControlCallback (SendControlCallback cb)
{
  m_sendControl = cb;
}

void
UecCbfcManager::SetCreditGenerateDelay (Time delay)
{
  m_creditGenerateDelay = delay;
}

uint8_t
UecCbfcManager::MapTrafficClassToVc (uint8_t tc) const
{
  if (m_numVcs == 0)
    {
      return 0;
    }
  return static_cast<uint8_t> (tc % m_numVcs);
}

uint32_t
UecCbfcManager::CreditsForPacket (uint32_t packetSize) const
{
  if (packetSize == 0)
    {
      return 1;
    }
  // Round up: ceil(size / bytesPerCredit)
  return (packetSize + m_bytesPerCredit - 1) / m_bytesPerCredit;
}

uint32_t
UecCbfcManager::CircularDiff (uint32_t a, uint32_t b)
{
  return (a - b) & UEC_CBFC_COUNTER_MASK;
}

uint32_t
UecCbfcManager::CircularAdd (uint32_t value, uint32_t delta)
{
  return (value + delta) & UEC_CBFC_COUNTER_MASK;
}

bool
UecCbfcManager::ValidVc (uint8_t vcId) const
{
  return m_initialized && vcId < m_numVcs;
}

void
UecCbfcManager::EnsureVc (uint8_t vcId)
{
  NS_ASSERT (ValidVc (vcId));
}

uint32_t
UecCbfcManager::GetAvailableCredits (uint8_t vcId) const
{
  if (!ValidVc (vcId))
    {
      return 0;
    }
  // available = (remoteReleased - localConsumed) mod 2^20
  return CircularDiff (m_vcs[vcId].remoteReleased, m_vcs[vcId].localConsumed);
}

UecCbfcVcState
UecCbfcManager::GetVcState (uint8_t vcId) const
{
  if (!ValidVc (vcId))
    {
      return UecCbfcVcState ();
    }
  return m_vcs[vcId];
}

bool
UecCbfcManager::TryConsumeCredits (uint8_t vcId, uint32_t packetSize)
{
  NS_LOG_FUNCTION (this << static_cast<uint32_t> (vcId) << packetSize);

  if (!m_enabled)
    {
      return true; // CBFC off: always allow
    }
  if (!ValidVc (vcId))
    {
      NS_LOG_WARN ("[UEC-CBFC] Invalid VC " << static_cast<uint32_t> (vcId));
      return false;
    }

  uint32_t need = CreditsForPacket (packetSize);
  uint32_t avail = GetAvailableCredits (vcId);
  if (avail < need)
    {
      m_vcs[vcId].packetsBlocked++;
      m_stats.packetsBlocked++;
      NS_LOG_INFO ("[UEC-CBFC] TX blocked VC=" << static_cast<uint32_t> (vcId)
                   << " need=" << need << " avail=" << avail
                   << " size=" << packetSize);
      return false;
    }

  m_vcs[vcId].localConsumed = CircularAdd (m_vcs[vcId].localConsumed, need);
  m_vcs[vcId].packetsSent++;
  m_stats.packetsSent++;
  m_stats.creditsConsumed += need;

  uint32_t newAvail = GetAvailableCredits (vcId);
  m_creditChangeTrace (vcId, newAvail, need);

  NS_LOG_INFO ("[UEC-CBFC] TX consume VC=" << static_cast<uint32_t> (vcId)
               << " credits=" << need << " remaining=" << newAvail
               << " consumedCtr=" << m_vcs[vcId].localConsumed);
  return true;
}

void
UecCbfcManager::OnDataReceived (uint32_t peerFep, uint8_t vcId, uint32_t packetSize)
{
  NS_LOG_FUNCTION (this << peerFep << static_cast<uint32_t> (vcId) << packetSize);

  if (!m_enabled || !ValidVc (vcId))
    {
      return;
    }

  uint32_t credits = CreditsForPacket (packetSize);
  // Free RX buffer → advance local released counter and stage a credit return
  m_vcs[vcId].localReleased = CircularAdd (m_vcs[vcId].localReleased, credits);
  m_vcs[vcId].pendingReturn += credits;
  m_vcs[vcId].creditsReturned += credits;
  m_stats.creditsReturned += credits;

  NS_LOG_INFO ("[UEC-CBFC] RX free VC=" << static_cast<uint32_t> (vcId)
               << " credits=" << credits
               << " releasedCtr=" << m_vcs[vcId].localReleased
               << " pendingReturn=" << m_vcs[vcId].pendingReturn);

  MaybeSendCreditUpdate (peerFep, vcId);
}

void
UecCbfcManager::MaybeSendCreditUpdate (uint32_t peerFep, uint8_t vcId)
{
  if (!ValidVc (vcId))
    {
      return;
    }
  if (m_vcs[vcId].pendingReturn < m_creditBatchSize)
    {
      NS_LOG_LOGIC ("[UEC-CBFC] Waiting for batch: pending="
                    << m_vcs[vcId].pendingReturn
                    << " batch=" << m_creditBatchSize);
      return;
    }
  SendCreditUpdate (peerFep, vcId);
}

void
UecCbfcManager::SendCreditUpdate (uint32_t peerFep, uint8_t vcId)
{
  NS_LOG_FUNCTION (this << peerFep << static_cast<uint32_t> (vcId));

  if (!m_enabled || !ValidVc (vcId))
    {
      return;
    }
  if (!m_sendControl)
    {
      NS_LOG_WARN ("[UEC-CBFC] No send-control callback; credit update dropped");
      return;
    }

  UecCbfcHeader hdr;
  hdr.SetVcId (vcId);
  hdr.SetMsgType (UecCbfcMsgType::CREDIT_UPDATE_RX_TO_TX);
  hdr.SetCreditCounter (m_vcs[vcId].localReleased);

  Ptr<Packet> pkt = Create<Packet> ();
  pkt->AddHeader (hdr);
  UecCbfcControlTag tag;
  tag.SetVcId (vcId);
  pkt->AddPacketTag (tag);

  m_vcs[vcId].pendingReturn = 0;
  m_vcs[vcId].updatesSent++;
  m_stats.updatesSent++;
  m_creditUpdateTrace (vcId, m_vcs[vcId].localReleased);

  NS_LOG_INFO ("[UEC-CBFC] Send RX→TX update VC=" << static_cast<uint32_t> (vcId)
               << " releasedCtr=" << m_vcs[vcId].localReleased
               << " to FEP " << peerFep);

  if (m_creditGenerateDelay.IsZero ())
    {
      DoSendControl (pkt, peerFep);
    }
  else
    {
      Simulator::Schedule (m_creditGenerateDelay,
                           &UecCbfcManager::DoSendControl,
                           this,
                           pkt,
                           peerFep);
    }
}

void
UecCbfcManager::SendConsumedSync (uint32_t peerFep, uint8_t vcId)
{
  NS_LOG_FUNCTION (this << peerFep << static_cast<uint32_t> (vcId));

  if (!m_enabled || !ValidVc (vcId) || !m_sendControl)
    {
      return;
    }

  UecCbfcHeader hdr;
  hdr.SetVcId (vcId);
  hdr.SetMsgType (UecCbfcMsgType::CREDIT_SYNC_TX_TO_RX);
  hdr.SetCreditCounter (m_vcs[vcId].localConsumed);

  Ptr<Packet> pkt = Create<Packet> ();
  pkt->AddHeader (hdr);
  UecCbfcControlTag tag;
  tag.SetVcId (vcId);
  pkt->AddPacketTag (tag);

  m_vcs[vcId].updatesSent++;
  m_stats.updatesSent++;

  NS_LOG_INFO ("[UEC-CBFC] Send TX→RX sync VC=" << static_cast<uint32_t> (vcId)
               << " consumedCtr=" << m_vcs[vcId].localConsumed
               << " to FEP " << peerFep);

  DoSendControl (pkt, peerFep);
}

void
UecCbfcManager::DoSendControl (Ptr<Packet> packet, uint32_t destFep)
{
  NS_LOG_FUNCTION (this << packet << destFep);
  if (m_sendControl)
    {
      m_sendControl (packet, destFep);
    }
}

bool
UecCbfcManager::HandleControlPacket (Ptr<Packet> packet, uint32_t sourceFep)
{
  NS_LOG_FUNCTION (this << packet << sourceFep);

  if (!m_enabled || !packet)
    {
      return false;
    }

  UecCbfcControlTag tag;
  if (!packet->PeekPacketTag (tag))
    {
      return false; // Not a CBFC control packet
    }

  UecCbfcHeader hdr;
  packet->RemoveHeader (hdr);
  packet->RemovePacketTag (tag);

  uint8_t vcId = hdr.GetVcId ();
  if (!ValidVc (vcId))
    {
      NS_LOG_WARN ("[UEC-CBFC] Control packet with invalid VC "
                   << static_cast<uint32_t> (vcId));
      return true; // Consumed as control, but ignored
    }

  UecCbfcMsgType type = hdr.GetMsgType ();
  m_vcs[vcId].updatesReceived++;
  m_stats.updatesReceived++;

  if (type == UecCbfcMsgType::CREDIT_UPDATE_RX_TO_TX)
    {
      uint32_t oldAvail = GetAvailableCredits (vcId);
      m_vcs[vcId].remoteReleased = hdr.GetCreditCounter ();
      uint32_t newAvail = GetAvailableCredits (vcId);
      m_creditChangeTrace (vcId, newAvail, 0);

      NS_LOG_INFO ("[UEC-CBFC] RX→TX update received from FEP " << sourceFep
                   << " VC=" << static_cast<uint32_t> (vcId)
                   << " remoteReleased=" << m_vcs[vcId].remoteReleased
                   << " avail " << oldAvail << " -> " << newAvail);
    }
  else if (type == UecCbfcMsgType::CREDIT_SYNC_TX_TO_RX)
    {
      m_vcs[vcId].remoteConsumed = hdr.GetCreditCounter ();
      NS_LOG_INFO ("[UEC-CBFC] TX→RX sync received from FEP " << sourceFep
                   << " VC=" << static_cast<uint32_t> (vcId)
                   << " remoteConsumed=" << m_vcs[vcId].remoteConsumed);
    }
  else
    {
      NS_LOG_WARN ("[UEC-CBFC] Unknown control message type "
                   << static_cast<uint32_t> (hdr.GetMsgType ()));
    }

  return true;
}

UecCbfcStats
UecCbfcManager::GetStatistics (void) const
{
  return m_stats;
}

void
UecCbfcManager::ResetStatistics (void)
{
  m_stats = UecCbfcStats ();
  for (auto& vc : m_vcs)
    {
      vc.packetsBlocked = 0;
      vc.packetsSent = 0;
      vc.creditsReturned = 0;
      vc.updatesSent = 0;
      vc.updatesReceived = 0;
    }
}

} // namespace ns3
