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
 * @file             uec-scheme3.h
 * @brief            Scheme 3: CBFC + fused L1(RX CBFC)/L2(TX LLR) buffer
 *
 * Baseline: UEC CBFC on, LLR retry off. Cross-chip TX LLR buffer (0.2 BDP)
 * and RX CBFC buffer (0.8 BDP) are logically fused into one 1 BDP pool:
 *   - L1 = RX CBFC buffer (0.8 BDP)
 *   - L2 = TX LLR buffer reused as overflow (0.2 BDP)
 * When L1 occupancy exceeds a high watermark, spill L1→L2; when L1 falls
 * below a low watermark, fill L2→L1. CBFC credits track free space across
 * the fused pool (L1+L2), so both non-congested and congested (temporary
 * drain slowdown that engages L2, then recover) achieve ~1.0 line-rate with
 * zero true drops.
 */

#ifndef UEC_SCHEME3_H
#define UEC_SCHEME3_H

#include "ns3/object.h"
#include "ns3/nstime.h"
#include "ns3/data-rate.h"
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace ns3 {

/**
 * @enum Scheme3FrameKind
 */
enum class Scheme3FrameKind : uint8_t
{
  DATA = 0,
  CREDIT = 1,
};

/**
 * @struct Scheme3Frame
 */
struct Scheme3Frame
{
  Scheme3FrameKind kind;
  uint32_t seq;
  uint32_t size;   ///< Payload bytes (DATA) or credit units (CREDIT)
  uint64_t id;     ///< Unique first-send id (goodput dedupe)
};

/**
 * @struct Scheme3Stats
 */
struct Scheme3Stats
{
  uint64_t bytesSentFirst;
  uint64_t bytesDeliveredUnique;
  uint64_t bytesDropped;
  uint64_t creditSends;
  uint64_t creditReturns;
  uint64_t windowBlocks;
  uint64_t spillEvents;
  uint64_t spillBytes;
  uint64_t fillEvents;
  uint64_t fillBytes;
  uint64_t peakL1Occupancy;
  uint64_t peakL2Occupancy;
  uint64_t peakFusedOccupancy;

  Scheme3Stats ()
    : bytesSentFirst (0),
      bytesDeliveredUnique (0),
      bytesDropped (0),
      creditSends (0),
      creditReturns (0),
      windowBlocks (0),
      spillEvents (0),
      spillBytes (0),
      fillEvents (0),
      fillBytes (0),
      peakL1Occupancy (0),
      peakL2Occupancy (0),
      peakFusedOccupancy (0)
  {
  }
};

/**
 * @struct Scheme3Sample
 */
struct Scheme3Sample
{
  double timeSec;
  double goodputBps;
  double lineRateRatio;
  uint32_t l1Occupancy;
  uint32_t l2Occupancy;
  uint32_t fusedOccupancy;
  uint32_t availableCredits;
  uint64_t spillBytes;
  uint64_t fillBytes;
  uint64_t drops;
};

/**
 * @class UecScheme3Endpoint
 * @brief One side of a Scheme 3 fused L1/L2 + CBFC link
 *
 * Unidirectional data A→B with reverse CREDIT control. LLR retry is off;
 * the TX-side LLR buffer is modeled as L2 overflow storage in the fused pool.
 */
class UecScheme3Endpoint : public Object
{
public:
  static TypeId GetTypeId (void);

  UecScheme3Endpoint ();
  virtual ~UecScheme3Endpoint ();

  /**
   * @brief Configure BDP-derived L1/L2 budgets and spill/fill watermarks
   * @param bdpBytes Bandwidth-delay product in bytes
   * @param l1Frac Fraction of BDP for L1 / RX CBFC (0.8)
   * @param l2Frac Fraction of BDP for L2 / TX LLR overflow (0.2)
   * @param highWatermarkFrac Spill when L1 occupancy > this × L1 capacity
   * @param lowWatermarkFrac Fill when L1 occupancy < this × L1 capacity
   * @param bytesPerCredit Credit unit size
   */
  void Configure (uint32_t bdpBytes,
                  double l1Frac,
                  double l2Frac,
                  double highWatermarkFrac,
                  double lowWatermarkFrac,
                  uint32_t bytesPerCredit);

  void Reset (void);

  uint32_t GetL1Capacity (void) const;
  uint32_t GetL2Capacity (void) const;
  uint32_t GetFusedCapacity (void) const;
  uint32_t GetL1Occupancy (void) const;
  uint32_t GetL2Occupancy (void) const;
  uint32_t GetFusedOccupancy (void) const;
  uint32_t GetAvailableCredits (void) const;
  uint32_t GetCreditBudget (void) const;
  Scheme3Stats GetStats (void) const;

  /**
   * @brief TX: admit a new DATA frame if fused credits allow
   */
  bool TrySendData (uint32_t payloadSize, Scheme3Frame& out);

  /**
   * @brief RX: accept DATA into L1 (or drop if fused full — should not happen
   *        under correct CBFC). Emits nothing on the wire except via Drain credits.
   * @return true if unique payload was accepted into the fused pool
   */
  bool ReceiveData (const Scheme3Frame& data);

  /**
   * @brief TX: handle reverse CREDIT
   */
  void ReceiveControl (const Scheme3Frame& ctrl);

  /**
   * @brief RX: drain up to maxBytes from L1 to sink, emit CREDIT returns
   */
  uint32_t Drain (uint32_t maxBytes, std::vector<Scheme3Frame>& creditOut);

  /**
   * @brief RX: spill L1→L2 / fill L2→L1 according to watermarks
   */
  void Rebalance (void);

  void NoteWireSend (const Scheme3Frame& frame);

protected:
  virtual void DoDispose (void) override;

private:
  uint32_t CreditsForBytes (uint32_t bytes) const;
  void UpdatePeaks (void);
  void SpillToL2 (void);
  void FillFromL2 (void);

  uint32_t m_bdpBytes;
  uint32_t m_bytesPerCredit;
  uint32_t m_l1CapacityBytes;
  uint32_t m_l2CapacityBytes;
  uint32_t m_highWatermarkBytes;
  uint32_t m_lowWatermarkBytes;
  uint32_t m_creditBudget;       ///< credits for fused L1+L2 free space

  // TX
  uint32_t m_availableCredits;
  uint32_t m_nextSendSeq;
  uint64_t m_nextId;

  // RX fused buffers
  uint32_t m_l1OccupancyBytes;
  uint32_t m_l2OccupancyBytes;
  std::deque<uint32_t> m_l1Chunks;
  std::deque<uint32_t> m_l2Chunks;
  std::map<uint64_t, bool> m_deliveredIds;

  Scheme3Stats m_stats;
};

/**
 * @class UecScheme3LinkSim
 * @brief Discrete-event Scheme 3 link with optional temporary congestion window
 *
 * Offers at lineRate. Drain defaults to drainRate; between congestStart and
 * congestEnd, drain switches to congestDrainRate to force L1→L2 spill, then
 * recovers so steady-state goodput returns to line-rate.
 */
class UecScheme3LinkSim : public Object
{
public:
  static TypeId GetTypeId (void);

  UecScheme3LinkSim ();
  virtual ~UecScheme3LinkSim ();

  void Configure (DataRate lineRate,
                  Time rtt,
                  DataRate drainRate,
                  uint32_t mtu,
                  double l1Frac,
                  double l2Frac,
                  double highWatermarkFrac,
                  double lowWatermarkFrac,
                  Time samplePeriod,
                  Time simDuration,
                  DataRate congestDrainRate = DataRate ("0bps"),
                  Time congestStart = Seconds (0),
                  Time congestEnd = Seconds (0));

  void Run (void);

  Scheme3Stats GetTxStats (void) const;
  Scheme3Stats GetRxStats (void) const;
  const std::vector<Scheme3Sample>& GetSamples (void) const;
  double GetFinalLineRateRatio (void) const;
  double GetLineRateBps (void) const;
  uint32_t GetBdpBytes (void) const;
  void WriteCsv (const std::string& path) const;

protected:
  virtual void DoDispose (void) override;

private:
  DataRate CurrentDrainRate (void) const;
  void StartOffer (void);
  void OfferTick (void);
  void OnWireArrive (Scheme3Frame frame);
  void OnCtrlArrive (Scheme3Frame frame);
  void DrainTick (void);
  void SampleTick (void);
  void ScheduleWire (const Scheme3Frame& frame);
  void ScheduleCtrl (const Scheme3Frame& frame);

  DataRate m_lineRate;
  DataRate m_drainRate;
  DataRate m_congestDrainRate;
  Time m_congestStart;
  Time m_congestEnd;
  Time m_rtt;
  Time m_oneWay;
  uint32_t m_mtu;
  uint32_t m_bdpBytes;
  Time m_samplePeriod;
  Time m_simDuration;
  Time m_offerInterval;

  Ptr<UecScheme3Endpoint> m_tx;
  Ptr<UecScheme3Endpoint> m_rx;

  void TryOfferOnce (void);

  uint64_t m_uniqueDeliveredAtStart;
  std::vector<Scheme3Sample> m_samples;
  bool m_running;
  double m_drainBudgetBytes;
  Time m_nextTxTime; ///< Serialization gate so opportunistic credit-driven sends stay ≤ C
};

} // namespace ns3

#endif /* UEC_SCHEME3_H */
