/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef SUE_PFC_H
#define SUE_PFC_H

#include "ns3/object.h"
#include "ns3/ptr.h"
#include "ns3/mac48-address.h"
#include "ns3/packet.h"
#include "switch-shared-buffer.h"
#include <cstdint>
#include <functional>

namespace ns3 {

/**
 * \brief Priority Flow Control (PFC / IEEE 802.1Qbb) helper for one port.
 *
 * Pause is hop-by-hop. XOFF uses a dynamic threshold against the switch
 * shared buffer remaining space, with a BDP headroom floor.
 */
class PfcManager : public Object
{
public:
  static TypeId GetTypeId (void);

  PfcManager ();
  virtual ~PfcManager ();

  void SetEnabled (bool enabled);
  bool IsEnabled (void) const;

  void SetSharedBuffer (Ptr<SwitchSharedBuffer> buffer);
  Ptr<SwitchSharedBuffer> GetSharedBuffer (void) const;

  void SetHeadroomBytes (uint64_t bytes);
  void SetSendPauseCallback (std::function<void(bool)> cb);

  bool IsTxPaused (void) const;
  void SetTxPaused (bool paused);

  /**
   * \brief Account for a data packet arriving on this ingress port.
   * \return false if the shared buffer rejected the packet
   */
  bool OnIngressEnqueue (uint32_t bytes);

  /**
   * \brief Packet left the ingress pipeline (forwarded to an egress queue).
   */
  void OnIngressDequeue (uint32_t bytes);

  uint64_t GetIngressBytes (void) const;
  uint64_t GetXoffBytes (void) const;
  uint64_t GetXonBytes (void) const;

private:
  void MaybeSendPauseOrResume (void);

  bool m_enabled;
  bool m_txPaused;       //!< Neighbor asked us to pause data TX
  bool m_pauseSent;      //!< We have an outstanding pause to the neighbor
  uint64_t m_ingressBytes;
  uint64_t m_headroomBytes;
  Ptr<SwitchSharedBuffer> m_buffer;
  std::function<void(bool)> m_sendPause;
};

} // namespace ns3

#endif /* SUE_PFC_H */
