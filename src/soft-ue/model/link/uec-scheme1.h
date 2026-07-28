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
 * @file             uec-scheme1.h
 * @brief            Scheme 1: reserved per-port + shared pool CBFC buffer
 *
 * Ports keep a small reserved buffer; the remainder is a shared pool. Hot
 * ports (driven by upstream traffic) borrow from the shared pool until their
 * effective credit/buffer reaches 1 BDP, eliminating CBFC credit bubbles and
 * enabling line-rate lossless on those ports. Resource limits mean not all
 * ports can be line-rate simultaneously — unlike a static equal split which
 * typically yields zero line-rate ports when total/N < BDP.
 */

#ifndef UEC_SCHEME1_H
#define UEC_SCHEME1_H

#include "uec-cbfc-baseline.h"
#include "ns3/object.h"
#include "ns3/nstime.h"
#include "ns3/data-rate.h"
#include <cstdint>
#include <string>
#include <vector>

namespace ns3 {

/**
 * @struct Scheme1Allocation
 * @brief Buffer split for one shared-pool configuration
 */
struct Scheme1Allocation
{
  uint64_t totalBufferBytes;
  uint64_t sharedBufferBytes;
  uint64_t reservedTotalBytes;
  uint64_t reservedPerPortBytes;
  uint64_t bdpBytes;
  uint64_t grantPerHotPortBytes; ///< Taken from shared to reach 1 BDP
  uint64_t hotPortBufferBytes;   ///< reserved + grant (== BDP when fully funded)
  uint32_t hotLineRatePorts;     ///< Ports funded to a full BDP
  uint32_t coldPorts;
  uint32_t numPorts;
};

/**
 * @struct Scheme1SweepPoint
 * @brief One (shared MB → line-rate port count) measurement
 */
struct Scheme1SweepPoint
{
  uint64_t sharedBufferBytes;
  uint64_t reservedPerPortBytes;
  uint64_t bdpBytes;
  uint32_t lineRatePorts;
  uint32_t staticLineRatePorts; ///< Equal-split baseline at same total buffer
  double hotPortRatio;
  double coldPortRatio;
  double staticPortRatio;
  double hotGoodputBps;
  double coldGoodputBps;
};

/**
 * @class UecScheme1Allocator
 * @brief Compute reserved/shared grants from upstream hot-port demand
 */
class UecScheme1Allocator : public Object
{
public:
  static TypeId GetTypeId (void);

  UecScheme1Allocator ();
  virtual ~UecScheme1Allocator ();

  /**
   * @brief Allocate shared grants preferring hot ports until shared is exhausted
   * @param totalBufferBytes Total on-chip buffer
   * @param sharedBufferBytes Shared pool size (rest is equally reserved)
   * @param numPorts Switch port count
   * @param bdpBytes One BDP in bytes
   * @param hotDemandPorts Ports with upstream traffic requesting 1 BDP
   *        (capped by what shared can fund). Use numPorts for max demand.
   */
  Scheme1Allocation Allocate (uint64_t totalBufferBytes,
                              uint64_t sharedBufferBytes,
                              uint32_t numPorts,
                              uint64_t bdpBytes,
                              uint32_t hotDemandPorts) const;
};

/**
 * @class UecScheme1SwitchSim
 * @brief Scheme 1 switch evaluation via representative CBFC link sims
 *
 * Simulates one hot port (buffer≈1 BDP) and one cold port (reserved only),
 * plus the static equal-split baseline, then scales counts from the allocator.
 */
class UecScheme1SwitchSim : public Object
{
public:
  static TypeId GetTypeId (void);

  UecScheme1SwitchSim ();
  virtual ~UecScheme1SwitchSim ();

  void Configure (DataRate lineRatePerPort,
                  double distanceMeters,
                  uint32_t numPorts,
                  uint64_t totalBufferBytes,
                  uint32_t mtu,
                  Time samplePeriod,
                  Time simDuration,
                  double lineRateThreshold = 0.99,
                  double fiberMetersPerSecond = 2.0e8);

  /**
   * @brief Evaluate one shared-pool size under full hot-port demand
   */
  Scheme1SweepPoint EvaluateShared (uint64_t sharedBufferBytes);

  /**
   * @brief Sweep multiple shared sizes (bytes)
   */
  std::vector<Scheme1SweepPoint> SweepShared (const std::vector<uint64_t>& sharedBytesList);

  uint64_t GetBdpBytes (void) const;
  Time GetRtt (void) const;
  uint64_t GetTotalBufferBytes (void) const;
  uint32_t GetNumPorts (void) const;

  void WriteSweepCsv (const std::string& path,
                      const std::vector<Scheme1SweepPoint>& points) const;

protected:
  virtual void DoDispose (void) override;

private:
  double RunPortRatio (uint64_t bufferBytes);

  DataRate m_lineRate;
  double m_distanceMeters;
  uint32_t m_numPorts;
  uint64_t m_totalBufferBytes;
  uint64_t m_bdpBytes;
  Time m_rtt;
  uint32_t m_mtu;
  Time m_samplePeriod;
  Time m_simDuration;
  double m_lineRateThreshold;
  double m_fiberMps;

  Ptr<UecScheme1Allocator> m_allocator;
};

} // namespace ns3

#endif /* UEC_SCHEME1_H */
