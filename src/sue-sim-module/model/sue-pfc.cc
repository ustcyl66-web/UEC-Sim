/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "sue-pfc.h"
#include "ns3/log.h"
#include "ns3/simulator.h"

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("PfcManager");
NS_OBJECT_ENSURE_REGISTERED (PfcManager);

TypeId
PfcManager::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::PfcManager")
    .SetParent<Object> ()
    .SetGroupName ("PointToPointSue")
    .AddConstructor<PfcManager> ();
  return tid;
}

PfcManager::PfcManager ()
  : m_enabled (false),
    m_txPaused (false),
    m_pauseSent (false),
    m_ingressBytes (0),
    m_headroomBytes (65536),
    m_buffer (nullptr)
{
}

PfcManager::~PfcManager ()
{
}

void
PfcManager::SetEnabled (bool enabled)
{
  m_enabled = enabled;
}

bool
PfcManager::IsEnabled (void) const
{
  return m_enabled;
}

void
PfcManager::SetSharedBuffer (Ptr<SwitchSharedBuffer> buffer)
{
  m_buffer = buffer;
}

Ptr<SwitchSharedBuffer>
PfcManager::GetSharedBuffer (void) const
{
  return m_buffer;
}

void
PfcManager::SetHeadroomBytes (uint64_t bytes)
{
  m_headroomBytes = bytes == 0 ? 1 : bytes;
}

void
PfcManager::SetSendPauseCallback (std::function<void(bool)> cb)
{
  m_sendPause = cb;
}

bool
PfcManager::IsTxPaused (void) const
{
  return m_txPaused;
}

void
PfcManager::SetTxPaused (bool paused)
{
  m_txPaused = paused;
}

uint64_t
PfcManager::GetIngressBytes (void) const
{
  return m_ingressBytes;
}

uint64_t
PfcManager::GetXoffBytes (void) const
{
  uint64_t remaining = m_buffer ? m_buffer->GetRemaining () : m_headroomBytes;
  // Dynamic threshold with alpha = 1: a port may take half of remaining shared space.
  uint64_t dt = remaining / 2;
  return std::max (m_headroomBytes, dt);
}

uint64_t
PfcManager::GetXonBytes (void) const
{
  uint64_t xoff = GetXoffBytes ();
  if (xoff > m_headroomBytes)
    {
      return xoff - m_headroomBytes / 2;
    }
  return m_headroomBytes / 2;
}

bool
PfcManager::OnIngressEnqueue (uint32_t bytes)
{
  if (m_buffer && !m_buffer->TryOccupy (bytes))
    {
      return false;
    }
  m_ingressBytes += bytes;
  if (m_enabled)
    {
      MaybeSendPauseOrResume ();
    }
  return true;
}

void
PfcManager::OnIngressDequeue (uint32_t bytes)
{
  // Ingress occupancy drops when the packet is forwarded to an egress queue.
  // Shared buffer is released later, when the packet leaves the switch on TX complete.
  if (bytes > m_ingressBytes)
    {
      m_ingressBytes = 0;
    }
  else
    {
      m_ingressBytes -= bytes;
    }
  if (m_enabled)
    {
      MaybeSendPauseOrResume ();
    }
}

void
PfcManager::MaybeSendPauseOrResume (void)
{
  if (!m_sendPause)
    {
      return;
    }
  if (!m_pauseSent && m_ingressBytes >= GetXoffBytes ())
    {
      m_pauseSent = true;
      m_sendPause (true);
      NS_LOG_INFO ("PFC PAUSE ingress=" << m_ingressBytes << " xoff=" << GetXoffBytes ());
    }
  else if (m_pauseSent && m_ingressBytes <= GetXonBytes ())
    {
      m_pauseSent = false;
      m_sendPause (false);
      NS_LOG_INFO ("PFC RESUME ingress=" << m_ingressBytes << " xon=" << GetXonBytes ());
    }
}

} // namespace ns3
