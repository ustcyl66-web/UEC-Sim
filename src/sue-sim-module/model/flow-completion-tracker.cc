/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "flow-completion-tracker.h"
#include "ns3/log.h"
#include <iostream>
#include <iomanip>
#include <algorithm>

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
  return 8;
}

void
FctTag::Serialize (TagBuffer buf) const
{
  buf.WriteU64 (m_timestamp.GetNanoSeconds ());
}

void
FctTag::Deserialize (TagBuffer buf)
{
  m_timestamp = NanoSeconds (buf.ReadU64 ());
}

void
FctTag::Print (std::ostream &os) const
{
  os << "fct-ts=" << m_timestamp.GetNanoSeconds () << "ns";
}

FctTag::FctTag ()
  : m_timestamp (Seconds (0))
{
}

FctTag::FctTag (Time t)
  : m_timestamp (t)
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
  m_generated = 0;
  m_completed = 0;
  m_maxFctNs = 0.0;
  m_sumFctNs = 0.0;
}

void
FlowCompletionTracker::RecordGenerated (void)
{
  m_generated++;
}

void
FlowCompletionTracker::RecordCompleted (Time fct)
{
  double ns = fct.GetNanoSeconds ();
  if (ns < 0)
    {
      ns = 0;
    }
  m_completed++;
  m_sumFctNs += ns;
  if (ns > m_maxFctNs)
    {
      m_maxFctNs = ns;
    }
}

uint64_t
FlowCompletionTracker::GetGenerated (void) const
{
  return m_generated;
}

uint64_t
FlowCompletionTracker::GetCompleted (void) const
{
  return m_completed;
}

double
FlowCompletionTracker::GetMaxFctNs (void) const
{
  return m_maxFctNs;
}

double
FlowCompletionTracker::GetAvgFctNs (void) const
{
  if (m_completed == 0)
    {
      return 0.0;
    }
  return m_sumFctNs / static_cast<double> (m_completed);
}

void
FlowCompletionTracker::Print (const std::string& label) const
{
  std::cout << "=== Flow Completion Time (" << label << ") ===" << std::endl;
  std::cout << "  Messages generated: " << m_generated << std::endl;
  std::cout << "  Messages completed: " << m_completed << std::endl;
  std::cout << std::fixed << std::setprecision (3);
  std::cout << "  Max FCT: " << (m_maxFctNs / 1000.0) << " us ("
            << m_maxFctNs << " ns)" << std::endl;
  std::cout << "  Avg FCT: " << (GetAvgFctNs () / 1000.0) << " us" << std::endl;
}

} // namespace ns3
