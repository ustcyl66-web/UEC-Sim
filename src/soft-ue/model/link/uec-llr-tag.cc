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

#include "uec-llr-tag.h"

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (UecLlrControlTag);

TypeId
UecLlrControlTag::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecLlrControlTag")
    .SetParent<Tag> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecLlrControlTag> ()
  ;
  return tid;
}

TypeId
UecLlrControlTag::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}

UecLlrControlTag::UecLlrControlTag ()
  : m_vcId (0)
{
}

uint32_t
UecLlrControlTag::GetSerializedSize (void) const
{
  return 1;
}

void
UecLlrControlTag::Serialize (TagBuffer i) const
{
  i.WriteU8 (m_vcId);
}

void
UecLlrControlTag::Deserialize (TagBuffer i)
{
  m_vcId = i.ReadU8 ();
}

void
UecLlrControlTag::Print (std::ostream& os) const
{
  os << "UecLlrControlTag(vc=" << static_cast<uint32_t> (m_vcId) << ")";
}

void
UecLlrControlTag::SetVcId (uint8_t vcId)
{
  m_vcId = vcId;
}

uint8_t
UecLlrControlTag::GetVcId (void) const
{
  return m_vcId;
}

} // namespace ns3
