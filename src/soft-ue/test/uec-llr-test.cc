/*******************************************************************************
 * Copyright 2025 Soft UE Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 ******************************************************************************/

/**
 * @file             uec-llr-test.cc
 * @brief            Verification tests for the UEC LLR simulation flow
 *
 * Covers:
 * 1) Header serialize/deserialize
 * 2) In-order delivery + cumulative ACK releases replay buffer
 * 3) Gap detection → NACK → go-back-N retransmission
 * 4) Timeout-triggered go-back-N
 * 5) Window blocking
 * 6) End-to-end SoftUeNetDevice LLR recovery under injected loss
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/soft-ue-module.h"
#include "ns3/uec-llr.h"
#include "ns3/uec-llr-header.h"
#include "ns3/uec-llr-tag.h"
#include "ns3/soft-ue-net-device.h"
#include "ns3/soft-ue-channel.h"
#include "ns3/packet.h"

#include <iostream>
#include <string>
#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecLlrTest");

static int g_failures = 0;

static void
ExpectTrue (bool cond, const std::string& msg)
{
  if (!cond)
    {
      ++g_failures;
      std::cerr << "FAIL: " << msg << std::endl;
    }
  else
    {
      std::cout << "PASS: " << msg << std::endl;
    }
}

static void
ExpectEq (uint64_t actual, uint64_t expected, const std::string& msg)
{
  if (actual != expected)
    {
      ++g_failures;
      std::cerr << "FAIL: " << msg << " (got " << actual
                << ", expected " << expected << ")" << std::endl;
    }
  else
    {
      std::cout << "PASS: " << msg << std::endl;
    }
}

static void
TestLlrHeader (void)
{
  std::cout << "\n=== TestLlrHeader ===" << std::endl;
  UecLlrHeader hdr;
  hdr.SetVcId (3);
  hdr.SetMsgType (UecLlrMsgType::NACK);
  hdr.SetSequence (42);

  Ptr<Packet> p = Create<Packet> ();
  p->AddHeader (hdr);

  UecLlrHeader out;
  p->RemoveHeader (out);
  ExpectEq (out.GetVcId (), 3, "header VC");
  ExpectTrue (out.GetMsgType () == UecLlrMsgType::NACK, "header type NACK");
  ExpectEq (out.GetSequence (), 42, "header sequence");
  ExpectEq (hdr.GetSerializedSize (), 6, "header size");
}

static void
TestInOrderAckReleasesReplay (void)
{
  std::cout << "\n=== TestInOrderAckReleasesReplay ===" << std::endl;

  std::vector<Ptr<Packet>> wire;
  uint32_t delivered = 0;

  Ptr<UecLlrManager> tx = CreateObject<UecLlrManager> ();
  Ptr<UecLlrManager> rx = CreateObject<UecLlrManager> ();
  tx->Initialize (1, 8, MicroSeconds (100), true);
  rx->Initialize (1, 8, MicroSeconds (100), true);
  tx->SetLocalFep (1);
  rx->SetLocalFep (2);

  // Wire TX->RX and RX->TX via callbacks (instantaneous loopback)
  tx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      wire.push_back (pkt->Copy ());
      // Deliver to RX immediately for data; also capture ACKs from RX separately
      (void) destFep;
      (void) srcFep;
    });
  rx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      // RX control/data back to TX
      tx->HandleReceivedFrame (pkt->Copy (), srcFep, destFep);
    });
  rx->SetDeliverCallback (
    [&] (Ptr<Packet>, uint32_t, uint32_t)
    {
      delivered++;
    });

  // Override TX send to deliver into RX
  tx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      wire.push_back (pkt->Copy ());
      rx->HandleReceivedFrame (pkt->Copy (), srcFep, destFep);
    });

  ExpectTrue (tx->TrySendData (Create<Packet> (64), 0, 1, 2), "send seq0");
  ExpectTrue (tx->TrySendData (Create<Packet> (64), 0, 1, 2), "send seq1");
  ExpectEq (delivered, 2, "both delivered in order");
  ExpectEq (tx->GetVcState (0).outstanding, 0, "replay released after ACKs");
  ExpectEq (tx->GetStatistics ().acksReceived, 2, "two ACKs received");
  ExpectEq (rx->GetStatistics ().acksSent, 2, "two ACKs sent");
}

static void
TestGapNackGoBackN (void)
{
  std::cout << "\n=== TestGapNackGoBackN ===" << std::endl;

  uint32_t delivered = 0;
  uint32_t txFrames = 0;

  Ptr<UecLlrManager> tx = CreateObject<UecLlrManager> ();
  Ptr<UecLlrManager> rx = CreateObject<UecLlrManager> ();
  tx->Initialize (1, 8, Seconds (10), true); // long timeout: use NACK path
  rx->Initialize (1, 8, Seconds (10), true);
  tx->SetLocalFep (1);
  rx->SetLocalFep (2);

  rx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      tx->HandleReceivedFrame (pkt->Copy (), srcFep, destFep);
    });
  rx->SetDeliverCallback ([&] (Ptr<Packet>, uint32_t, uint32_t) { delivered++; });

  // First frame delivered; second dropped; third creates gap
  bool dropNextData = false;
  uint32_t dataOrdinal = 0;
  tx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      txFrames++;
      UecLlrHeader hdr;
      Ptr<Packet> peek = pkt->Copy ();
      peek->PeekHeader (hdr);
      if (hdr.GetMsgType () == UecLlrMsgType::DATA)
        {
          dataOrdinal++;
          if (dataOrdinal == 2 && !dropNextData)
            {
              // Drop the original seq1 once
              dropNextData = true;
              std::cout << "  (info) drop original seq1" << std::endl;
              return;
            }
        }
      rx->HandleReceivedFrame (pkt->Copy (), srcFep, destFep);
    });

  ExpectTrue (tx->TrySendData (Create<Packet> (32), 0, 1, 2), "send seq0");
  ExpectTrue (tx->TrySendData (Create<Packet> (32), 0, 1, 2), "send seq1 (dropped)");
  ExpectTrue (tx->TrySendData (Create<Packet> (32), 0, 1, 2), "send seq2 (gap)");

  ExpectTrue (rx->GetStatistics ().nacksSent >= 1, "RX sent NACK for gap");
  ExpectTrue (tx->GetStatistics ().nacksReceived >= 1, "TX received NACK");
  ExpectTrue (tx->GetStatistics ().retranmissions >= 1, "TX retransmitted after NACK");
  ExpectEq (delivered, 3, "all three eventually delivered after go-back-N");
  ExpectEq (tx->GetVcState (0).outstanding, 0, "replay empty after recovery");
}

static void
TestTimeoutGoBackN (void)
{
  std::cout << "\n=== TestTimeoutGoBackN ===" << std::endl;

  uint32_t delivered = 0;

  Ptr<UecLlrManager> tx = CreateObject<UecLlrManager> ();
  Ptr<UecLlrManager> rx = CreateObject<UecLlrManager> ();
  tx->Initialize (1, 4, MicroSeconds (5), true);
  rx->Initialize (1, 4, MicroSeconds (5), true);
  tx->SetLocalFep (1);
  rx->SetLocalFep (2);

  rx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      tx->HandleReceivedFrame (pkt->Copy (), srcFep, destFep);
    });
  rx->SetDeliverCallback ([&] (Ptr<Packet>, uint32_t, uint32_t) { delivered++; });

  bool dropFirst = true;
  tx->SetSendFrameCallback (
    [&] (Ptr<Packet> pkt, uint32_t destFep, uint32_t srcFep)
    {
      UecLlrHeader hdr;
      Ptr<Packet> peek = pkt->Copy ();
      peek->PeekHeader (hdr);
      if (hdr.GetMsgType () == UecLlrMsgType::DATA && hdr.GetSequence () == 0 && dropFirst)
        {
          dropFirst = false;
          std::cout << "  (info) drop first transmission of seq0" << std::endl;
          return;
        }
      rx->HandleReceivedFrame (pkt->Copy (), srcFep, destFep);
    });

  ExpectTrue (tx->TrySendData (Create<Packet> (16), 0, 1, 2), "send seq0");

  Simulator::Stop (MicroSeconds (50));
  Simulator::Run ();

  ExpectTrue (tx->GetStatistics ().timeouts >= 1, "timeout fired");
  ExpectTrue (tx->GetStatistics ().retranmissions >= 1, "retransmit after timeout");
  ExpectEq (delivered, 1, "delivered after timeout recovery");
  Simulator::Destroy ();
}

static void
TestWindowBlock (void)
{
  std::cout << "\n=== TestWindowBlock ===" << std::endl;

  Ptr<UecLlrManager> tx = CreateObject<UecLlrManager> ();
  tx->Initialize (1, /*window*/ 2, Seconds (10), true);
  tx->SetLocalFep (1);
  // Swallow frames (no ACK) so window stays full
  tx->SetSendFrameCallback ([] (Ptr<Packet>, uint32_t, uint32_t) {});

  ExpectTrue (tx->TrySendData (Create<Packet> (8), 0, 1, 2), "accept #1");
  ExpectTrue (tx->TrySendData (Create<Packet> (8), 0, 1, 2), "accept #2");
  ExpectTrue (!tx->TrySendData (Create<Packet> (8), 0, 1, 2), "reject #3 when window full");
  ExpectEq (tx->GetStatistics ().windowBlocks, 1, "window block counted");
}

