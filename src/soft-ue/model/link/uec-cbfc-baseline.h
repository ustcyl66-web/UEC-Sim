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
 * @file             uec-cbfc-baseline.h
 * @brief            Baseline CBFC with fixed equal per-port buffer allocation
 *
 * Models a multi-port switch that statically divides a shared on-chip buffer
 * equally across ports and runs classic CBFC on each port. Because CBFC needs
 * about one BDP of buffer/credit per port to sustain line-rate, equal split of
 * a small pool over many long-reach high-speed ports leaves every port below
 * one BDP — zero ports achieve line-rate.
 */

#ifndef UEC_CBFC_BASELINE_H
#define UEC_CBFC_BASELINE_H

#include "ns3/object.h"
#include "ns3/nstime.h"
#include "ns3/data-rate.h"
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace ns3 {

/**
 * @enum CbfcBaselineFrameKind
 */
enum class CbfcBaselineFrameKind : uint8_t
{
  DATA = 0,
  CREDIT = 1,
};

/**
 * @struct CbfcBaselineFrame
 */
struct CbfcBaselineFrame
{
  CbfcBaselineFrameKind kind;
  uint32_t size; ///< payload bytes (DATA) or credit units (CREDIT)
};

/**
 * @struct CbfcBaselinePortStats
 */
struct CbfcBaselinePortStats
{
  uint64_t bytesSent;
  uint64_t bytesDelivered;
  uint64_t bytesDropped;
  uint64_t creditSends;
  uint64_t creditReturns;
  uint64_t windowBlocks;

  CbfcBaselinePortStats ()
    : bytesSent (0),
      bytesDelivered (0),
      bytesDropped (0),
      creditSends (0),
      creditReturns (0),
      windowBlocks (0)
  {
  }
};

/**
 * @struct CbfcBaselineSample
 */
struct CbfcBaselineSample
{
  double timeSec;
  double goodputBps;
  double lineRateRatio;
  uint32_t rxOccupancy;
  uint32_t availableCredits;
};

/**
 * @struct CbfcBaselinePortResult
 */
struct CbfcBaselinePortResult
{
  uint32_t portId;
  uint64_t bufferBytes;
  uint64_t bdpBytes;
  double lineRateRatio;
  double goodputBps;
  bool achievesLineRate;
  uint64_t drops;
};

/**
 * @struct CbfcBaselineSwitchResult
 */
struct CbfcBaselineSwitchResult
{
  uint32_t numPorts;
  uint64_t totalBufferBytes;
  uint64_t perPortBufferBytes;
  uint64_t bdpBytes;
  uint32_t lineRatePortCount;
  double perPortGoodputBps;
  double aggregateGoodputBps;
  double perPortLineRateBps;
  double aggregateLineRateBps;
  double perPortRatio;
  std::vector<CbfcBaselinePortResult> ports;
};

/**
 * @class UecCbfcBaselineEndpoint
 * @brief One CBFC endpoint with a fixed credit/buffer budget (bytes)
 */
class UecCbfcBaselineEndpoint : public Object
{
public:
  static TypeId GetTypeId (void);

  UecCbfcBaselineEndpoint ();
  virtual ~UecCbfcBaselineEndpoint ();

  void Configure (uint64_t bufferBytes, uint32_t bytesPerCredit);
  void Reset (void);

  uint64_t GetBufferBytes (void) const;
  uint32_t GetCreditBudget (void) const;
  uint32_t GetAvailableCredits (void) const;
  uint32_t GetRxOccupancy (void) const;
  CbfcBaselinePortStats GetStats (void) const;

  bool TrySendData (uint32_t payloadSize, CbfcBaselineFrame& out);
  bool ReceiveData (const CbfcBaselineFrame& data);
  void ReceiveControl (const CbfcBaselineFrame& ctrl);
  uint32_t Drain (uint32_t maxBytes, std::vector<CbfcBaselineFrame>& creditOut);
  void NoteWireSend (const CbfcBaselineFrame& frame);

protected:
  virtual void DoDispose (void) override;

private:
  uint32_t CreditsForBytes (uint32_t bytes) const;

  uint64_t m_bufferBytes;
  uint32_t m_bytesPerCredit;
  uint32_t m_creditBudget;
  uint32_t m_availableCredits;
  uint32_t m_rxOccupancyBytes;
  std::deque<uint32_t> m_rxChunks;
  CbfcBaselinePortStats m_stats;
};

/**
 * @class UecCbfcBaselineLinkSim
 * @brief Single-port CBFC link sim used as the representative under full load
 */
class UecCbfcBaselineLinkSim : public Object
{
public:
  static TypeId GetTypeId (void);

  UecCbfcBaselineLinkSim ();
  virtual ~UecCbfcBaselineLinkSim ();

  void Configure (DataRate lineRate,
                  Time rtt,
                  uint64_t bufferBytes,
                  uint32_t mtu,
                  Time samplePeriod,
                  Time simDuration);

  void Run (void);

  CbfcBaselinePortStats GetTxStats (void) const;
  CbfcBaselinePortStats GetRxStats (void) const;
  const std::vector<CbfcBaselineSample>& GetSamples (void) const;
  double GetFinalLineRateRatio (void) const;
  double GetFinalGoodputBps (void) const;
  double GetLineRateBps (void) const;
  uint64_t GetBdpBytes (void) const;
  uint64_t GetBufferBytes (void) const;
  void WriteCsv (const std::string& path) const;

protected:
  virtual void DoDispose (void) override;

private:
  void TryOfferOnce (void);
  void StartOffer (void);
  void OfferTick (void);
  void OnWireArrive (CbfcBaselineFrame frame);
  void OnCtrlArrive (CbfcBaselineFrame frame);
  void DrainTick (void);
  void SampleTick (void);
  void ScheduleWire (const CbfcBaselineFrame& frame);
  void ScheduleCtrl (const CbfcBaselineFrame& frame);

  DataRate m_lineRate;
  DataRate m_drainRate;
  Time m_rtt;
  Time m_oneWay;
  uint32_t m_mtu;
  uint64_t m_bdpBytes;
  uint64_t m_bufferBytes;
  Time m_samplePeriod;
  Time m_simDuration;
  Time m_offerInterval;
  Time m_nextTxTime;

  Ptr<UecCbfcBaselineEndpoint> m_tx;
  Ptr<UecCbfcBaselineEndpoint> m_rx;

  uint64_t m_deliveredAtStart;
  std::vector<CbfcBaselineSample> m_samples;
  double m_drainBudgetBytes;
};

/**
 * @class UecCbfcBaselineSwitchSim
 * @brief Multi-port switch with fixed equal buffer allocation + CBFC baseline
 *
 * Under symmetric full load every port is identical, so one representative
 * CBFC link is simulated with buffer = totalBuffer / numPorts and the result
 * is replicated across all ports for aggregate metrics and plots.
 */
class UecCbfcBaselineSwitchSim : public Object
{
public:
  static TypeId GetTypeId (void);

  UecCbfcBaselineSwitchSim ();
  virtual ~UecCbfcBaselineSwitchSim ();

  /**
   * @param lineRatePerPort Per-port line rate (e.g. 400Gbps)
   * @param distanceMeters  Fiber distance between peers (one-way path)
   * @param numPorts        Switch port count
   * @param totalBufferBytes Shared on-chip buffer pool size
   * @param lineRateThreshold Ratio threshold to count as "achieves line-rate"
   */
  void Configure (DataRate lineRatePerPort,
                  double distanceMeters,
                  uint32_t numPorts,
                  uint64_t totalBufferBytes,
                  uint32_t mtu,
                  Time samplePeriod,
                  Time simDuration,
                  double lineRateThreshold = 0.99,
                  double fiberMetersPerSecond = 2.0e8);

  CbfcBaselineSwitchResult Run (void);

  uint64_t GetPerPortBufferBytes (void) const;
  uint64_t GetBdpBytes (void) const;
  Time GetRtt (void) const;

  void WritePortCsv (const std::string& path, const CbfcBaselineSwitchResult& result) const;
  void WriteTimeCsv (const std::string& path) const;

protected:
  virtual void DoDispose (void) override;

private:
  DataRate m_lineRate;
  double m_distanceMeters;
  uint32_t m_numPorts;
  uint64_t m_totalBufferBytes;
  uint64_t m_perPortBufferBytes;
  uint64_t m_bdpBytes;
  Time m_rtt;
  uint32_t m_mtu;
  Time m_samplePeriod;
  Time m_simDuration;
  double m_lineRateThreshold;
  double m_fiberMps;

  Ptr<UecCbfcBaselineLinkSim> m_repLink;
  std::vector<CbfcBaselineSample> m_samples;
};

} // namespace ns3

#endif /* UEC_CBFC_BASELINE_H */
