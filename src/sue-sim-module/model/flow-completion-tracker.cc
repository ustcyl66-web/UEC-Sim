/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "flow-completion-tracker.h"
#include "ns3/log.h"
#include <iostream>
#include <iomanip>

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (FctTag);

TypeId
FctTag::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::FctTag")
    .SetParent<Tag> ()
    .AddConstructor<FctTag> ();
  return tid;
}

TypeId
FctTag::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}

uint32_t
FctTag::GetSerializedSize (void) const
{
  return 16;
}

void
FctTag::Serialize (TagBuffer buf) const
{
  buf.WriteU64 (m_timestamp.GetNanoSeconds ());
  buf.WriteU32 (m_srcXpu);
  buf.WriteU32 (m_dstXpu);
}

void
FctTag::Deserialize (TagBuffer buf)
{
  m_timestamp = NanoSeconds (buf.ReadU64 ());
  m_srcXpu = buf.ReadU32 ();
  m_dstXpu = buf.ReadU32 ();
}

void
FctTag::Print (std::ostream &os) const
{
  os << "fct-ts=" << m_timestamp.GetNanoSeconds () << "ns src=" << m_srcXpu
     << " dst=" << m_dstXpu;
}

FctTag::FctTag ()
  : m_timestamp (Seconds (0)),
    m_srcXpu (0),
    m_dstXpu (0)
{
}

FctTag::FctTag (Time t, uint32_t srcXpu, uint32_t dstXpu)
  : m_timestamp (t),
    m_srcXpu (srcXpu),
    m_dstXpu (dstXpu)
{
}

void
FctTag::SetTimestamp (Time t)
{
  m_timestamp = t;
}

Time
FctTag::GetTimestamp (void) const
{
  return m_timestamp;
}

void
FctTag::SetSrcXpu (uint32_t src)
{
  m_srcXpu = src;
}

uint32_t
FctTag::GetSrcXpu (void) const
{
  return m_srcXpu;
}

void
FctTag::SetDstXpu (uint32_t dst)
{
  m_dstXpu = dst;
}

uint32_t
FctTag::GetDstXpu (void) const
{
  return m_dstXpu;
}

FlowCompletionTracker&
FlowCompletionTracker::Get (void)
{
  static FlowCompletionTracker instance;
  return instance;
}

FlowCompletionTracker::FlowCompletionTracker ()
{
  Reset ();
}

void
FlowCompletionTracker::Reset (void)
{
  m_flows.clear ();
  m_generated = 0;
  m_completed = 0;
  m_flowCount = 0;
  m_flowsCompleted = 0;
  m_maxFctNs = 0.0;
  m_sumFctNs = 0.0;
  m_dirty = true;
}

void
FlowCompletionTracker::RecordGenerated (uint32_t srcXpu, uint32_t dstXpu,
                                        uint32_t bytes, Time now)
{
  FlowState& st = m_flows[std::make_pair (srcXpu, dstXpu)];
  if (st.generatedBytes == 0 || now < st.start)
    {
      st.start = now;
    }
  st.generatedBytes += bytes;
  m_generated++;
  m_dirty = true;
}

void
FlowCompletionTracker::RecordReceived (uint32_t srcXpu, uint32_t dstXpu,
                                       uint32_t bytes, Time now)
{
  FlowState& st = m_flows[std::make_pair (srcXpu, dstXpu)];
  st.receivedBytes += bytes;
  if (now > st.lastRecv)
    {
      st.lastRecv = now;
    }
  m_dirty = true;
}

void
FlowCompletionTracker::Recompute (void) const
{
  if (!m_dirty)
    {
      return;
    }
  m_flowCount = m_flows.size ();
  m_flowsCompleted = 0;
  m_completed = 0;
  m_maxFctNs = 0.0;
  m_sumFctNs = 0.0;
  for (const auto& kv : m_flows)
    {
      const FlowState& st = kv.second;
      if (st.generatedBytes == 0 || st.receivedBytes < st.generatedBytes)
        {
          continue;
        }
      m_flowsCompleted++;
      m_completed++;
      double ns = (st.lastRecv - st.start).GetNanoSeconds ();
      if (ns < 0)
        {
          ns = 0;
        }
      m_sumFctNs += ns;
      if (ns > m_maxFctNs)
        {
          m_maxFctNs = ns;
        }
    }
  m_dirty = false;
}

uint64_t
FlowCompletionTracker::GetGenerated (void) const
{
  return m_generated;
}

uint64_t
FlowCompletionTracker::GetCompleted (void) const
{
  Recompute ();
  return m_completed;
}

uint64_t
FlowCompletionTracker::GetFlowCount (void) const
{
  Recompute ();
  return m_flowCount;
}

uint64_t
FlowCompletionTracker::GetFlowsCompleted (void) const
{
  Recompute ();
  return m_flowsCompleted;
}

double
FlowCompletionTracker::GetMaxFctNs (void) const
{
  Recompute ();
  return m_maxFctNs;
}

double
FlowCompletionTracker::GetAvgFctNs (void) const
{
  Recompute ();
  if (m_flowsCompleted == 0)
    {
      return 0.0;
    }
  return m_sumFctNs / static_cast<double> (m_flowsCompleted);
}

void
FlowCompletionTracker::Print (const std::string& label) const
{
  Recompute ();
  uint64_t genBytes = 0;
  uint64_t recvBytes = 0;
  for (const auto& kv : m_flows)
    {
      genBytes += kv.second.generatedBytes;
      recvBytes += kv.second.receivedBytes;
    }
  std::cout << "=== Flow Completion Time (" << label << ") ===" << std::endl;
  std::cout << "  Aggregation: all messages from one src host to one dst host = one flow" << std::endl;
  std::cout << "  Messages generated: " << m_generated << std::endl;
  std::cout << "  Flows (src-dst pairs): " << m_flowCount << std::endl;
  std::cout << "  Flows completed: " << m_flowsCompleted << std::endl;
  std::cout << "  Bytes generated: " << genBytes << "  received: " << recvBytes << std::endl;
  std::cout << std::fixed << std::setprecision (3);
  std::cout << "  Max FCT: " << (m_maxFctNs / 1000.0) << " us ("
            << m_maxFctNs << " ns)" << std::endl;
  std::cout << "  Avg FCT: " << (GetAvgFctNs () / 1000.0) << " us" << std::endl;
}

} // namespace ns3
