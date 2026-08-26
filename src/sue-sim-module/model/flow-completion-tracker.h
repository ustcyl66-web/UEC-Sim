/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef FLOW_COMPLETION_TRACKER_H
#define FLOW_COMPLETION_TRACKER_H

#include "ns3/tag.h"
#include "ns3/nstime.h"
#include "ns3/ptr.h"
#include "ns3/packet.h"
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace ns3 {

/**
 * \brief Packet tag identifying the (src, dst) flow and generation time.
 */
class FctTag : public Tag
{
public:
  static TypeId GetTypeId (void);
  virtual TypeId GetInstanceTypeId (void) const;
  virtual uint32_t GetSerializedSize (void) const;
  virtual void Serialize (TagBuffer buf) const;
  virtual void Deserialize (TagBuffer buf);
  virtual void Print (std::ostream &os) const;

  FctTag ();
  FctTag (Time t, uint32_t srcXpu, uint32_t dstXpu);
  void SetTimestamp (Time t);
  Time GetTimestamp (void) const;
  void SetSrcXpu (uint32_t src);
  uint32_t GetSrcXpu (void) const;
  void SetDstXpu (uint32_t dst);
  uint32_t GetDstXpu (void) const;

private:
  Time m_timestamp;
  uint32_t m_srcXpu;
  uint32_t m_dstXpu;
};

/**
 * \brief Per-(src,dst) flow completion times.
 *
 * All messages from one source host to one destination host are one flow.
 * FCT is last_byte_recv - first_byte_generate for that pair.
 */
class FlowCompletionTracker
{
public:
  static FlowCompletionTracker& Get (void);

  void Reset (void);
  void RecordGenerated (uint32_t srcXpu, uint32_t dstXpu, uint32_t bytes, Time now);
  void RecordReceived (uint32_t srcXpu, uint32_t dstXpu, uint32_t bytes, Time now);
  void Print (const std::string& label) const;

  uint64_t GetGenerated (void) const;
  uint64_t GetCompleted (void) const;
  uint64_t GetFlowCount (void) const;
  uint64_t GetFlowsCompleted (void) const;
  double GetMaxFctNs (void) const;
  double GetAvgFctNs (void) const;

private:
  FlowCompletionTracker ();
  void Recompute (void) const;

  struct FlowState
  {
    Time start;
    Time lastRecv;
    uint64_t generatedBytes;
    uint64_t receivedBytes;
    FlowState ()
      : start (Time::Max ()),
        lastRecv (Seconds (0)),
        generatedBytes (0),
        receivedBytes (0)
    {
    }
  };

  std::map<std::pair<uint32_t, uint32_t>, FlowState> m_flows;
  uint64_t m_generated;
  mutable uint64_t m_completed;
  mutable uint64_t m_flowCount;
  mutable uint64_t m_flowsCompleted;
  mutable double m_maxFctNs;
  mutable double m_sumFctNs;
  mutable bool m_dirty;
};

} // namespace ns3

#endif /* FLOW_COMPLETION_TRACKER_H */
