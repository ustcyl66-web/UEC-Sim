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
 * @file             uec-cbfc-test.cc
 * @brief            Verification tests for the UEC CBFC simulation flow
 *
 * Covers:
 * 1) Circular 20-bit credit arithmetic
 * 2) Header serialize/deserialize
 * 3) Credit consume / block when exhausted
 * 4) RX credit return + TX resume (update message path)
 * 5) End-to-end SoftUeNetDevice CBFC flow over SoftUeChannel
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/soft-ue-module.h"
#include "ns3/uec-cbfc.h"
#include "ns3/uec-cbfc-header.h"
#include "ns3/uec-cbfc-tag.h"
#include "ns3/soft-ue-net-device.h"
#include "ns3/soft-ue-channel.h"
#include "ns3/packet.h"

#include <iostream>
#include <string>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecCbfcTest");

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

// ---------------------------------------------------------------------------
// Unit: circular counter helpers
// ---------------------------------------------------------------------------
static void
TestCircularArithmetic (void)
{
  std::cout << "\n=== TestCircularArithmetic ===" << std::endl;
  ExpectEq (UecCbfcManager::CircularDiff (10, 3), 7, "diff 10-3");
  ExpectEq (UecCbfcManager::CircularDiff (3, 10),
            (UEC_CBFC_COUNTER_MOD - 7),
            "diff wraps 3-10");
  ExpectEq (UecCbfcManager::CircularAdd (0xFFFFE, 3), 1, "add wraps near 2^20");
  ExpectEq (UecCbfcManager::CircularAdd (5, 7), 12, "add no wrap");
}

// ---------------------------------------------------------------------------
// Unit: CBFC header
// ---------------------------------------------------------------------------
static void
TestCbfcHeader (void)
{
  std::cout << "\n=== TestCbfcHeader ===" << std::endl;

  UecCbfcHeader hdr;
  hdr.SetVcId (2);
  hdr.SetMsgType (UecCbfcMsgType::CREDIT_UPDATE_RX_TO_TX);
  hdr.SetCreditCounter (0xABCDE); // 20-bit value

  Ptr<Packet> p = Create<Packet> ();
  p->AddHeader (hdr);

  UecCbfcHeader out;
  p->RemoveHeader (out);

  ExpectEq (out.GetVcId (), 2, "header VC id");
  ExpectTrue (out.GetMsgType () == UecCbfcMsgType::CREDIT_UPDATE_RX_TO_TX, "header msg type");
  ExpectEq (out.GetCreditCounter (), 0xABCDE, "header 20-bit counter");
  ExpectEq (hdr.GetSerializedSize (), 5, "header serialized size");
}

// ---------------------------------------------------------------------------
// Unit: manager consume / block / return
// ---------------------------------------------------------------------------
static void
TestManagerCreditFlow (void)
{
  std::cout << "\n=== TestManagerCreditFlow ===" << std::endl;

  Ptr<UecCbfcManager> mgr = CreateObject<UecCbfcManager> ();
  // 8 credits, 64 B/credit → one 256B packet needs 4 credits
  mgr->Initialize (/*numVcs*/ 2,
                   /*initialCredits*/ 8,
                   /*bytesPerCredit*/ 64,
                   /*batch*/ 1,
                   /*enable*/ true);

  ExpectEq (mgr->GetAvailableCredits (0), 8, "initial available credits");
  ExpectEq (mgr->CreditsForPacket (256), 4, "credits for 256B packet");

  ExpectTrue (mgr->TryConsumeCredits (0, 256), "first 256B consume succeeds");
  ExpectEq (mgr->GetAvailableCredits (0), 4, "avail after first consume");

  ExpectTrue (mgr->TryConsumeCredits (0, 256), "second 256B consume succeeds");
  ExpectEq (mgr->GetAvailableCredits (0), 0, "avail exhausted");

  ExpectTrue (!mgr->TryConsumeCredits (0, 64), "third packet blocked");
  ExpectEq (mgr->GetStatistics ().packetsBlocked, 1, "blocked counter");
  ExpectEq (mgr->GetStatistics ().packetsSent, 2, "two packets sent");
  ExpectEq (mgr->GetStatistics ().creditsConsumed, 8, "eight credits consumed");
}

static void
TestManagerCreditReturnRestoresTx (void)
{
  std::cout << "\n=== TestManagerCreditReturnRestoresTx ===" << std::endl;

  Ptr<UecCbfcManager> tx = CreateObject<UecCbfcManager> ();
  Ptr<UecCbfcManager> rx = CreateObject<UecCbfcManager> ();
  tx->Initialize (1, 4, 64, 1, true);
  rx->Initialize (1, 4, 64, 1, true);

  std::vector<Ptr<Packet>> updates;
  rx->SetSendControlCallback (
    [&] (Ptr<Packet> pkt, uint32_t)
    {
      updates.push_back (pkt->Copy ());
    });

  // Exhaust TX credits with 4 x 64B packets
  for (int i = 0; i < 4; ++i)
    {
      ExpectTrue (tx->TryConsumeCredits (0, 64), "consume until empty #" + std::to_string (i));
    }
  ExpectEq (tx->GetAvailableCredits (0), 0, "TX exhausted");
  ExpectTrue (!tx->TryConsumeCredits (0, 64), "TX blocked when empty");

  // RX frees all 4 packets → 4 credit updates
  for (int i = 0; i < 4; ++i)
    {
      rx->OnDataReceived (/*peer*/ 10, 0, 64);
    }
  ExpectEq (updates.size (), 4, "four RX→TX updates generated");

  for (auto& u : updates)
    {
      ExpectTrue (tx->HandleControlPacket (u, /*src*/ 20), "TX applies update");
    }

  ExpectEq (tx->GetAvailableCredits (0), 4, "TX credits fully restored");
  ExpectTrue (tx->TryConsumeCredits (0, 64), "TX can send again after restore");
}

