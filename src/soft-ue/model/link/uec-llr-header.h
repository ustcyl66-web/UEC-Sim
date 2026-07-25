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
 * @file             uec-llr-header.h
 * @brief            UEC Link-Level Retry (LLR) header
 *
 * Models sequence-numbered LLR data frames and ACK/NACK control messages
 * used by Ultra Ethernet link-level reliability (go-back-N + short timeout).
 */

#ifndef UEC_LLR_HEADER_H
#define UEC_LLR_HEADER_H

#include "ns3/header.h"

namespace ns3 {

/**
 * @enum UecLlrMsgType
 * @brief LLR message types
 */
enum class UecLlrMsgType : uint8_t
{
  DATA = 0, ///< Sequenced data frame (replay-buffered at TX)
  ACK = 1,  ///< Cumulative ACK of sequence
  NACK = 2, ///< NACK requesting go-back-N from sequence
};

/**
 * @class UecLlrHeader
 * @brief Header carrying VC, message type, and LLR sequence number
 */
class UecLlrHeader : public Header
{
public:
  UecLlrHeader ();
  virtual ~UecLlrHeader ();

  static TypeId GetTypeId (void);
  virtual TypeId GetInstanceTypeId (void) const override;
  virtual void Print (std::ostream& os) const override;
  virtual uint32_t GetSerializedSize (void) const override;
  virtual void Serialize (Buffer::Iterator start) const override;
  virtual uint32_t Deserialize (Buffer::Iterator start) override;

  void SetVcId (uint8_t vcId);
  uint8_t GetVcId (void) const;

  void SetMsgType (UecLlrMsgType type);
  UecLlrMsgType GetMsgType (void) const;

  void SetSequence (uint32_t seq);
  uint32_t GetSequence (void) const;

private:
  uint8_t m_vcId;
  uint8_t m_msgType;
  uint32_t m_sequence;
};

} // namespace ns3

#endif /* UEC_LLR_HEADER_H */
