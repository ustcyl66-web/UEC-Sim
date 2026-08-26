/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "switch-shared-buffer.h"
#include "ns3/log.h"
#include "ns3/uinteger.h"

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("SwitchSharedBuffer");
NS_OBJECT_ENSURE_REGISTERED (SwitchSharedBuffer);

TypeId
SwitchSharedBuffer::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::SwitchSharedBuffer")
    .SetParent<Object> ()
    .SetGroupName ("SueSim")
    .AddConstructor<SwitchSharedBuffer> ();
  return tid;
}

SwitchSharedBuffer::SwitchSharedBuffer ()
  : m_capacity (0),
    m_used (0),
    m_highWatermark (0)
{
}

SwitchSharedBuffer::~SwitchSharedBuffer ()
{
}

void
SwitchSharedBuffer::SetCapacity (uint64_t bytes)
{
  m_capacity = bytes;
}

uint64_t
SwitchSharedBuffer::GetCapacity (void) const
{
  return m_capacity;
}

uint64_t
SwitchSharedBuffer::GetUsed (void) const
{
  return m_used;
}

uint64_t
SwitchSharedBuffer::GetRemaining (void) const
{
  return (m_used < m_capacity) ? (m_capacity - m_used) : 0;
}

uint64_t
SwitchSharedBuffer::GetHighWatermark (void) const
{
  return m_highWatermark;
}

bool
SwitchSharedBuffer::TryOccupy (uint32_t bytes)
{
  if (m_capacity > 0 && m_used + bytes > m_capacity)
    {
      NS_LOG_WARN ("Shared buffer overflow: used=" << m_used
                   << " bytes=" << bytes << " cap=" << m_capacity);
      return false;
    }
  m_used += bytes;
  if (m_used > m_highWatermark)
    {
      m_highWatermark = m_used;
    }
  return true;
}

void
SwitchSharedBuffer::Release (uint32_t bytes)
{
  if (bytes > m_used)
    {
      m_used = 0;
      return;
    }
  m_used -= bytes;
}

} // namespace ns3