// ---------------------------------------------------------------------------
// Integration: SoftUeNetDevice + SoftUeChannel CBFC flow
// ---------------------------------------------------------------------------
static void
TestDeviceCbfcFlow (void)
{
  std::cout << "\n=== TestDeviceCbfcFlow ===" << std::endl;

  NodeContainer nodes;
  nodes.Create (2);

  SoftUeHelper helper;
  helper.SetDeviceAttribute ("EnableCbfc", BooleanValue (true));
  helper.SetDeviceAttribute ("CbfcNumVcs", UintegerValue (2));
  helper.SetDeviceAttribute ("CbfcInitialCredits", UintegerValue (4));
  helper.SetDeviceAttribute ("CbfcBytesPerCredit", UintegerValue (64));
  helper.SetDeviceAttribute ("CbfcCreditBatchSize", UintegerValue (1));

  NetDeviceContainer devices = helper.Install (nodes);
  Ptr<SoftUeNetDevice> devA = DynamicCast<SoftUeNetDevice> (devices.Get (0));
  Ptr<SoftUeNetDevice> devB = DynamicCast<SoftUeNetDevice> (devices.Get (1));

  ExpectTrue (devA && devB, "devices created");
  ExpectTrue (devA->GetCbfcManager () && devA->GetCbfcManager ()->IsEnabled (),
              "devA CBFC enabled");
  ExpectTrue (devB->GetCbfcManager () && devB->GetCbfcManager ()->IsEnabled (),
              "devB CBFC enabled");

  uint32_t fepA = devA->GetLocalFep ();
  uint32_t fepB = devB->GetLocalFep ();
  ExpectTrue (fepA != 0 && fepB != 0 && fepA != fepB, "distinct FEPs");

  ExpectEq (devA->GetCbfcManager ()->GetAvailableCredits (0), 4,
            "devA starts with 4 credits");

  // Drive traffic inside the simulator so node contexts are valid
  Simulator::ScheduleWithContext (nodes.Get (0)->GetId (), Seconds (0.001),
    [=] ()
    {
      for (int i = 0; i < 4; ++i)
        {
          Ptr<Packet> pkt = Create<Packet> (64);
          bool ok = devA->TransmitToChannel (pkt, fepA, fepB);
          std::cout << "  (sim) transmit #" << i << " ok=" << ok << std::endl;
        }
      // 5th packet should be held pending credits
      Ptr<Packet> held = Create<Packet> (64);
      bool heldOk = devA->TransmitToChannel (held, fepA, fepB);
      std::cout << "  (sim) 5th held ok=" << heldOk
                << " blocked=" << devA->GetCbfcManager ()->GetStatistics ().packetsBlocked
                << " avail=" << devA->GetCbfcManager ()->GetAvailableCredits (0)
                << std::endl;
    });

  Simulator::Stop (MilliSeconds (20));
  Simulator::Run ();

  ExpectEq (devA->GetCbfcManager ()->GetStatistics ().packetsBlocked, 1,
            "one packet blocked pending credits");

  uint32_t avail = devA->GetCbfcManager ()->GetAvailableCredits (0);
  std::cout << "  (info) devA available credits after sim: " << avail << std::endl;
  ExpectTrue (avail >= 1, "devA regained credits after RX returns");

  UecCbfcStats statsA = devA->GetCbfcManager ()->GetStatistics ();
  UecCbfcStats statsB = devB->GetCbfcManager ()->GetStatistics ();
  ExpectTrue (statsA.packetsSent >= 4, "devA sent >=4 credited packets");
  ExpectTrue (statsB.creditsReturned >= 4, "devB returned credits for received data");
  ExpectTrue (statsA.updatesReceived >= 1, "devA received at least one credit update");

  Simulator::Destroy ();
}

// ---------------------------------------------------------------------------
// Batching: credit update only after batch size reached
// ---------------------------------------------------------------------------
static void
TestCreditBatching (void)
{
  std::cout << "\n=== TestCreditBatching ===" << std::endl;

  Ptr<UecCbfcManager> rx = CreateObject<UecCbfcManager> ();
  rx->Initialize (1, 16, 64, /*batch*/ 3, true);

  uint32_t updates = 0;
  rx->SetSendControlCallback ([&] (Ptr<Packet>, uint32_t) { updates++; });

  rx->OnDataReceived (1, 0, 64); // +1 pending
  ExpectEq (updates, 0, "no update before batch");
  rx->OnDataReceived (1, 0, 64); // +2
  ExpectEq (updates, 0, "still no update at pending=2");
  rx->OnDataReceived (1, 0, 64); // +3 → fire
  ExpectEq (updates, 1, "update sent when batch reached");
}

int
main (int argc, char* argv[])
{
  LogComponentEnable ("UecCbfcTest", LOG_LEVEL_INFO);
  LogComponentEnable ("UecCbfcManager", LOG_LEVEL_INFO);

  CommandLine cmd;
  cmd.Parse (argc, argv);

  std::cout << "=== UEC CBFC Flow Verification ===" << std::endl;

  TestCircularArithmetic ();
  TestCbfcHeader ();
  TestManagerCreditFlow ();
  TestManagerCreditReturnRestoresTx ();
  TestCreditBatching ();
  TestDeviceCbfcFlow ();

  std::cout << "\n=== Summary ===" << std::endl;
  if (g_failures == 0)
    {
      std::cout << "All UEC CBFC tests PASSED" << std::endl;
      return 0;
    }

  std::cerr << g_failures << " test assertion(s) FAILED" << std::endl;
  return 1;
}
