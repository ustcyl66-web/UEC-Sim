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

#include "uec-llr-header.h"

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (UecLlrHeader);

TypeId
UecLlrHeader::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecLlrHeader")
    .SetParent<Header> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecLlrHeader> ()
  ;
  return tid;
}

TypeId
UecLlrHeader::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}

UecLlrHeader::UecLlrHeader ()
  : m_vcId (0),
    m_msgType (static_cast<uint8_t> (UecLlrMsgType::DATA)),
    m_sequence (0)
{
}

UecLlrHeader::~UecLlrHeader ()
{
}

uint32_t
UecLlrHeader::GetSerializedSize (void) const
{
  // vc(1) + type(1) + seq(4) = 6 bytes (models compact LLR control/data preamble)
  return 6;
}

void
UecLlrHeader::Serialize (Buffer::Iterator start) const
{
  start.WriteU8 (m_vcId);
  start.WriteU8 (m_msgType);
  start.WriteHtonU32 (m_sequence);
}

uint32_t
UecLlrHeader::Deserialize (Buffer::Iterator start)
{
  m_vcId = start.ReadU8 ();
  m_msgType = start.ReadU8 ();
  m_sequence = start.ReadNtohU32 ();
  return GetSerializedSize ();
}

void
UecLlrHeader::Print (std::ostream& os) const
{
  os << "UEC-LLR vc=" << static_cast<uint32_t> (m_vcId)
     << " type=" << static_cast<uint32_t> (m_msgType)
     << " seq=" << m_sequence;
}

void
UecLlrHeader::SetVcId (uint8_t vcId)
{
  m_vcId = vcId;
}

uint8_t
UecLlrHeader::GetVcId (void) const
{
  return m_vcId;
}

void
UecLlrHeader::SetMsgType (UecLlrMsgType type)
{
  m_msgType = static_cast<uint8_t> (type);
}

UecLlrMsgType
UecLlrHeader::GetMsgType (void) const
{
  return static_cast<UecLlrMsgType> (m_msgType);
}

void
UecLlrHeader::SetSequence (uint32_t seq)
{
  m_sequence = seq;
}

uint32_t
UecLlrHeader::GetSequence (void) const
{
  return m_sequence;
}

} // namespace ns3
