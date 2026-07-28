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
 * @file             uec-cbfc-flow.cc
 * @brief            Demo: UEC CBFC link-layer credit flow on Soft-UE devices
 *
 * Walks through:
 *   TX consume credits → RX free buffer → RX→TX credit update → TX resume
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/soft-ue-module.h"
#include "ns3/soft-ue-net-device.h"
#include "ns3/uec-cbfc.h"

#include <iostream>
#include <iomanip>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecCbfcFlow");

static void
PrintVc (const std::string& who, Ptr<UecCbfcManager> mgr, uint8_t vc)
{
  UecCbfcVcState st = mgr->GetVcState (vc);
  std::cout << "  [" << who << "] VC" << unsigned (vc)
            << " avail=" << mgr->GetAvailableCredits (vc)
            << " consumed=" << st.localConsumed
            << " remoteReleased=" << st.remoteReleased
            << " localReleased=" << st.localReleased
            << std::endl;
}

int
main (int argc, char* argv[])
{
  uint32_t packetCount = 8;
  uint32_t packetSize = 256;
  uint32_t initialCredits = 8;
  uint32_t bytesPerCredit = 64;
  bool enableCbfc = true;

  CommandLine cmd;
  cmd.AddValue ("packetCount", "Number of data packets to send", packetCount);
  cmd.AddValue ("packetSize", "Data packet size (bytes)", packetSize);
  cmd.AddValue ("initialCredits", "Initial CBFC credits per VC", initialCredits);
  cmd.AddValue ("bytesPerCredit", "Bytes per credit", bytesPerCredit);
  cmd.AddValue ("enableCbfc", "Enable UEC CBFC", enableCbfc);
  cmd.Parse (argc, argv);

  LogComponentEnable ("UecCbfcFlow", LOG_LEVEL_INFO);
  LogComponentEnable ("UecCbfcManager", LOG_LEVEL_INFO);

  std::cout << "========================================\n"
            << " UEC CBFC Simulation Flow Demo\n"
            << "========================================\n"
            << " packets=" << packetCount
            << " size=" << packetSize
            << " initialCredits=" << initialCredits
            << " bytesPerCredit=" << bytesPerCredit
            << " enableCbfc=" << std::boolalpha << enableCbfc
            << std::endl;

  NodeContainer nodes;
  nodes.Create (2);

  SoftUeHelper helper;
  helper.SetDeviceAttribute ("EnableCbfc", BooleanValue (enableCbfc));
  helper.SetDeviceAttribute ("CbfcNumVcs", UintegerValue (4));
  helper.SetDeviceAttribute ("CbfcInitialCredits", UintegerValue (initialCredits));
  helper.SetDeviceAttribute ("CbfcBytesPerCredit", UintegerValue (bytesPerCredit));
  helper.SetDeviceAttribute ("CbfcCreditBatchSize", UintegerValue (1));

  NetDeviceContainer devices = helper.Install (nodes);
  Ptr<SoftUeNetDevice> tx = DynamicCast<SoftUeNetDevice> (devices.Get (0));
  Ptr<SoftUeNetDevice> rx = DynamicCast<SoftUeNetDevice> (devices.Get (1));

  uint32_t fepTx = tx->GetLocalFep ();
  uint32_t fepRx = rx->GetLocalFep ();

  std::cout << "\n[1] Link up: FEP " << fepTx << " -> FEP " << fepRx << std::endl;
  PrintVc ("TX", tx->GetCbfcManager (), 0);
  PrintVc ("RX", rx->GetCbfcManager (), 0);

  uint32_t need = tx->GetCbfcManager ()->CreditsForPacket (packetSize);
  std::cout << "\n[2] Each " << packetSize << "B packet needs " << need
            << " credit(s)\n" << std::endl;

  for (uint32_t i = 0; i < packetCount; ++i)
    {
      Ptr<Packet> pkt = Create<Packet> (packetSize);
      bool ok = tx->TransmitToChannel (pkt, fepTx, fepRx);
      std::cout << "  send #" << (i + 1) << " accepted=" << std::boolalpha << ok
                << " avail=" << tx->GetCbfcManager ()->GetAvailableCredits (0)
                << std::endl;
    }

  std::cout << "\n[3] After enqueue/send (before channel delivery):\n";
  PrintVc ("TX", tx->GetCbfcManager (), 0);

  std::cout << "\n[4] Run simulator: deliver data, free RX buffer, return credits\n";
  Simulator::Stop (MilliSeconds (50));
  Simulator::Run ();

  std::cout << "\n[5] After CBFC credit return:\n";
  PrintVc ("TX", tx->GetCbfcManager (), 0);
  PrintVc ("RX", rx->GetCbfcManager (), 0);

  UecCbfcStats stTx = tx->GetCbfcManager ()->GetStatistics ();
  UecCbfcStats stRx = rx->GetCbfcManager ()->GetStatistics ();

  std::cout << "\n[6] Statistics\n"
            << "  TX packetsSent=" << stTx.packetsSent
            << " blocked=" << stTx.packetsBlocked
            << " creditsConsumed=" << stTx.creditsConsumed
            << " updatesReceived=" << stTx.updatesReceived << "\n"
            << "  RX creditsReturned=" << stRx.creditsReturned
            << " updatesSent=" << stRx.updatesSent
            << std::endl;

  SoftUeStats appRx = rx->GetStatistics ();
  std::cout << "  Device RX packets=" << appRx.totalPacketsReceived
            << " bytes=" << appRx.totalBytesReceived << std::endl;

  Simulator::Destroy ();
  std::cout << "\nUEC CBFC flow demo completed.\n";
  return 0;
}
