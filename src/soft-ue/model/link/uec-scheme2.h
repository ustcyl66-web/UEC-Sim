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
 * @file             uec-scheme2.h
 * @brief            Scheme 2: CBFC (0.8 BDP) + LLR speculative (0.2 BDP)
 *
 * Cuts RX CBFC buffer from 1 BDP to 0.8 BDP by letting the upstream LLR
 * replay buffer cover the remaining 0.2 BDP headroom as speculative credit.
 * Combined 0.8 credit + 0.2 speculative yields 1 BDP in-flight for line-rate
 * when the path is not congested; under drain=0.8C, effective goodput falls
 * to ~0.8 line-rate with zero loss (bounce + replay).
 */

#ifndef UEC_SCHEME2_H
#define UEC_SCHEME2_H

#include "ns3/object.h"
#include "ns3/nstime.h"
#include "ns3/data-rate.h"
#include "ns3/traced-callback.h"
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace ns3 {

/**
 * @enum Scheme2FrameKind
 */
enum class Scheme2FrameKind : uint8_t
{
  DATA = 0,
  ACK = 1,
  NACK = 2,
  CREDIT = 3,
  RESUME = 4,
};

/**
 * @struct Scheme2Frame
 * @brief One link frame for Scheme 2
 */
struct Scheme2Frame
{
  Scheme2FrameKind kind;
  uint32_t seq;
  uint32_t size;          ///< Payload bytes (DATA) or credit units (CREDIT)
  bool speculative;       ///< DATA sent using speculative quota
  uint64_t id;            ///< Unique first-send id (dedupe / goodput)
};

/**
 * @struct Scheme2ReplayEntry
 */
struct Scheme2ReplayEntry
{
  Scheme2Frame frame;
  Time sendTime;
  bool bounced;           ///< Was NACKed / awaiting resume replay
};

/**
 * @struct Scheme2Stats
 */
struct Scheme2Stats
{
  uint64_t bytesSentFirst;       ///< First-copy DATA bytes offered to wire
  uint64_t bytesRetransmitted;   ///< Replay DATA bytes
  uint64_t bytesDeliveredUnique; ///< Unique payload delivered to sink
  uint64_t bytesDropped;         ///< True drops (should stay 0)
  uint64_t creditSends;
  uint64_t speculativeSends;
  uint64_t acks;
  uint64_t nacks;
  uint64_t resumes;
  uint64_t creditReturns;
  uint64_t windowBlocks;
  uint64_t bounceEvents;

  Scheme2Stats ()
    : bytesSentFirst (0),
      bytesRetransmitted (0),
      bytesDeliveredUnique (0),
      bytesDropped (0),
      creditSends (0),
      speculativeSends (0),
      acks (0),
      nacks (0),
      resumes (0),
      creditReturns (0),
      windowBlocks (0),
      bounceEvents (0)
  {
  }
};

/**
 * @struct Scheme2Sample
 * @brief Time-series sample for plotting
 */
struct Scheme2Sample
{
  double timeSec;
  double goodputBps;       ///< Unique delivered bits / elapsed
  double lineRateRatio;    ///< goodput / C
  uint32_t rxOccupancy;
  uint32_t availableCredits;
  uint32_t speculativeUsed;
  uint32_t replayOccupancy;
  uint64_t nacks;
  uint64_t retranBytes;
};

/**
 * @class UecScheme2Endpoint
 * @brief One side of a Scheme 2 CBFC+LLR link (TX+RX state for one direction)
 *
 * For the verification scenarios we model a unidirectional data path
 * A→B with reverse ACK/NACK/CREDIT/RESUME control.
 */
class UecScheme2Endpoint : public Object
{
public:
  static TypeId GetTypeId (void);

  UecScheme2Endpoint ();
  virtual ~UecScheme2Endpoint ();

  /**
   * @brief Configure BDP-derived budgets
   * @param bdpBytes Bandwidth-delay product in bytes
   * @param realCreditFrac Fraction of BDP for real RX buffer/credit (0.8)
   * @param speculativeFrac Fraction of BDP for speculative quota (0.2)
   * @param replayFrac Fraction of BDP for replay capacity (>= 1.0)
   * @param bytesPerCredit Credit unit size
   * @param bounceTimeout Extended timeout while frames are bounced
   */
  void Configure (uint32_t bdpBytes,
                  double realCreditFrac,
                  double speculativeFrac,
                  double replayFrac,
                  uint32_t bytesPerCredit,
                  Time bounceTimeout);

  void Reset (void);

  uint32_t GetRealCreditBudget (void) const;
  uint32_t GetSpeculativeBudget (void) const;
  uint32_t GetReplayCapacity (void) const;
  uint32_t GetAvailableCredits (void) const;
  uint32_t GetSpeculativeUsed (void) const;
  uint32_t GetRxOccupancy (void) const;
  uint32_t GetReplayOccupancy (void) const;
  bool IsBounceMode (void) const;
  Scheme2Stats GetStats (void) const;

  /**
   * @brief TX: try to admit a new DATA frame of payloadSize bytes
   * @return true if a DATA frame was produced into \p out
   */
  bool TrySendData (uint32_t payloadSize, Scheme2Frame& out);

  /**
   * @brief TX: produce next go-back-N replay frame after resume (if any)
   */
  bool TryReplayNext (Scheme2Frame& out);

  /**
   * @brief RX: handle incoming DATA; may emit ACK/NACK into \p ctrlOut
   * @return true if unique payload was delivered to the sink
   */
  bool ReceiveData (const Scheme2Frame& data, std::vector<Scheme2Frame>& ctrlOut);

  /**
   * @brief TX: handle reverse control (ACK/NACK/CREDIT/RESUME)
   */
  void ReceiveControl (const Scheme2Frame& ctrl);

  /**
   * @brief RX drain: free up to maxBytes from RX buffer, emit CREDIT returns
   * @return bytes actually drained
   */
  uint32_t Drain (uint32_t maxBytes, std::vector<Scheme2Frame>& creditOut);

  /**
   * @brief RX: check hysteresis and possibly emit RESUME
   */
  bool MaybeResume (uint32_t resumeThresholdBytes, Scheme2Frame& resumeOut);

  /**
   * @brief Mark that a DATA frame was actually put on the wire (stats)
   */
  void NoteWireSend (const Scheme2Frame& frame, bool isRetransmit);

protected:
  virtual void DoDispose (void) override;

private:
  uint32_t CreditsForBytes (uint32_t bytes) const;
  uint32_t BytesForCredits (uint32_t credits) const;
  void ReleaseReplayUpTo (uint32_t ackSeq);
  void EnterBounce (uint32_t fromSeq);

  uint32_t m_bdpBytes;
  uint32_t m_bytesPerCredit;
  uint32_t m_realCreditBudget;     ///< credits (== RX buffer in credit units)
  uint32_t m_speculativeBudget;    ///< credits
  uint32_t m_replayCapacityBytes;
  Time m_bounceTimeout;

  // TX state
  uint32_t m_availableCredits;
  uint32_t m_speculativeUsed;
  uint32_t m_nextSendSeq;
  bool m_bounceMode;
  uint32_t m_bounceFromSeq;
  uint32_t m_replayCursor;         ///< next seq to replay after resume
  bool m_replaying;
  std::map<uint32_t, Scheme2ReplayEntry> m_replay;
  uint64_t m_nextId;

  // RX state
  uint32_t m_rxOccupancyBytes;
  uint32_t m_nextExpectedSeq;
  bool m_rxBounceActive;           ///< continuously NACK until resume
  uint32_t m_resumeThreshold;
  std::deque<uint32_t> m_rxBufferChunks; ///< queued accepted payload sizes
  std::map<uint64_t, bool> m_deliveredIds;

  Scheme2Stats m_stats;
};

/**
 * @class UecScheme2LinkSim
 * @brief Discrete-event unidirectional Scheme 2 link for throughput experiments
 *
 * Offers traffic at lineRate, one-way delay = rtt/2, RX drainRate configurable.
 * Records time-series samples and final stats for line-rate vs congestion cases.
 */
class UecScheme2LinkSim : public Object
{
public:
  static TypeId GetTypeId (void);

  UecScheme2LinkSim ();
  virtual ~UecScheme2LinkSim ();

  void Configure (DataRate lineRate,
                  Time rtt,
                  DataRate drainRate,
                  uint32_t mtu,
                  double realCreditFrac,
                  double speculativeFrac,
                  double replayFrac,
                  Time samplePeriod,
                  Time simDuration);

  void Run (void);

  Scheme2Stats GetTxStats (void) const;
  Scheme2Stats GetRxStats (void) const;
  const std::vector<Scheme2Sample>& GetSamples (void) const;
  double GetFinalLineRateRatio (void) const;
  double GetLineRateBps (void) const;
  uint32_t GetBdpBytes (void) const;

  /**
   * @brief Write CSV time-series for plotting
   */
  void WriteCsv (const std::string& path) const;

protected:
  virtual void DoDispose (void) override;

private:
  void StartOffer (void);
  void OfferTick (void);
  void OnWireArrive (Scheme2Frame frame);
  void OnCtrlArrive (Scheme2Frame frame);
  void DrainTick (void);
  void SampleTick (void);
  void ScheduleWire (const Scheme2Frame& frame, bool isRetransmit);
  void ScheduleCtrl (const Scheme2Frame& frame);

  DataRate m_lineRate;
  DataRate m_drainRate;
  Time m_rtt;
  Time m_oneWay;
  uint32_t m_mtu;
  uint32_t m_bdpBytes;
  Time m_samplePeriod;
  Time m_simDuration;
  Time m_offerInterval;

  Ptr<UecScheme2Endpoint> m_tx;
  Ptr<UecScheme2Endpoint> m_rx;

  uint64_t m_uniqueDeliveredAtStart;
  std::vector<Scheme2Sample> m_samples;
  bool m_running;
  double m_drainBudgetBytes; ///< Accumulated drain allowance across ticks
};

} // namespace ns3

#endif /* UEC_SCHEME2_H */
