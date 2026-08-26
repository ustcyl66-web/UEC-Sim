/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef SUE_PFC_HEADER_H
#define SUE_PFC_HEADER_H

#include "ns3/header.h"

namespace ns3 {

/**
 * \brief IEEE 802.1Qbb-style pause/resume frame for SUE PFC.
 */
class SuePfcHeader : public Header
{
public:
  SuePfcHeader ();
  virtual ~SuePfcHeader ();

  static TypeId GetTypeId (void);
  virtual TypeId GetInstanceTypeId (void) const;
  virtual void Print (std::ostream &os) const;
  virtual uint32_t GetSerializedSize (void) const;
  virtual void Serialize (Buffer::Iterator start) const;
  virtual uint32_t Deserialize (Buffer::Iterator start);

  void SetPaused (bool paused);
  bool IsPaused (void) const;
  void SetVcId (uint8_t vc);
  uint8_t GetVcId (void) const;

private:
  uint8_t m_paused; //!< 1 = pause, 0 = resume
  uint8_t m_vcId;
};

} // namespace ns3

#endif /* SUE_PFC_HEADER_H */