static void
TestDeviceLlrLossRecovery (void)
{
  std::cout << "\n=== TestDeviceLlrLossRecovery ===" << std::endl;

  NodeContainer nodes;
  nodes.Create (2);

  SoftUeHelper helper;
  helper.SetDeviceAttribute ("EnableLlr", BooleanValue (true));
  helper.SetDeviceAttribute ("LlrNumVcs", UintegerValue (2));
  helper.SetDeviceAttribute ("LlrWindowSize", UintegerValue (8));
  helper.SetDeviceAttribute ("LlrTimeout", TimeValue (MicroSeconds (20)));

  NetDeviceContainer devices = helper.Install (nodes);
  Ptr<SoftUeNetDevice> devA = DynamicCast<SoftUeNetDevice> (devices.Get (0));
  Ptr<SoftUeNetDevice> devB = DynamicCast<SoftUeNetDevice> (devices.Get (1));
  ExpectTrue (devA && devB, "devices created");
  ExpectTrue (devA->GetLlrManager ()->IsEnabled (), "LLR enabled on A");

  Ptr<SoftUeChannel> channel = DynamicCast<SoftUeChannel> (devA->GetChannel ());
  ExpectTrue (channel != nullptr, "shared SoftUeChannel");
  channel->SetDelay (NanoSeconds (500));

  uint32_t fepA = devA->GetLocalFep ();
  uint32_t fepB = devB->GetLocalFep ();

  // Drop the first data frame once to force timeout / go-back-N
  channel->DropNext (1);

  Simulator::ScheduleWithContext (nodes.Get (0)->GetId (), Seconds (0.001),
    [=] ()
    {
      for (int i = 0; i < 3; ++i)
        {
          bool ok = devA->TransmitToChannel (Create<Packet> (64), fepA, fepB);
          std::cout << "  (sim) send #" << i << " ok=" << ok << std::endl;
        }
    });

  Simulator::Stop (MilliSeconds (5));
  Simulator::Run ();

  ExpectTrue (channel->GetDroppedPackets () >= 1, "channel dropped at least one frame");
  UecLlrStats stA = devA->GetLlrManager ()->GetStatistics ();
  UecLlrStats stB = devB->GetLlrManager ()->GetStatistics ();
  std::cout << "  (info) A sent=" << stA.dataSent
            << " retran=" << stA.retranmissions
            << " timeouts=" << stA.timeouts
            << " acksRx=" << stA.acksReceived << std::endl;
  std::cout << "  (info) B delivered=" << stB.dataDelivered
            << " nacks=" << stB.nacksSent
            << " acks=" << stB.acksSent << std::endl;

  ExpectTrue (stA.retranmissions >= 1 || stA.timeouts >= 1 || stB.nacksSent >= 1,
              "loss recovery engaged (retransmit/timeout/nack)");
  ExpectTrue (stB.dataDelivered >= 3, "RX eventually delivered all 3 frames");
  ExpectEq (devA->GetLlrManager ()->GetVcState (0).outstanding, 0,
            "TX replay buffer drained");

  Simulator::Destroy ();
}

int
main (int argc, char* argv[])
{
  LogComponentEnable ("UecLlrTest", LOG_LEVEL_INFO);
  LogComponentEnable ("UecLlrManager", LOG_LEVEL_INFO);

  CommandLine cmd;
  cmd.Parse (argc, argv);

  std::cout << "=== UEC LLR Flow Verification ===" << std::endl;

  TestLlrHeader ();
  TestInOrderAckReleasesReplay ();
  TestGapNackGoBackN ();
  TestTimeoutGoBackN ();
  TestWindowBlock ();
  TestDeviceLlrLossRecovery ();

  std::cout << "\n=== Summary ===" << std::endl;
  if (g_failures == 0)
    {
      std::cout << "All UEC LLR tests PASSED" << std::endl;
      return 0;
    }
  std::cerr << g_failures << " test assertion(s) FAILED" << std::endl;
  return 1;
}
