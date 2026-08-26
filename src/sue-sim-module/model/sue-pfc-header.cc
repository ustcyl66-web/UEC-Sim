/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "sue-pfc-header.h"

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (SuePfcHeader);

TypeId
SuePfcHeader::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::SuePfcHeader")
    .SetParent<Header> ()
    .SetGroupName ("PointToPointSue")
    .AddConstructor<SuePfcHeader> ();
  return tid;
}

TypeId
SuePfcHeader::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}

SuePfcHeader::SuePfcHeader ()
  : m_paused (0),
    m_vcId (0)
{
}

SuePfcHeader::~SuePfcHeader ()
{
}

uint32_t
SuePfcHeader::GetSerializedSize (void) const
{
  return 2;
}

void
SuePfcHeader::Serialize (Buffer::Iterator start) const
{
  start.WriteU8 (m_paused);
  start.WriteU8 (m_vcId);
}

uint32_t
SuePfcHeader::Deserialize (Buffer::Iterator start)
{
  m_paused = start.ReadU8 ();
  m_vcId = start.ReadU8 ();
  return GetSerializedSize ();
}

void
SuePfcHeader::Print (std::ostream &os) const
{
  os << "PFC " << (m_paused ? "PAUSE" : "RESUME") << " VC=" << static_cast<uint32_t> (m_vcId);
}

void
SuePfcHeader::SetPaused (bool paused)
{
  m_paused = paused ? 1 : 0;
}

bool
SuePfcHeader::IsPaused (void) const
{
  return m_paused != 0;
}

void
SuePfcHeader::SetVcId (uint8_t vc)
{
  m_vcId = vc;
}

uint8_t
SuePfcHeader::GetVcId (void) const
{
  return m_vcId;
}

} // namespace ns3
