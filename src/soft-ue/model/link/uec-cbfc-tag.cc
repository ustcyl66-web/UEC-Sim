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

#include "uec-cbfc-tag.h"

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (UecCbfcControlTag);

TypeId
UecCbfcControlTag::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::UecCbfcControlTag")
    .SetParent<Tag> ()
    .SetGroupName ("Soft-Ue")
    .AddConstructor<UecCbfcControlTag> ()
  ;
  return tid;
}

TypeId
UecCbfcControlTag::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}

UecCbfcControlTag::UecCbfcControlTag ()
  : m_vcId (0)
{
}

uint32_t
UecCbfcControlTag::GetSerializedSize (void) const
{
  return 1;
}

void
UecCbfcControlTag::Serialize (TagBuffer i) const
{
  i.WriteU8 (m_vcId);
}

void
UecCbfcControlTag::Deserialize (TagBuffer i)
{
  m_vcId = i.ReadU8 ();
}

void
UecCbfcControlTag::Print (std::ostream& os) const
{
  os << "UecCbfcControlTag(vc=" << static_cast<uint32_t> (m_vcId) << ")";
}

void
UecCbfcControlTag::SetVcId (uint8_t vcId)
{
  m_vcId = vcId;
}

uint8_t
UecCbfcControlTag::GetVcId (void) const
{
  return m_vcId;
}

} // namespace ns3
