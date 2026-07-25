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
 * @file             uec-cbfc.h
 * @brief            UEC Credit-Based Flow Control (CBFC) manager
 *
 * Implements the UEC link-layer CBFC flow:
 * 1. Per-VC 20-bit circular counters track consumed (TX) and released (RX) credits
 * 2. Sender transmits only when available credits cover the packet
 * 3. Receiver returns credits after absorbing the packet into free buffer
 * 4. Credit update messages synchronize the remote view of counters
 *
 * Available credits on TX (modular):
 *   available = (remoteReleased - localConsumed) mod 2^20
 */

#ifndef UEC_CBFC_H
#define UEC_CBFC_H

#include "ns3/object.h"
#include "ns3/packet.h"
#include "ns3/nstime.h"
#include "ns3/traced-callback.h"
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <vector>

namespace ns3 {

class UecCbfcHeader;

/**
 * @brief 20-bit circular counter modulus used by UEC CBFC
 */
static const uint32_t UEC_CBFC_COUNTER_MOD = (1u << 20); // 2^20
static const uint32_t UEC_CBFC_COUNTER_MASK = UEC_CBFC_COUNTER_MOD - 1;

/**
 * @struct UecCbfcVcState
 * @brief Per-virtual-channel CBFC state
 */
struct UecCbfcVcState
{
  uint32_t localConsumed;   ///< TX: credits consumed by local transmitter
  uint32_t remoteReleased;  ///< TX view: credits released by remote receiver
  uint32_t localReleased;   ///< RX: credits released by local receiver
  uint32_t remoteConsumed;  ///< RX view: credits consumed by remote transmitter
  uint32_t pendingReturn;   ///< RX: credits accumulated awaiting batch update
  uint64_t packetsBlocked;  ///< Stats: sends blocked due to insufficient credits
  uint64_t packetsSent;     ///< Stats: data packets accepted for send
  uint64_t creditsReturned; ///< Stats: credits returned via updates
  uint64_t updatesSent;     ///< Stats: credit update messages sent
  uint64_t updatesReceived; ///< Stats: credit update messages received

  UecCbfcVcState ()
    : localConsumed (0),
      remoteReleased (0),
      localReleased (0),
      remoteConsumed (0),
      pendingReturn (0),
      packetsBlocked (0),
      packetsSent (0),
      creditsReturned (0),
      updatesSent (0),
      updatesReceived (0)
  {
  }
};

/**
 * @struct UecCbfcStats
 * @brief Aggregate CBFC statistics
 */
struct UecCbfcStats
{
  uint64_t packetsSent;
  uint64_t packetsBlocked;
  uint64_t creditsConsumed;
  uint64_t creditsReturned;
  uint64_t updatesSent;
  uint64_t updatesReceived;

  UecCbfcStats ()
    : packetsSent (0),
      packetsBlocked (0),
      creditsConsumed (0),
      creditsReturned (0),
      updatesSent (0),
      updatesReceived (0)
  {
  }
};

/**
 * @class UecCbfcManager
 * @brief Manages UEC CBFC credit state and the credit-update send path
 */
class UecCbfcManager : public Object
{
public:
  /**
   * @brief Callback used to inject a CBFC control packet onto the link
   * @param packet Control packet (already includes UecCbfcHeader)
   * @param destFep Destination fabric endpoint
   */
  typedef std::function<void (Ptr<Packet> packet, uint32_t destFep)> SendControlCallback;

  static TypeId GetTypeId (void);

  UecCbfcManager ();
  virtual ~UecCbfcManager ();

  /**
   * @brief Configure and initialize CBFC
   * @param numVcs Number of virtual channels
   * @param initialCredits Initial credits granted per VC (RX buffer units)
   * @param bytesPerCredit Bytes represented by one credit
   * @param creditBatchSize Minimum credits to accumulate before sending an update
   * @param enable Whether CBFC is enabled
   */
  void Initialize (uint8_t numVcs,
                   uint32_t initialCredits,
                   uint32_t bytesPerCredit,
                   uint32_t creditBatchSize,
                   bool enable);

  void SetEnabled (bool enable);
  bool IsEnabled (void) const;
  bool IsInitialized (void) const;

  uint8_t GetNumVcs (void) const;
  uint32_t GetInitialCredits (void) const;
  uint32_t GetBytesPerCredit (void) const;
  uint32_t GetCreditBatchSize (void) const;

  void SetSendControlCallback (SendControlCallback cb);
  void SetCreditGenerateDelay (Time delay);

  /**
   * @brief Map traffic class to a VC id
   */
  uint8_t MapTrafficClassToVc (uint8_t tc) const;

  /**
   * @brief Credits required for a packet of the given size
   */
  uint32_t CreditsForPacket (uint32_t packetSize) const;

  /**
   * @brief Available TX credits for a VC (circular difference)
   */
  uint32_t GetAvailableCredits (uint8_t vcId) const;

  /**
   * @brief Get a copy of per-VC state
   */
  UecCbfcVcState GetVcState (uint8_t vcId) const;

  /**
   * @brief Try to consume credits for a data packet on the TX path
   * @return true if credits were consumed and the packet may be sent
   */
  bool TryConsumeCredits (uint8_t vcId, uint32_t packetSize);

  /**
   * @brief On RX data receive: accumulate credits to return and possibly send update
   * @param peerFep Peer fabric endpoint that sent the data (credit update destination)
   * @param vcId Virtual channel
   * @param packetSize Received packet size
   */
  void OnDataReceived (uint32_t peerFep, uint8_t vcId, uint32_t packetSize);

  /**
   * @brief Handle an incoming CBFC control packet
   * @return true if the packet was a CBFC control message and was consumed
   */
  bool HandleControlPacket (Ptr<Packet> packet, uint32_t sourceFep);

  /**
   * @brief Force-send a credit update for a VC (used by tests / periodic sync)
   */
  void SendCreditUpdate (uint32_t peerFep, uint8_t vcId);

  /**
   * @brief Force-send a TX→RX consumed-counter sync
   */
  void SendConsumedSync (uint32_t peerFep, uint8_t vcId);

  UecCbfcStats GetStatistics (void) const;
  void ResetStatistics (void);

  /**
   * @brief Modular subtraction for 20-bit circular counters: (a - b) mod 2^20
   */
  static uint32_t CircularDiff (uint32_t a, uint32_t b);

  /**
   * @brief Advance a 20-bit circular counter by delta
   */
  static uint32_t CircularAdd (uint32_t value, uint32_t delta);

  TracedCallback<uint8_t, uint32_t, uint32_t> m_creditChangeTrace; ///< vc, available, consumedDelta
  TracedCallback<uint8_t, uint32_t> m_creditUpdateTrace;           ///< vc, counter

protected:
  virtual void DoDispose (void) override;

private:
  bool ValidVc (uint8_t vcId) const;
  void EnsureVc (uint8_t vcId);
  void MaybeSendCreditUpdate (uint32_t peerFep, uint8_t vcId);
  void DoSendControl (Ptr<Packet> packet, uint32_t destFep);

  bool m_initialized;
  bool m_enabled;
  uint8_t m_numVcs;
  uint32_t m_initialCredits;
  uint32_t m_bytesPerCredit;
  uint32_t m_creditBatchSize;
  Time m_creditGenerateDelay;
  SendControlCallback m_sendControl;
  std::vector<UecCbfcVcState> m_vcs;
  UecCbfcStats m_stats;
};

} // namespace ns3

#endif /* UEC_CBFC_H */
