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
 * @file             uec-llr.h
 * @brief            UEC Link-Level Retry (LLR) manager
 *
 * Implements the UEC link-layer LLR flow:
 * 1. TX stores sequenced frames in a per-VC replay buffer
 * 2. RX accepts in-order frames and ACKs; gaps trigger NACK
 * 3. Loss recovery uses go-back-N from the missing/timeout sequence
 * 4. Short per-VC retransmission timeout bounded by link RTT
 */

#ifndef UEC_LLR_H
#define UEC_LLR_H

#include "ns3/object.h"
#include "ns3/packet.h"
#include "ns3/nstime.h"
#include "ns3/event-id.h"
#include "ns3/traced-callback.h"
#include "uec-llr-header.h"
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

namespace ns3 {

/**
 * @struct UecLlrReplayEntry
 * @brief One framed packet stored in the TX replay buffer
 */
struct UecLlrReplayEntry
{
  Ptr<Packet> packet;   ///< Framed packet (includes UecLlrHeader)
  Time sendTime;        ///< Last (re)transmit time
  uint32_t sequence;    ///< LLR sequence number
  uint32_t destFep;     ///< Destination FEP for retransmission
  uint32_t srcFep;      ///< Source FEP
};

/**
 * @struct UecLlrVcState
 * @brief Per-VC LLR state
 */
struct UecLlrVcState
{
  uint32_t nextSendSeq;     ///< Next sequence to assign on TX
  uint32_t nextExpectedSeq; ///< Next sequence expected on RX
  uint32_t oldestUnacked;   ///< Oldest outstanding TX sequence
  uint32_t outstanding;     ///< Number of unacked frames in replay buffer
  bool resending;           ///< Currently in go-back-N retransmission
  EventId timeoutEvent;     ///< Pending retransmission timeout
  std::map<uint32_t, UecLlrReplayEntry> replay; ///< seq -> replay entry

  UecLlrVcState ()
    : nextSendSeq (0),
      nextExpectedSeq (0),
      oldestUnacked (0),
      outstanding (0),
      resending (false)
  {
  }
};

/**
 * @struct UecLlrStats
 * @brief Aggregate LLR statistics
 */
struct UecLlrStats
{
  uint64_t dataSent;
  uint64_t dataDelivered;
  uint64_t dataDroppedDuplicate;
  uint64_t dataDroppedGap;
  uint64_t acksSent;
  uint64_t nacksSent;
  uint64_t acksReceived;
  uint64_t nacksReceived;
  uint64_t retranmissions;
  uint64_t timeouts;
  uint64_t windowBlocks;

  UecLlrStats ()
    : dataSent (0),
      dataDelivered (0),
      dataDroppedDuplicate (0),
      dataDroppedGap (0),
      acksSent (0),
      nacksSent (0),
      acksReceived (0),
      nacksReceived (0),
      retranmissions (0),
      timeouts (0),
      windowBlocks (0)
  {
  }
};

/**
 * @class UecLlrManager
 * @brief Manages UEC LLR replay buffer, ACK/NACK, and go-back-N recovery
 */
class UecLlrManager : public Object
{
public:
  /**
   * @brief Send a framed data or control packet onto the link
   * @param packet Packet already including UecLlrHeader
   * @param destFep Destination FEP
   * @param srcFep Source FEP
   */
  typedef std::function<void (Ptr<Packet> packet, uint32_t destFep, uint32_t srcFep)> SendFrameCallback;

  /**
   * @brief Deliver an in-order data payload to the upper layer
   * @param packet Payload with LLR header removed
   * @param sourceFep Source FEP
   * @param destFep Destination FEP
   */
  typedef std::function<void (Ptr<Packet> packet, uint32_t sourceFep, uint32_t destFep)> DeliverCallback;

  static TypeId GetTypeId (void);

  UecLlrManager ();
  virtual ~UecLlrManager ();

  void Initialize (uint8_t numVcs,
                   uint32_t windowSize,
                   Time timeout,
                   bool enable);

  void SetEnabled (bool enable);
  bool IsEnabled (void) const;
  bool IsInitialized (void) const;

  uint8_t GetNumVcs (void) const;
  uint32_t GetWindowSize (void) const;
  Time GetTimeout (void) const;

  void SetSendFrameCallback (SendFrameCallback cb);
  void SetDeliverCallback (DeliverCallback cb);
  void SetLocalFep (uint32_t fep);

  uint8_t MapTrafficClassToVc (uint8_t tc) const;

  /**
   * @brief Try to send a data packet under LLR
   * @return true if accepted (sent or window allows), false if window full
   */
  bool TrySendData (Ptr<Packet> packet, uint8_t vcId, uint32_t srcFep, uint32_t destFep);

  /**
   * @brief Handle a received frame (data or ACK/NACK)
   * @return true if the packet was consumed as an LLR frame
   */
  bool HandleReceivedFrame (Ptr<Packet> packet, uint32_t sourceFep, uint32_t destFep);

  UecLlrVcState GetVcState (uint8_t vcId) const;
  UecLlrStats GetStatistics (void) const;
  void ResetStatistics (void);

  /**
   * @brief Force a go-back-N retransmission from a sequence (tests / NACK path)
   */
  void StartGoBackN (uint8_t vcId, uint32_t fromSeq);

  TracedCallback<uint8_t, uint32_t> m_ackTrace;    ///< vc, seq
  TracedCallback<uint8_t, uint32_t> m_nackTrace;   ///< vc, seq
  TracedCallback<uint8_t, uint32_t> m_retransmitTrace; ///< vc, seq

protected:
  virtual void DoDispose (void) override;

private:
  bool ValidVc (uint8_t vcId) const;
  void EnsureTimeout (uint8_t vcId);
  void OnTimeout (uint8_t vcId);
  void SendAck (uint8_t vcId, uint32_t seq, uint32_t peerFep);
  void SendNack (uint8_t vcId, uint32_t seq, uint32_t peerFep);
  void ProcessAck (uint8_t vcId, uint32_t seq);
  void ProcessNack (uint8_t vcId, uint32_t seq);
  void RetransmitFrom (uint8_t vcId, uint32_t fromSeq);
  Ptr<Packet> BuildControlPacket (uint8_t vcId, UecLlrMsgType type, uint32_t seq) const;

  bool m_initialized;
  bool m_enabled;
  uint8_t m_numVcs;
  uint32_t m_windowSize;
  Time m_timeout;
  uint32_t m_localFep;
  SendFrameCallback m_sendFrame;
  DeliverCallback m_deliver;
  std::vector<UecLlrVcState> m_vcs;
  UecLlrStats m_stats;
};

} // namespace ns3

#endif /* UEC_LLR_H */
