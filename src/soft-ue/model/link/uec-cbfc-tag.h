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
 * @file             uec-cbfc-tag.h
 * @brief            Tag marking UEC CBFC control packets on SoftUeChannel
 */

#ifndef UEC_CBFC_TAG_H
#define UEC_CBFC_TAG_H

#include "ns3/tag.h"

namespace ns3 {

/**
 * @class UecCbfcControlTag
 * @brief Marks a packet as a UEC CBFC credit-update / sync control message
 */
class UecCbfcControlTag : public Tag
{
public:
  static TypeId GetTypeId (void);
  virtual TypeId GetInstanceTypeId (void) const override;
  virtual uint32_t GetSerializedSize (void) const override;
  virtual void Serialize (TagBuffer i) const override;
  virtual void Deserialize (TagBuffer i) override;
  virtual void Print (std::ostream& os) const override;

  UecCbfcControlTag ();

  void SetVcId (uint8_t vcId);
  uint8_t GetVcId (void) const;

private:
  uint8_t m_vcId;
};

} // namespace ns3

#endif /* UEC_CBFC_TAG_H */
