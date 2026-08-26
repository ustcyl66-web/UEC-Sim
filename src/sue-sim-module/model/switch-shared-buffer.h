/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef SWITCH_SHARED_BUFFER_H
#define SWITCH_SHARED_BUFFER_H

#include "ns3/object.h"
#include "ns3/ptr.h"
#include <cstdint>

namespace ns3 {

/**
 * \brief Shared packet buffer for a switch (PFC / CBFC).
 *
 * Capacity is configured from the test-case switch buffer size (e.g. 179.2 MB).
 * Occupancy is counted from packet receive until egress transmit complete.
 */
class SwitchSharedBuffer : public Object
{
public:
  static TypeId GetTypeId (void);

  SwitchSharedBuffer ();
  virtual ~SwitchSharedBuffer ();

  void SetCapacity (uint64_t bytes);
  uint64_t GetCapacity (void) const;
  uint64_t GetUsed (void) const;
  uint64_t GetRemaining (void) const;
  uint64_t GetHighWatermark (void) const;

  /**
   * \brief Occupy buffer space for an arriving packet.
   * \return true if the packet fits, false if the buffer would overflow
   */
  bool TryOccupy (uint32_t bytes);

  void Release (uint32_t bytes);

private:
  uint64_t m_capacity;
  uint64_t m_used;
  uint64_t m_highWatermark;
};

} // namespace ns3

#endif /* SWITCH_SHARED_BUFFER_H */
