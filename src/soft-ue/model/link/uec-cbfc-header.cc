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

#include "uec-cbfc-header.h"

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (UecCbfcHeader);

TypeId
UecCbfcHeader::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecCbfcHeader")
    .SetParent<Header> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecCbfcHeader> ()
  ;
  return tid;
}

TypeId
UecCbfcHeader::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}

UecCbfcHeader::UecCbfcHeader ()
  : m_vcId (0),
    m_msgType (static_cast<uint8_t> (UecCbfcMsgType::CREDIT_UPDATE_RX_TO_TX)),
    m_creditCounter (0)
{
}

UecCbfcHeader::~UecCbfcHeader ()
{
}

uint32_t
UecCbfcHeader::GetSerializedSize (void) const
{
  // vc(1) + type(1) + counter(3 bytes for 20-bit) = 5 bytes (compact control message)
  return 5;
}

void
UecCbfcHeader::Serialize (Buffer::Iterator start) const
{
  start.WriteU8 (m_vcId);
  start.WriteU8 (m_msgType);
  // Pack 20-bit counter into 3 bytes (big-endian, high nibble unused)
  uint32_t c = m_creditCounter & 0xFFFFF;
  start.WriteU8 (static_cast<uint8_t> ((c >> 16) & 0x0F));
  start.WriteU8 (static_cast<uint8_t> ((c >> 8) & 0xFF));
  start.WriteU8 (static_cast<uint8_t> (c & 0xFF));
}

uint32_t
UecCbfcHeader::Deserialize (Buffer::Iterator start)
{
  m_vcId = start.ReadU8 ();
  m_msgType = start.ReadU8 ();
  uint32_t b0 = start.ReadU8 () & 0x0F;
  uint32_t b1 = start.ReadU8 ();
  uint32_t b2 = start.ReadU8 ();
  m_creditCounter = ((b0 << 16) | (b1 << 8) | b2) & 0xFFFFF;
  return GetSerializedSize ();
}

void
UecCbfcHeader::Print (std::ostream& os) const
{
  os << "UEC-CBFC vc=" << static_cast<uint32_t> (m_vcId)
     << " type=" << static_cast<uint32_t> (m_msgType)
     << " counter=" << m_creditCounter;
}

void
UecCbfcHeader::SetVcId (uint8_t vcId)
{
  m_vcId = vcId;
}

uint8_t
UecCbfcHeader::GetVcId (void) const
{
  return m_vcId;
}

void
UecCbfcHeader::SetMsgType (UecCbfcMsgType type)
{
  m_msgType = static_cast<uint8_t> (type);
}

UecCbfcMsgType
UecCbfcHeader::GetMsgType (void) const
{
  return static_cast<UecCbfcMsgType> (m_msgType);
}

void
UecCbfcHeader::SetCreditCounter (uint32_t value)
{
  m_creditCounter = value & 0xFFFFF;
}

uint32_t
UecCbfcHeader::GetCreditCounter (void) const
{
  return m_creditCounter & 0xFFFFF;
}

} // namespace ns3
