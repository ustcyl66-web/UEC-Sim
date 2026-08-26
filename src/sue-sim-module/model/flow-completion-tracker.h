/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef FLOW_COMPLETION_TRACKER_H
#define FLOW_COMPLETION_TRACKER_H

#include "ns3/tag.h"
#include "ns3/nstime.h"
#include "ns3/ptr.h"
#include "ns3/packet.h"
#include <cstdint>
#include <string>

namespace ns3 {

/**
 * \brief Packet tag carrying message generation time for FCT.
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
  explicit FctTag (Time t);
  void SetTimestamp (Time t);
  Time GetTimestamp (void) const;

private:
  Time m_timestamp;
};

/**
 * \brief Aggregates per-message flow completion times.
 *
 * FCT is recv_time - generate_time for each 7 KB message.
 */
class FlowCompletionTracker
{
public:
  static FlowCompletionTracker& Get (void);

  void Reset (void);
  void RecordGenerated (void);
  void RecordCompleted (Time fct);
  void Print (const std::string& label) const;

  uint64_t GetGenerated (void) const;
  uint64_t GetCompleted (void) const;
  double GetMaxFctNs (void) const;
  double GetAvgFctNs (void) const;

private:
  FlowCompletionTracker ();

  uint64_t m_generated;
  uint64_t m_completed;
  double m_maxFctNs;
  double m_sumFctNs;
};

} // namespace ns3

#endif /* FLOW_COMPLETION_TRACKER_H */
