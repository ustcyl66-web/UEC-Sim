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
 * @file             uec-cbfc-header.h
 * @brief            UEC Credit-Based Flow Control (CBFC) header
 *
 * Models the UEC link-layer CBFC credit update message. UEC uses:
 * - High-frequency RX→TX updates (Control Ordered Set style)
 * - Lower-frequency TX→RX sync updates
 *
 * This header carries VC id, message type, and a 20-bit circular credit
 * counter value used to synchronize consumed/released credits.
 */

#ifndef UEC_CBFC_HEADER_H
#define UEC_CBFC_HEADER_H

#include "ns3/header.h"

namespace ns3 {

/**
 * @enum UecCbfcMsgType
 * @brief CBFC credit update message types
 */
enum class UecCbfcMsgType : uint8_t
{
  CREDIT_UPDATE_RX_TO_TX = 0, ///< Receiver advertises released credits to transmitter
  CREDIT_SYNC_TX_TO_RX = 1,    ///< Transmitter syncs consumed counter to receiver
};

/**
 * @class UecCbfcHeader
 * @brief Header for UEC CBFC credit update / sync messages
 */
class UecCbfcHeader : public Header
{
public:
  UecCbfcHeader ();
  virtual ~UecCbfcHeader ();

  static TypeId GetTypeId (void);
  virtual TypeId GetInstanceTypeId (void) const override;

  virtual void Print (std::ostream& os) const override;
  virtual uint32_t GetSerializedSize (void) const override;
  virtual void Serialize (Buffer::Iterator start) const override;
  virtual uint32_t Deserialize (Buffer::Iterator start) override;

  void SetVcId (uint8_t vcId);
  uint8_t GetVcId (void) const;

  void SetMsgType (UecCbfcMsgType type);
  UecCbfcMsgType GetMsgType (void) const;

  /**
   * @brief Set 20-bit circular credit counter value
   * @param value Counter (masked to 20 bits)
   */
  void SetCreditCounter (uint32_t value);
  uint32_t GetCreditCounter (void) const;

  /**
   * @brief Magic ethertype-like marker used when demuxing CBFC control packets
   *        on SoftUeChannel (not a real Ethernet ethertype).
   */
  static const uint16_t PROT_UEC_CBFC = 0xCBFC;

private:
  uint8_t m_vcId;          ///< Virtual channel id
  uint8_t m_msgType;       ///< UecCbfcMsgType
  uint32_t m_creditCounter; ///< 20-bit circular counter
};

} // namespace ns3

#endif /* UEC_CBFC_HEADER_H */
