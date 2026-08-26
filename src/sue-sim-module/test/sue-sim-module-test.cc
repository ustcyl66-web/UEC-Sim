/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "ns3/test.h"
#include "ns3/point-to-point-sue-net-device.h"
#include "ns3/point-to-point-sue-channel.h"
#include "ns3/node.h"
#include "ns3/simulator.h"
#include "ns3/packet.h"
#include "ns3/sue-pfc.h"
#include "ns3/switch-shared-buffer.h"
#include "ns3/parameter-config.h"
#include "ns3/flow-completion-tracker.h"
#include "ns3/sue-client.h"
#include "ns3/ipv4-address.h"
#include <string>

namespace ns3 {

class PointToPointSueTestSuite : public TestSuite
{
public:
  PointToPointSueTestSuite ();
};

class PointToPointSueTestCase : public TestCase
{
public:
  PointToPointSueTestCase ();
  virtual ~PointToPointSueTestCase ();

private:
  virtual void DoRun (void);
};

PointToPointSueTestCase::PointToPointSueTestCase ()
  : TestCase ("PointToPointSue basic test")
{
}

PointToPointSueTestCase::~PointToPointSueTestCase ()
{
}

void
PointToPointSueTestCase::DoRun (void)
{
  Ptr<Node> nodeA = CreateObject<Node> ();
  Ptr<Node> nodeB = CreateObject<Node> ();
  NS_TEST_ASSERT_MSG_NE (nodeA, nullptr, "NodeA should not be null");
  NS_TEST_ASSERT_MSG_NE (nodeB, nullptr, "NodeB should not be null");

  Ptr<PointToPointSueNetDevice> devA = CreateObject<PointToPointSueNetDevice> ();
  Ptr<PointToPointSueNetDevice> devB = CreateObject<PointToPointSueNetDevice> ();
  NS_TEST_ASSERT_MSG_NE (devA, nullptr, "DeviceA should not be null");
  NS_TEST_ASSERT_MSG_NE (devB, nullptr, "DeviceB should not be null");

  devA->SetAddress (Mac48Address ("00:00:00:00:00:01"));
  devB->SetAddress (Mac48Address ("00:00:00:00:00:02"));
  nodeA->AddDevice (devA);
  nodeB->AddDevice (devB);
  Simulator::Destroy ();
}

class LeafSpineConfigTestCase : public TestCase
{
public:
  LeafSpineConfigTestCase () : TestCase ("leaf-spine 256-host config") {}
private:
  virtual void DoRun (void)
  {
    SueSimulationConfig config;
    config.network.topologyType = "leaf-spine";
    config.cbfc.flowControl = "cbfc";
    config.ValidateAndCalculate ();
    NS_TEST_ASSERT_MSG_EQ (config.network.nXpus, 256, "256 hosts");
    NS_TEST_ASSERT_MSG_EQ (config.network.nTors, 4, "4 ToRs");
    NS_TEST_ASSERT_MSG_EQ (config.network.nSpines, 2, "2 spines");
    NS_TEST_ASSERT_MSG_EQ (config.network.hostsPerTor, 64, "64 hosts/ToR");
    NS_TEST_ASSERT_MSG_EQ (config.traffic.messagesPerHost, 4096, "4096 messages");
    NS_TEST_ASSERT_MSG_EQ (config.traffic.transactionSize, 7168, "7KB messages");
    NS_TEST_ASSERT_MSG_EQ (config.traffic.Mtu, 4096, "MTU 4096");
    NS_TEST_ASSERT_MSG_EQ (config.traffic.maxBurstSize, 4096 - 20 - 8 - 8, "payload fits in MTU");
    NS_TEST_ASSERT_MSG_EQ (config.traffic.wqeSize, 64 * 1024, "WQE 64KB");
    NS_TEST_ASSERT_MSG_EQ (config.link.LinkDataRate, std::string ("400Gbps"), "400G port rate");
    NS_TEST_ASSERT_MSG_EQ (config.link.ProcessingRate, std::string ("400Gbps"), "400G processing rate");
    NS_TEST_ASSERT_MSG_EQ (config.traffic.threadRate, 400000.0, "400G injection rate");
    NS_TEST_ASSERT_MSG_EQ (config.cbfc.EnableLinkCBFC, true, "CBFC on");
    NS_TEST_ASSERT_MSG_EQ (config.cbfc.EnablePfc, false, "PFC off");
    uint32_t creditBytes = static_cast<uint32_t> (1.4 * 1000.0 * 1000.0);
    NS_TEST_ASSERT_MSG_EQ (config.cbfc.LinkCredits,
                           (creditBytes + config.cbfc.BytesPerCredit - 1) / config.cbfc.BytesPerCredit,
                           "1.4MB credits");
  }
};

class HostEndpointLookupTestCase : public TestCase
{
public:
  HostEndpointLookupTestCase () : TestCase ("host endpoint lookup for leaf-spine IPs") {}
private:
  virtual void DoRun (void)
  {
    std::vector<std::vector<std::pair<Ipv4Address, uint16_t>>> endpoints (2);
    endpoints[0].push_back (std::make_pair (Ipv4Address ("10.0.0.1"), 8080));
    endpoints[1].push_back (std::make_pair (Ipv4Address ("10.0.1.1"), 8080));
    SueClient::SetHostEndpoints (endpoints);

    Ipv4Address ip;
    uint16_t port = 0;
    NS_TEST_ASSERT_MSG_EQ (SueClient::LookupHostEndpoint (1, 0, ip, port), true, "lookup host 1");
    NS_TEST_ASSERT_MSG_EQ (ip, Ipv4Address ("10.0.1.1"), "leaf-spine host IP");
    NS_TEST_ASSERT_MSG_EQ (port, 8080, "leaf-spine UDP port");
    NS_TEST_ASSERT_MSG_EQ (SueClient::LookupHostEndpoint (1, 99, ip, port), true, "overflow port uses 0");
    NS_TEST_ASSERT_MSG_EQ (ip, Ipv4Address ("10.0.1.1"), "fallback to only port");
    NS_TEST_ASSERT_MSG_EQ (SueClient::LookupHostEndpoint (5, 0, ip, port), false, "missing host");
  }
};

class PfcModeConfigTestCase : public TestCase
{
public:
  PfcModeConfigTestCase () : TestCase ("leaf-spine PFC mutually exclusive with CBFC") {}
private:
  virtual void DoRun (void)
  {
    SueSimulationConfig config;
    config.network.topologyType = "leaf-spine";
    config.cbfc.flowControl = "pfc";
    config.ValidateAndCalculate ();
    NS_TEST_ASSERT_MSG_EQ (config.cbfc.EnablePfc, true, "PFC on");
    NS_TEST_ASSERT_MSG_EQ (config.cbfc.EnableLinkCBFC, false, "CBFC off");
    NS_TEST_ASSERT_MSG_EQ (config.link.LinkDataRate, std::string ("400Gbps"), "400G port rate");
    NS_TEST_ASSERT_MSG_EQ (config.network.nXpus, 256, "256 hosts");
    NS_TEST_ASSERT_MSG_EQ (static_cast<uint32_t> (config.network.switchBufferMB * 10), 1792, "179.2 MB buffer");
  }
};

class PfcSharedBufferTestCase : public TestCase
{
public:
  PfcSharedBufferTestCase () : TestCase ("PFC shared buffer and pause threshold") {}
private:
  virtual void DoRun (void)
  {
    Ptr<SwitchSharedBuffer> buf = CreateObject<SwitchSharedBuffer> ();
    buf->SetCapacity (179200000);
    NS_TEST_ASSERT_MSG_EQ (buf->TryOccupy (1400000), true, "occupy 1.4MB");
    NS_TEST_ASSERT_MSG_EQ (buf->GetUsed (), 1400000, "used");
    buf->Release (1400000);
    NS_TEST_ASSERT_MSG_EQ (buf->GetUsed (), 0, "released");

    Ptr<PfcManager> pfc = CreateObject<PfcManager> ();
    pfc->SetEnabled (true);
    pfc->SetSharedBuffer (buf);
    pfc->SetHeadroomBytes (50000);
    bool paused = false;
    pfc->SetSendPauseCallback ([&paused] (bool p) { paused = p; });
    NS_TEST_ASSERT_MSG_EQ (pfc->OnIngressEnqueue (1000), true, "small enqueue");
    NS_TEST_ASSERT_MSG_EQ (paused, false, "no pause on small occupancy");

    FlowCompletionTracker::Get ().Reset ();
    FlowCompletionTracker::Get ().RecordGenerated (0, 1, 7168, Seconds (0));
    FlowCompletionTracker::Get ().RecordGenerated (0, 1, 7168, NanoSeconds (100));
    FlowCompletionTracker::Get ().RecordReceived (0, 1, 4000, MicroSeconds (10));
    NS_TEST_ASSERT_MSG_EQ (FlowCompletionTracker::Get ().GetFlowsCompleted (), 0, "flow incomplete");
    FlowCompletionTracker::Get ().RecordReceived (0, 1, 7168 + 7168 - 4000, MicroSeconds (12));
    NS_TEST_ASSERT_MSG_EQ (FlowCompletionTracker::Get ().GetFlowCount (), 1, "one src-dst flow");
    NS_TEST_ASSERT_MSG_EQ (FlowCompletionTracker::Get ().GetFlowsCompleted (), 1, "flow complete");
    NS_TEST_ASSERT_MSG_EQ_TOL (FlowCompletionTracker::Get ().GetMaxFctNs (), 12000.0, 1.0, "max FCT from first gen to last recv");

    FlowCompletionTracker::Get ().RecordGenerated (0, 2, 100, Seconds (0));
    FlowCompletionTracker::Get ().RecordReceived (0, 2, 100, MicroSeconds (5));
    NS_TEST_ASSERT_MSG_EQ (FlowCompletionTracker::Get ().GetFlowCount (), 2, "two dests are two flows");
    NS_TEST_ASSERT_MSG_EQ (FlowCompletionTracker::Get ().GetFlowsCompleted (), 2, "both flows complete");
    NS_TEST_ASSERT_MSG_EQ_TOL (FlowCompletionTracker::Get ().GetMaxFctNs (), 12000.0, 1.0, "max still 12us");
  }
};

PointToPointSueTestSuite::PointToPointSueTestSuite ()
  : TestSuite ("point-to-point-sue", Type::UNIT)
{
  AddTestCase (new PointToPointSueTestCase, Duration::QUICK);
  AddTestCase (new LeafSpineConfigTestCase, Duration::QUICK);
  AddTestCase (new HostEndpointLookupTestCase, Duration::QUICK);
  AddTestCase (new PfcModeConfigTestCase, Duration::QUICK);
  AddTestCase (new PfcSharedBufferTestCase, Duration::QUICK);
}

static PointToPointSueTestSuite g_pointToPointSueTestSuite;

} // namespace ns3
