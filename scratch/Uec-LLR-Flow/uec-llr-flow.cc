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
 * @file             uec-llr-flow.cc
 * @brief            Demo: UEC LLR (replay buffer + go-back-N + short timeout)
 *
 * Injects link loss and shows recovery via NACK/timeout retransmission.
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/soft-ue-module.h"
#include "ns3/soft-ue-net-device.h"
#include "ns3/soft-ue-channel.h"
#include "ns3/uec-llr.h"

#include <iostream>
#include <iomanip>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("UecLlrFlow");

int
main (int argc, char* argv[])
{
  uint32_t packetCount = 8;
  uint32_t packetSize = 256;
  uint32_t windowSize = 4;
  double lossRate = 0.0;
  uint32_t dropFirst = 1;
  bool enableLlr = true;

  CommandLine cmd;
  cmd.AddValue ("packetCount", "Number of data packets", packetCount);
  cmd.AddValue ("packetSize", "Payload size (bytes)", packetSize);
  cmd.AddValue ("windowSize", "LLR replay window", windowSize);
  cmd.AddValue ("lossRate", "Bernoulli loss rate", lossRate);
  cmd.AddValue ("dropFirst", "Deterministically drop first N frames", dropFirst);
  cmd.AddValue ("enableLlr", "Enable UEC LLR", enableLlr);
  cmd.Parse (argc, argv);

  LogComponentEnable ("UecLlrFlow", LOG_LEVEL_INFO);
  LogComponentEnable ("UecLlrManager", LOG_LEVEL_INFO);

  std::cout << "========================================\n"
            << " UEC LLR Simulation Flow Demo\n"
            << "========================================\n"
            << " packets=" << packetCount
            << " size=" << packetSize
            << " window=" << windowSize
            << " lossRate=" << lossRate
            << " dropFirst=" << dropFirst
            << " enableLlr=" << std::boolalpha << enableLlr
            << std::endl;

  NodeContainer nodes;
  nodes.Create (2);

  SoftUeHelper helper;
  helper.SetDeviceAttribute ("EnableLlr", BooleanValue (enableLlr));
  helper.SetDeviceAttribute ("LlrWindowSize", UintegerValue (windowSize));
  helper.SetDeviceAttribute ("LlrTimeout", TimeValue (MicroSeconds (20)));
  helper.SetDeviceAttribute ("LlrNumVcs", UintegerValue (4));

  NetDeviceContainer devices = helper.Install (nodes);
  Ptr<SoftUeNetDevice> tx = DynamicCast<SoftUeNetDevice> (devices.Get (0));
  Ptr<SoftUeNetDevice> rx = DynamicCast<SoftUeNetDevice> (devices.Get (1));
  Ptr<SoftUeChannel> ch = DynamicCast<SoftUeChannel> (tx->GetChannel ());
  ch->SetDelay (NanoSeconds (800));
  ch->SetLossRate (lossRate);
  if (dropFirst > 0)
    {
      ch->DropNext (dropFirst);
    }

  uint32_t fepTx = tx->GetLocalFep ();
  uint32_t fepRx = rx->GetLocalFep ();
  std::cout << "\n[1] Link up FEP " << fepTx << " -> " << fepRx << std::endl;

  Simulator::ScheduleWithContext (nodes.Get (0)->GetId (), MilliSeconds (1),
    [=] ()
    {
      std::cout << "\n[2] Sending " << packetCount << " frames\n";
      for (uint32_t i = 0; i < packetCount; ++i)
        {
          bool ok = tx->TransmitToChannel (Create<Packet> (packetSize), fepTx, fepRx);
          std::cout << "  send #" << (i + 1) << " accepted=" << std::boolalpha << ok
                    << " outstanding="
                    << tx->GetLlrManager ()->GetVcState (0).outstanding
                    << std::endl;
        }
    });

  Simulator::Stop (MilliSeconds (20));
  Simulator::Run ();

  UecLlrStats stTx = tx->GetLlrManager ()->GetStatistics ();
  UecLlrStats stRx = rx->GetLlrManager ()->GetStatistics ();

  std::cout << "\n[3] After LLR recovery\n"
            << "  channel drops=" << ch->GetDroppedPackets () << "\n"
            << "  TX dataSent=" << stTx.dataSent
            << " retran=" << stTx.retranmissions
            << " timeouts=" << stTx.timeouts
            << " acksRx=" << stTx.acksReceived
            << " nacksRx=" << stTx.nacksReceived
            << " windowBlocks=" << stTx.windowBlocks << "\n"
            << "  RX delivered=" << stRx.dataDelivered
            << " acksSent=" << stRx.acksSent
            << " nacksSent=" << stRx.nacksSent
            << " dupDrop=" << stRx.dataDroppedDuplicate
            << " gapDrop=" << stRx.dataDroppedGap
            << std::endl;

  Simulator::Destroy ();
  std::cout << "\nUEC LLR flow demo completed.\n";
  return 0;
}
