/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Copyright 2025 SUE-Sim Contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include "sue-client.h"
#include "ns3/sue-header.h"
#include "ns3/core-module.h"
#include "ns3/log.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/simulator.h"
#include "ns3/point-to-point-net-device.h"
#include "ns3/random-variable-stream.h"
#include "ns3/performance-logger.h"
#include "sue-utils.h"
#include "flow-completion-tracker.h"
#include <algorithm>
#include <sstream>


namespace ns3 {

std::map<Ipv4Address, Mac48Address> SueClient::s_ipToMacMap;
std::vector<std::vector<std::pair<Ipv4Address, uint16_t>>> SueClient::s_hostEndpoints;
NS_LOG_COMPONENT_DEFINE("SueClientApplication");
NS_OBJECT_ENSURE_REGISTERED(SueClient);

TypeId SueClient::GetTypeId(void) {
    static TypeId tid = TypeId("ns3::SueClient")
        .SetParent<Application>()
        .SetGroupName("Applications")
        .AddConstructor<SueClient>()
        .AddAttribute("TransactionSize", "Size of a single transaction in bytes.",
                      UintegerValue(128), MakeUintegerAccessor(&SueClient::m_transactionSize), 
                      MakeUintegerChecker<uint32_t>())
        // .AddAttribute("RTO", "Retransmission Timeout.",
        //               TimeValue(MilliSeconds(200)), MakeTimeAccessor(&SueClient::m_rto), 
        //               MakeTimeChecker())
        .AddAttribute("MaxBurstSize", "Maximum packed burst size in bytes",
                      UintegerValue(2048), 
                      MakeUintegerAccessor(&SueClient::m_maxBurstSize),
                      MakeUintegerChecker<uint32_t>())
        .AddAttribute("SchedulingInterval", "Time between queue processing cycles",
                      TimeValue(NanoSeconds(10)),  // Scheduling interval 10ns
                      MakeTimeAccessor(&SueClient::m_schedulingInterval),
                      MakeTimeChecker())
        .AddAttribute("vcNum","Number of VCs, should match link layer settings",
                      UintegerValue(4),
                      MakeUintegerAccessor(&SueClient::m_vcNum),
                      MakeUintegerChecker<uint32_t>())
        .AddAttribute("DestQueueMaxBytes", "Destination queue maximum size in bytes (default: 30KB)",
                      UintegerValue(30 * 1024),
                      MakeUintegerAccessor(&SueClient::m_destQueueMaxBytes),
                      MakeUintegerChecker<uint32_t>())
        .AddAttribute("PackingDelayPerPacket",
                      "Packing Delay Per Packet",
                      TimeValue(NanoSeconds(3)),
                      MakeTimeAccessor(&SueClient::m_packingDelayPerPacket),
                      MakeTimeChecker())
        .AddAttribute("ClientStatInterval",
                      "Client Statistic Interval",
                      StringValue("10us"), // Default: 10 microseconds
                      MakeStringAccessor(&SueClient::m_clientStatIntervalString),
                      MakeStringChecker())
        .AddAttribute("AdditionalHeaderSize",
                      "Additional header size for capacity reservation in bytes",
                      UintegerValue(44),
                      MakeUintegerAccessor(&SueClient::m_additionalHeaderSize),
                      MakeUintegerChecker<uint32_t>())
        .AddAttribute("WqeSize",
                      "Bytes sent for one dest flow before round-robin to the next flow",
                      UintegerValue(64 * 1024),
                      MakeUintegerAccessor(&SueClient::m_wqeSize),
                      MakeUintegerChecker<uint32_t>());
    return tid;
}

SueClient::SueClient()
    : m_currentQueueIt(m_destQueues.end()),  // Initialize as end
      m_maxBurstSize(2048),
      m_psn(0),
      m_packetsSent(0),
      m_acksReceived(0),
      m_nodeId(0),
      m_xpuId(0),
      m_lastDeviceIndex(0),
      m_waitingStartTime(Time(0)),
      m_vcNum(4),
      m_destQueueMaxBytes(30 * 1024), // Default 30KB
      m_clientStatInterval(MicroSeconds(10)),
      m_clientStatIntervalString("10us"),
      m_packingDelayPerPacket("3ns"),
      m_loggingEnabled(true),
      m_deviceId(0),
      m_sueId(0),
      m_portsPerSue(1),
      m_lastUsedDeviceIndex(0),
      m_additionalHeaderSize(44),  // Default: 44 bytes
      m_wqeSize(64 * 1024),
      m_rrIndex(0),
      m_wqePackSeq(0)
{
    m_rand = CreateObject<UniformRandomVariable>();
}

SueClient::~SueClient() {}

void SueClient::DoDispose(void) { 
    Application::DoDispose(); 
}


void SueClient::SetXpuInfo(uint32_t xpuId, uint32_t deviceId) {
    m_xpuId = xpuId;
    m_deviceId = deviceId;
}

// Set SUE managed devices
void SueClient::SetManagedDevices(const std::vector<Ptr<PointToPointSueNetDevice>>& managedDevices) {
    m_managedDevices = managedDevices;
    m_portsPerSue = managedDevices.size();
    m_lastUsedDeviceIndex = 0;

    NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                << "] Configured to manage " << m_portsPerSue << " devices");
}

// Set SUE identifier
void SueClient::SetSueId(uint32_t sueId) {
    m_sueId = sueId;
}

void SueClient::StartApplication(void) {
    m_nodeId = GetNode()->GetId();

    // Convert client stat interval string to Time for compatibility
    if (!m_clientStatIntervalString.empty())
    {
        try
        {
            // Convert "us" to ns3 compatible format
            std::string timeStr = m_clientStatIntervalString;
            if (timeStr.find("us") != std::string::npos)
            {
                // Convert microseconds to nanoseconds for ns3 compatibility
                size_t pos = timeStr.find("us");
                std::string number = timeStr.substr(0, pos);
                try
                {
                    double value = std::stod(number);
                    timeStr = std::to_string(static_cast<uint64_t>(value * 1000)) + "ns";
                }
                catch (...)
                {
                    timeStr = "10000ns"; // Default 10 microseconds in nanoseconds
                }
            }
            m_clientStatInterval = Time(timeStr);
            NS_LOG_INFO("Client stat interval set to: " << m_clientStatIntervalString << " (" << m_clientStatInterval.GetNanoSeconds() << " ns)");
        }
        catch (const std::exception& e)
        {
            NS_LOG_WARN("Invalid client stat interval format: " << m_clientStatIntervalString << ", using default value");
            m_clientStatInterval = MilliSeconds(10);
        }
    }

    Ptr<Node> node = GetNode();
    Ptr<Ipv4> ipv4 = node->GetObject<Ipv4>();
    TypeId tid = TypeId::LookupByName("ns3::UdpSocketFactory");
    
    // Fix: Only bind SUE managed devices, not all PointToPointSueNetDevice devices
    if (m_managedDevices.empty()) {
        // Compatible with legacy mode: If no managed devices set, use original logic
        NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] No managed devices set, using legacy mode");

        for (uint32_t i = 0; i < node->GetNDevices(); ++i) {
            Ptr<NetDevice> dev = node->GetDevice(i);
            Ptr<PointToPointSueNetDevice> p2pDev = DynamicCast<PointToPointSueNetDevice>(dev);
            if (p2pDev) {
                m_p2pDevices.push_back(p2pDev); // Store device pointer

                Ptr<Socket> newSocket = Socket::CreateSocket(node, tid);
                newSocket->BindToNetDevice(p2pDev);

                newSocket->SetRecvCallback(MakeCallback(&SueClient::HandleRead, this));

                m_deviceSockets[p2pDev] = newSocket;
                NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] Created and bound socket to specific Device " << p2pDev->GetIfIndex());
            }
        }
    } else {
        // New mode: Only bind SUE-managed devices
        NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                    << "] Binding sockets to " << m_managedDevices.size() << " managed devices");

        for (size_t i = 0; i < m_managedDevices.size(); ++i) {
            Ptr<PointToPointSueNetDevice> p2pDev = m_managedDevices[i];
            if (p2pDev) {
                // Verify device belongs to current node
                if (p2pDev->GetNode() != node) {
                    NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                                << "] Device " << p2pDev->GetIfIndex() << " does not belong to this node, skipping");
                    continue;
                }

                m_p2pDevices.push_back(p2pDev);

                Ptr<Socket> newSocket = Socket::CreateSocket(node, tid);
                newSocket->BindToNetDevice(p2pDev);

                // Get IP address corresponding to device for binding
                Ptr<Ipv4> ipv4 = node->GetObject<Ipv4>();
                if (!ipv4) {
                    NS_LOG_ERROR("Node has no IPv4 stack");
                    continue;
                }

                int32_t interfaceIndex = ipv4->GetInterfaceForDevice(p2pDev);
                if (interfaceIndex == -1) {
                    NS_LOG_ERROR("Failed to get interface for device " << p2pDev->GetIfIndex());
                    continue;
                }

                Ipv4Address deviceIp;
                try {
                    Ipv4InterfaceAddress interfaceAddr = ipv4->GetAddress(interfaceIndex, 0);
                    deviceIp = interfaceAddr.GetLocal();
                    if (deviceIp == Ipv4Address::GetZero()) {
                        NS_LOG_ERROR("Invalid interface address for device " << p2pDev->GetIfIndex());
                        continue;
                    }
                } catch (...) {
                    NS_LOG_ERROR("Exception getting interface address for device " << p2pDev->GetIfIndex());
                    continue;
                }

                newSocket->SetRecvCallback(MakeCallback(&SueClient::HandleRead, this));

                m_deviceSockets[p2pDev] = newSocket;
                NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                            << "] Created and bound socket to Device " << p2pDev->GetIfIndex()
                            << " (IP: " << deviceIp << ", Port: auto-assigned)");
            }
        }
    }
    
        
    if (m_rand)
    {
        m_rand->SetStream (2000 + m_xpuId * 16 + m_sueId);
    }
    ScheduleNextSend();

  
    // Note: Packing log files are now managed by PerformanceLogger, no need to create separately here
}

// void
// SueClient::ChangeDataRate(double newRatePercent) {
//     // Iterate through all applications on the node
//     for (uint32_t i = 0; i < node->GetNApplications(); ++i)
//     {
//         Ptr<Application> app = node->GetApplication(i);
//         Ptr<OnOffApplication> onoffApp = DynamicCast<OnOffApplication>(app);
//         if (onoffApp)
//         {
            
//             // NS_LOG_INFO("Found OnOffApplication "<< app->GetInstanceTypeId().GetName() <<" on node " << node->GetId());
//             Simulator::ScheduleNow(&SueClient::ChangeDataRate, onoffApp);
//             // onoffApp->SetAttribute("DataRate", StringValue("0.1bps"));
//             // NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] APP Pausing");
//         }
//     }

//     onoffapp->SetAttribute("DataRate", StringValue("0bps"));
//     // onoffapp->SetAttribute("PacketSize", UintegerValue(1));  // Explicitly set packet size to 0
//     // onoffapp->SetAttribute("OnTime", StringValue("ns3::ConstantRandomVariable[Constant=0]"));     // Ensure no transmission
//     // onoffapp->SetAttribute("OffTime", StringValue("ns3::ConstantRandomVariable[Constant=1]")); // Long off time
//     NS_LOG_INFO(Simulator::Now().GetSeconds() << "s APP Pausing");
// }

void SueClient::SetLoggingEnabled(bool enabled)
{
  NS_LOG_FUNCTION(this << enabled);
  m_loggingEnabled = enabled;
}

void SueClient::SetGlobalIpMacMap(const std::map<Ipv4Address, Mac48Address>& map){
    s_ipToMacMap = map;
}

void
SueClient::SetHostEndpoints (const std::vector<std::vector<std::pair<Ipv4Address, uint16_t>>>& endpoints)
{
    s_hostEndpoints = endpoints;
}

bool
SueClient::LookupHostEndpoint (uint32_t destXpuId, uint32_t destPortIdx,
                               Ipv4Address& ip, uint16_t& port)
{
    if (destXpuId >= s_hostEndpoints.size () || s_hostEndpoints[destXpuId].empty ())
    {
        return false;
    }
    const auto& ports = s_hostEndpoints[destXpuId];
    if (destPortIdx >= ports.size ())
    {
        destPortIdx = 0;
    }
    ip = ports[destPortIdx].first;
    port = ports[destPortIdx].second;
    return true;
}


    // Cancel all log events
void SueClient::CancelAllLogEvents() {
    NS_LOG_FUNCTION(this);
    // Disable logging first
    SetLoggingEnabled(false);

    // Cancel own log statistics events
    if (m_logClientStatisticsEvent.IsPending()) {
        Simulator::Cancel(m_logClientStatisticsEvent);
        NS_LOG_INFO("Cancelled client log statistics event");
    }

    // Disable statistics only for devices managed by this SUE
    for (size_t i = 0; i < m_managedDevices.size(); ++i) {
        Ptr<PointToPointSueNetDevice> p2pDev = m_managedDevices[i];
        if (p2pDev) {
            // Verify device belongs to current node before disabling
            if (p2pDev->GetNode() == GetNode()) {
                // Use Config::Set to disable logging for this specific device
                std::ostringstream configPath;
                configPath << "/NodeList/" << GetNode()->GetId()
                           << "/DeviceList/" << p2pDev->GetIfIndex()
                           << "/$ns3::PointToPointSueNetDevice/StatLoggingEnabled";
                Config::Set(configPath.str(), BooleanValue(false));

                NS_LOG_INFO("Disabled statistics for managed device " << p2pDev->GetIfIndex()
                           << " (Node " << GetNode()->GetId() << ")");
            }
        }
    // Also disable statistics for switch devices
    // Find all switch devices in the system
    for (uint32_t nodeId = 0; nodeId < NodeList::GetNNodes(); ++nodeId) {
            Ptr<Node> node = NodeList::GetNode(nodeId);
            for (uint32_t j = 0; j < node->GetNDevices(); ++j) {
                Ptr<NetDevice> dev = node->GetDevice(j);
                Ptr<PointToPointSueNetDevice> switchP2pDev =
                    DynamicCast<PointToPointSueNetDevice>(dev);

                if (switchP2pDev) {
                    // Try to convert address to Mac48Address
                    Mac48Address macAddr = Mac48Address::ConvertFrom(switchP2pDev->GetAddress());
                    if (switchP2pDev->IsSwitchDevice(macAddr)) {
                        std::ostringstream switchConfigPath;
                        switchConfigPath << "/NodeList/" << nodeId
                                            << "/DeviceList/" << switchP2pDev->GetIfIndex()
                                            << "/$ns3::PointToPointSueNetDevice/StatLoggingEnabled";
                        Config::Set(switchConfigPath.str(), BooleanValue(false));

                        NS_LOG_INFO("Disabled statistics for connected switch device "
                                    << switchP2pDev->GetIfIndex()
                                    << " (Switch Node " << nodeId << ")");
                    }
                }
            }
        }
    }

    NS_LOG_INFO (Simulator::Now () << " Disabled statistics for " << m_managedDevices.size ()
                 << " managed devices by XPU" << m_xpuId << " SUE" << m_sueId);
}




void SueClient::AddTransaction(Ptr<Packet> transaction, uint32_t destXpuId) {
    // Extract SUE header information to get VC ID
    SueHeader sueHeader;
    transaction->PeekHeader(sueHeader);
    uint8_t vcId = sueHeader.GetVc();

    // Create new composite key: VC ID + destination XPU ID
    Destination key(destXpuId, vcId);
    auto& queueInfo = m_destQueues[key];
    RegisterRrDest (destXpuId);

    // Check destination queue byte-level capacity limit
    uint32_t packetSize = transaction->GetSize();
    if (queueInfo.currentBurstSize + packetSize > m_destQueueMaxBytes) {
        // Log destination queue full drop (event-driven)
        Ptr<Packet> dropPacket = Create<Packet>(packetSize);
        SueStatsUtils::ProcessPacketDropStats(dropPacket, m_xpuId, 0, "DestQueueFull");
        NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] Destination queue for XPU" << destXpuId
                   << "-VC" << (uint32_t)vcId << " is full (" << queueInfo.currentBurstSize << " + " << packetSize << " > " << m_destQueueMaxBytes << " bytes)! Dropping transaction packet.");
        return; // Drop packet
    }

    // Record enqueue timestamp
    Time enqueueTime = Simulator::Now();
    queueInfo.queue.push(std::make_pair(enqueueTime, transaction));
    queueInfo.currentBurstSize += packetSize;
    m_rrPendingPkts[destXpuId]++;

    // Trigger destination queue statistics (event-driven) - after enqueue
    SueStatsUtils::ProcessDestinationQueueStats(m_xpuId, m_sueId, destXpuId, vcId,
                                               queueInfo.currentBurstSize, m_destQueueMaxBytes);

    // If current iterator is not set and queue is not empty, set iterator
    if (m_currentQueueIt == m_destQueues.end() && !m_destQueues.empty()) {
        m_currentQueueIt = m_destQueues.begin();
    }
}


void SueClient::ScheduleNextSend() {
    // Keep sending after traffic generation (and stat logging) stops, so
    // queued messages still drain. The generator disables logging when it
    // finishes injecting, which previously also halted this scheduler.
    if (m_loggingEnabled || HasPendingTransactions ()) {
        m_schedulerEvent = Simulator::Schedule(m_schedulingInterval, &SueClient::ScheduleNextSend, this);
    }

    if (m_destQueues.empty() || m_rrDests.empty()) {
        return;
    }

    // One source RR-schedules dest flows. Each turn posts one WQE (64KB by
    // default) of a flow, then the next flow's WQE. Finished flows are skipped.
    m_wqePackSeq = 0;
    uint32_t wqeBytes = m_wqeSize == 0 ? 0xffffffffu : m_wqeSize;
    uint32_t n = static_cast<uint32_t> (m_rrDests.size ());
    // One WQE (up to 64KB) of the current dest, then rotate. If that dest
    // finishes, immediately try the next dest's WQE in this same tick.
    for (uint32_t i = 0; i < n; ++i)
    {
        uint32_t destXpu = m_rrDests[m_rrIndex];
        m_rrIndex = (m_rrIndex + 1) % n;
        if (!DestHasPending (destXpu))
        {
            continue;
        }
        uint32_t sent = SendWqeForDest (destXpu, wqeBytes);
        if (sent == 0)
        {
            continue;
        }
        if (DestHasPending (destXpu))
        {
            return;
        }
        // Flow finished: schedule the next dest's 64KB now.
    }
}

void
SueClient::RegisterRrDest (uint32_t destXpuId)
{
    if (m_rrDestSet.count (destXpuId) != 0)
    {
        return;
    }
    m_rrDestSet.insert (destXpuId);
    if (m_rrDests.empty ())
    {
        m_rrDests.push_back (destXpuId);
        m_rrIndex = 0;
        return;
    }
    uint32_t pos = m_rand->GetInteger (0, static_cast<uint32_t> (m_rrDests.size ()));
    m_rrDests.insert (m_rrDests.begin () + pos, destXpuId);
    if (pos <= m_rrIndex)
    {
        m_rrIndex++;
    }
}

bool
SueClient::DestHasPending (uint32_t destXpuId) const
{
    auto it = m_rrPendingPkts.find (destXpuId);
    return it != m_rrPendingPkts.end () && it->second > 0;
}

bool
SueClient::SelectQueueForDest (uint32_t destXpuId, Destination& outDest)
{
    Time maxWait = Seconds (0);
    std::vector<Destination> ties;
    Time now = Simulator::Now ();
    bool found = false;
    for (const auto& kv : m_destQueues)
    {
        if (kv.first.destXpuId != destXpuId || kv.second.queue.empty ())
        {
            continue;
        }
        Time wait = now - kv.second.queue.front ().first;
        if (!found || wait > maxWait)
        {
            found = true;
            maxWait = wait;
            ties.clear ();
            ties.push_back (kv.first);
        }
        else if (wait == maxWait)
        {
            ties.push_back (kv.first);
        }
    }
    if (ties.empty ())
    {
        return false;
    }
    uint32_t idx = 0;
    if (ties.size () > 1)
    {
        idx = m_rand->GetInteger (0, static_cast<uint32_t> (ties.size () - 1));
    }
    outDest = ties[idx];
    return true;
}

uint32_t
SueClient::SendWqeForDest (uint32_t destXpuId, uint32_t wqeBytes)
{
    uint32_t remaining = wqeBytes;
    uint32_t sent = 0;
    while (remaining > 0)
    {
        Destination dest;
        if (!SelectQueueForDest (destXpuId, dest))
        {
            break;
        }
        uint32_t got = TrySendFromDestQueue (dest, remaining);
        if (got == 0)
        {
            break;
        }
        sent += got;
        if (got >= remaining)
        {
            break;
        }
        remaining -= got;
    }
    return sent;
}

uint32_t
SueClient::TrySendFromDestQueue (const Destination& dest, uint32_t maxPayloadBytes)
{
    auto it = m_destQueues.find (dest);
    if (it == m_destQueues.end () || it->second.queue.empty ())
    {
        return 0;
    }
    auto& queueInfo = it->second;

    std::vector<DeviceCapacityInfo> deviceCapacities = GetDeviceCapacities ();
    if (deviceCapacities.empty ())
    {
        return 0;
    }

    Ptr<PointToPointSueNetDevice> maxCapacityDevice = nullptr;
    uint32_t maxDeviceCapacity = 0;
    uint8_t maxCapacityDeviceIndex = 0;
    for (const auto& capacityInfo : deviceCapacities)
    {
        if (dest.vcId < capacityInfo.vcCapacities.size ())
        {
            uint32_t deviceVcCapacity = capacityInfo.vcCapacities[dest.vcId];
            if (deviceVcCapacity > maxDeviceCapacity)
            {
                maxDeviceCapacity = deviceVcCapacity;
                maxCapacityDevice = capacityInfo.device;
                maxCapacityDeviceIndex = capacityInfo.deviceIndex;
            }
        }
    }

    if (maxDeviceCapacity == 0 || !maxCapacityDevice)
    {
        return 0;
    }

    SueHeader sueHeader;
    uint32_t sueHeaderSize = sueHeader.GetSerializedSize ();
    uint32_t packUnit = m_transactionSize;
    if (m_maxBurstSize > 0 && m_maxBurstSize < packUnit)
    {
        packUnit = m_maxBurstSize;
    }
    if (packUnit == 0)
    {
        packUnit = 1;
    }

    uint32_t maxPacketsToPack = 0;
    while (maxDeviceCapacity > packUnit + sueHeaderSize + m_additionalHeaderSize)
    {
        maxPacketsToPack += 1;
        maxDeviceCapacity = maxDeviceCapacity - (packUnit + sueHeaderSize + m_additionalHeaderSize);
    }
    if (maxPacketsToPack == 0)
    {
        return 0;
    }

    uint32_t maxByWqe = maxPayloadBytes / packUnit;
    if (maxByWqe == 0 && maxPayloadBytes > 0)
    {
        maxByWqe = 1;
    }
    maxPacketsToPack = std::min (maxPacketsToPack, maxByWqe);
    maxPacketsToPack = std::min (maxPacketsToPack, static_cast<uint32_t> (queueInfo.queue.size ()));
    if (maxPacketsToPack == 0)
    {
        return 0;
    }

    NS_LOG_INFO (Simulator::Now ().GetSeconds () << "s [XPU" << m_xpuId
                 << "] RR dest " << dest.destXpuId << " VC" << (uint32_t) dest.vcId
                 << " device " << (uint32_t) maxCapacityDeviceIndex
                 << " pack up to " << maxPacketsToPack << " packets (WQE remaining "
                 << maxPayloadBytes << ")");

    std::vector<Ptr<Packet>> packedPackets = SmartPacking (dest, maxPacketsToPack);
    if (packedPackets.empty ())
    {
        return 0;
    }

    uint32_t scheduledPayload = 0;
    uint32_t targetXpu = dest.destXpuId;
    Time processingDelay = m_packingDelayPerPacket;

    for (size_t i = 0; i < packedPackets.size (); ++i)
    {
        Ptr<Packet> packedPacket = packedPackets[i];
        uint32_t packetSize = packedPacket->GetSize ();
        uint32_t payloadSize = packetSize > 8 ? packetSize - 8 : packetSize;
        if (scheduledPayload > 0 && scheduledPayload + payloadSize > maxPayloadBytes)
        {
            break;
        }

        SueHeader pktHeader;
        packedPacket->PeekHeader (pktHeader);
        uint8_t vcId = pktHeader.GetVc ();
        Ptr<PointToPointSueNetDevice> currentDevice = maxCapacityDevice;
        NS_ASSERT_MSG (currentDevice, "Pre-selected device is null!");

        auto queueManager = currentDevice->GetQueueManager ();
        NS_ASSERT_MSG (queueManager, "Queue manager is null for pre-selected device!");
        if (!queueManager->ReserveVcCapacity (vcId, packetSize))
        {
            break;
        }

        uint32_t selectedPort = currentDevice->GetIfIndex ();
        uint32_t destPortIdx = selectedPort > 0 ? selectedPort - 1 : 0;
        Ipv4Address remoteIp;
        uint16_t remotePort = 8080;
        if (!LookupHostEndpoint (targetXpu, destPortIdx, remoteIp, remotePort))
        {
            std::ostringstream ipStream;
            ipStream << "10." << (targetXpu + 1) << "." << selectedPort << ".1";
            remoteIp = Ipv4Address (ipStream.str ().c_str ());
            remotePort = static_cast<uint16_t> (8080 + destPortIdx);
        }

        InetSocketAddress remoteAddr (remoteIp, remotePort);
        auto socketIt = m_deviceSockets.find (currentDevice);
        if (socketIt == m_deviceSockets.end ())
        {
            NS_LOG_WARN ("No socket found for selected device");
            queueManager->ReleaseVcCapacity (vcId, packetSize);
            continue;
        }
        Ptr<Socket> sendingSocket = socketIt->second;
        m_wqePackSeq++;
        Time sendDelay = processingDelay * m_wqePackSeq;
        Simulator::Schedule (sendDelay, &SueClient::DoSendBurst, this,
                             packedPacket, sendingSocket, remoteAddr, dest, currentDevice);
        PopTransactionsFromQueue (dest, AnalyzeTransactionCount (packedPacket));
        scheduledPayload += payloadSize;
        if (scheduledPayload >= maxPayloadBytes)
        {
            break;
        }
    }
    return scheduledPayload;
}

void SueClient::DoSendBurst(Ptr<Packet> burstPacket, Ptr<Socket> sendingSocket, InetSocketAddress remoteAddr, const Destination& dest, Ptr<PointToPointSueNetDevice> device){
    // EthernetHeader will be added in link layer Send method
    // Link layer extracts destination IP from IPv4 header and queries corresponding MAC address

    // Validate socket state
    if (!ValidateSocketState(sendingSocket, "Before sending")) {
        NS_LOG_ERROR("Socket validation failed, aborting send");
        return;
    }

    // Detailed pre-send logging
    NS_LOG_DEBUG(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                 << "] Attempting to send " << burstPacket->GetSize()
                 << " bytes to XPU" << dest.destXpuId);

    // Validate target XPU is valid
    if (dest.destXpuId == 0xFFFFFFFF) { // Use invalid value to indicate unset
        NS_LOG_ERROR("Invalid destination XPU ID: " << dest.destXpuId);
        return;
    }

    // Calculate transaction count in packet and use directly for credit return
    uint32_t transactionCount = AnalyzeTransactionCount(burstPacket);
    NS_LOG_DEBUG("Packet contains " << transactionCount << " transactions, restoring " << transactionCount << " credits");

    // Extract VC ID for capacity management
    SueHeader sueHeader;
    burstPacket->PeekHeader(sueHeader);
    uint8_t vcId = sueHeader.GetVc();
    uint32_t packetSize = burstPacket->GetSize();

    int32_t result = sendingSocket->SendTo(burstPacket, 0, remoteAddr);

    if (result >= 0) {  // Send successful
        m_psn++;
        m_packetsSent++;
        NS_LOG_DEBUG(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                     << "] Successfully sent " << result << " bytes to XPU"
                     << dest.destXpuId << " (PSN: " << (m_psn-1) << ")");

        // Queue items were already popped when this send was scheduled so the
        // WQE/RR loop can move on to the next 64KB of this or another flow.

        // Release reserved VC capacity
        if (device) {
            auto queueManager = device->GetQueueManager();
            if (queueManager) {
                queueManager->ReleaseVcCapacity(vcId, packetSize);
            }
        }

        NS_LOG_DEBUG("Successfully sent " << transactionCount << " transactions for SUE " << m_sueId);
    } else {
        // Also release reserved VC capacity on send failure
        if (device) {
            auto queueManager = device->GetQueueManager();
            if (queueManager) {
                queueManager->ReleaseVcCapacity(vcId, packetSize);
            }
        }
        // Detailed error handling
        std::string errorMsg;
        switch (result) {
            case -1:
                errorMsg = "Socket error (possibly not connected or invalid address)";
                break;
            default:
                errorMsg = "Unknown error code: " + std::to_string(result);
                break;
        }

        NS_LOG_ERROR(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                    << "] Send FAILED to XPU" << dest.destXpuId
                    << " - Error: " << errorMsg
                    << " (Packet size: " << burstPacket->GetSize() << " bytes)");

        // Log detailed network status information
        LogNetworkState(dest);

        // Improved error recovery: retry instead of direct exit
        NS_LOG_WARN("Send failed, will retry later instead of exiting");

        // TODO: Implement better error recovery mechanism
        // 1. Re-queue packets
        // 2. Adjust send rate
        // 3. Try alternative routes
    }
}

void SueClient::StopApplication(void) {
    // Cancel scheduler events
    if (m_schedulerEvent.IsPending()) {
        Simulator::Cancel(m_schedulerEvent);
    }

    
    
    // // Cancel all retransmission events
    // for (auto& event : m_retransmitEvents) {
    //     Simulator::Cancel(event.second);
    // }
    // m_retransmitEvents.clear();
    
    for (auto const& pair : m_deviceSockets) {
        Ptr<Socket> socket = pair.second;
        if (socket) {
            socket->Close();
        }
    }
    m_deviceSockets.clear();
    
    NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "-SUE" << m_sueId << "] Summary: Sent "
               << m_packetsSent << " packets");

    std::cout << Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "-SUE" << m_sueId << "] Summary: Sent "
              << m_packetsSent << " packets" << std::endl;

    // Note: Packing log files are now managed by PerformanceLogger, no need to manually close
}

void SueClient::HandleRead(Ptr<Socket> socket) {
    Ptr<Packet> packet;
    Address from;
    while ((packet = socket->RecvFrom(from))) {
        if (packet->GetSize() >= 8) {
            SueHeader responseHeader;
            packet->RemoveHeader(responseHeader);
            uint16_t ackedPsn = responseHeader.GetRpsn();
            NS_LOG_INFO("[Xpu" << m_xpuId << "] At " 
                      << Simulator::Now().GetSeconds() 
                      << "s received ACK for PSN " << ackedPsn);
            m_acksReceived++;          
            // // If this ACK is for the packet we're waiting for, cancel the corresponding retransmission timer
            // if (m_retransmitEvents.count(ackedPsn)) {
            //     Simulator::Cancel(m_retransmitEvents[ackedPsn]);
            //     m_retransmitEvents.erase(ackedPsn);
            //     m_inflightPackets.erase(ackedPsn);
            //     m_acksReceived++;
            // }
        }
    }
}

// void SueClient::Retransmit(uint16_t psnToRetransmit) {
//     // Check if this packet is still in flight
//     if (m_inflightPackets.count(psnToRetransmit)) {
//         Ptr<Packet> packetToResend = m_inflightPackets[psnToRetransmit]->Copy();
//         m_socket->Send(packetToResend);
//         NS_LOG_WARN("[Client " << m_nodeId << "] At " 
//                    << Simulator::Now().GetSeconds() 
//                    << "s RTO expired! Retransmitting PSN " << psnToRetransmit);
        
//         // Reset the packet's retransmission timer
//         EventId rtxEvent = Simulator::Schedule(m_rto, &SueClient::Retransmit, this, psnToRetransmit);
//         m_retransmitEvents[psnToRetransmit] = rtxEvent;
//     }
// }

// Round-robin device selection
Ptr<PointToPointSueNetDevice> SueClient::SelectDeviceByRoundRobin() {
    if (m_managedDevices.empty()) {
        NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                    << "] No managed devices available");
        return nullptr;
    }

    // Round-robin device selection: start from last used index
    uint32_t deviceIndex = m_lastUsedDeviceIndex % m_portsPerSue;
    Ptr<PointToPointSueNetDevice> selectedDevice = m_managedDevices[deviceIndex];

    // Update index for next use
    m_lastUsedDeviceIndex = (deviceIndex + 1) % m_portsPerSue;

    NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                << "] Selected device " << selectedDevice->GetIfIndex()
                << " by round-robin (index " << deviceIndex << ", next will be "
                << m_lastUsedDeviceIndex << ")");

    return selectedDevice;
}

Ptr<PointToPointSueNetDevice> SueClient::SelectDeviceByVcCapacity(uint32_t packetSize, uint8_t vcId) {
    if (m_managedDevices.empty()) {
        NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                    << "] No managed devices available");
        return nullptr;
    }

    // Start from last used device index, check each device's VC capacity in round-robin order
    for (uint32_t i = 0; i < m_portsPerSue; ++i) {
        uint32_t deviceIndex = (m_lastUsedDeviceIndex + i) % m_portsPerSue;
        Ptr<PointToPointSueNetDevice> device = m_managedDevices[deviceIndex];
        
        if (device) {
            // Try to reserve VC capacity
            auto queueManager = device->GetQueueManager();
            if (queueManager && queueManager->ReserveVcCapacity(vcId, packetSize)) {
                // Successfully reserved capacity, select this device
                m_lastUsedDeviceIndex = (deviceIndex + 1) % m_portsPerSue;
                
                NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                            << "] Selected and reserved device " << device->GetIfIndex()
                            << " with VC" << static_cast<uint32_t>(vcId) << " capacity " 
                            << packetSize << " bytes");
                
                return device;
            } else {
                NS_LOG_DEBUG(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                             << "] Device " << device->GetIfIndex() << " VC" << static_cast<uint32_t>(vcId)
                             << " failed to reserve " << packetSize << " bytes");
            }
        }
    }
    
    // All devices have insufficient VC capacity
    NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                << "] No device has sufficient VC" << static_cast<uint32_t>(vcId) 
                << " capacity for packet size " << packetSize);
    
    return nullptr;
}

void SueClient::PopTransactionsFromQueue(const Destination& dest, uint32_t count) {
    NS_LOG_FUNCTION(this << dest.destXpuId << static_cast<uint32_t>(dest.vcId) << count);
    
    auto it = m_destQueues.find(dest);
    if (it == m_destQueues.end()) {
        NS_LOG_WARN("Destination queue not found for XPU" << dest.destXpuId 
                    << "-VC" << static_cast<uint32_t>(dest.vcId));
        return;
    }
    
    auto& queueInfo = it->second;
    uint32_t removedCount = 0;
    
    // Remove specified number of transactions from the front of the queue
    while (removedCount < count && !queueInfo.queue.empty()) {
        auto frontItem = queueInfo.queue.front();
        Ptr<Packet> transaction = frontItem.second;
        
        // Reduce current burst size
        queueInfo.currentBurstSize -= transaction->GetSize();
        NS_ASSERT(queueInfo.currentBurstSize >= 0 && "currentBurstSize should not be negative");

        queueInfo.queue.pop(); // Remove from queue
        removedCount++;
        auto pendingIt = m_rrPendingPkts.find (dest.destXpuId);
        if (pendingIt != m_rrPendingPkts.end ())
        {
            if (pendingIt->second > 0)
            {
                pendingIt->second--;
            }
            if (pendingIt->second == 0)
            {
                m_rrPendingPkts.erase (pendingIt);
            }
        }

        // Trigger destination queue statistics (event-driven) - after dequeue
        SueStatsUtils::ProcessDestinationQueueStats(m_xpuId, m_sueId, dest.destXpuId, dest.vcId,
                                                   queueInfo.currentBurstSize, m_destQueueMaxBytes);

        // Notify LoadBalancer that destination queue space is available
        if (m_destQueueSpaceCallback)
        {
            m_destQueueSpaceCallback (m_sueId, dest.destXpuId, dest.vcId);
        }
    }
    
    NS_LOG_INFO(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << " SUE" << m_sueId
                << "] Removed " << removedCount << " transactions from queue XPU" 
                << dest.destXpuId << "-VC" << static_cast<uint32_t>(dest.vcId)
                << " (remaining: " << queueInfo.queue.size() << ")");
}

// Socket state validation
bool SueClient::ValidateSocketState(Ptr<Socket> socket, const std::string& context) {
    if (!socket) {
        NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] " << context << ": Socket is null");
        return false;
    }

    // Try to get socket's local address to verify binding status
    Address localAddr;
    if (socket->GetSockName(localAddr) == 0) {
        InetSocketAddress inetLocalAddr = InetSocketAddress::ConvertFrom(localAddr);
        NS_LOG_DEBUG(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] " << context
                     << ": Socket bound to " << inetLocalAddr.GetIpv4() << ":" << inetLocalAddr.GetPort());
        return true;
    } else {
        NS_LOG_WARN(Simulator::Now().GetSeconds() << "s [XPU" << m_xpuId << "] " << context << ": Socket is not properly bound");
        return false;
    }
}

// Network state logging
void SueClient::LogNetworkState(const Destination& dest) {
    Ptr<Node> node = GetNode();
    Ptr<Ipv4> ipv4 = node->GetObject<Ipv4>();

    if (!ipv4) {
        NS_LOG_WARN("Node has no IPv4 stack");
        return;
    }

    NS_LOG_INFO("=== Network State for XPU" << m_xpuId << " SUE" << m_sueId << " ===");
    NS_LOG_INFO("Destination XPU: " << dest.destXpuId);

    // Display all interface information
    NS_LOG_INFO("  Node has " << ipv4->GetNInterfaces() << " interfaces:");
    for (uint32_t i = 0; i < ipv4->GetNInterfaces(); ++i) {
        if (ipv4->IsUp(i)) {
            Ipv4Address addr = ipv4->GetAddress(i, 0).GetLocal();
            Ipv4Mask mask = ipv4->GetAddress(i, 0).GetMask();
            NS_LOG_INFO("    Interface " << i << ": " << addr << "/" << mask << " (UP)");
        } else {
            NS_LOG_INFO("    Interface " << i << ": DOWN");
        }
    }

    Ipv4Address destIp;
    uint16_t destPort = 8080;
    if (LookupHostEndpoint (dest.destXpuId, 0, destIp, destPort))
    {
        Mac48Address destMac = GetMacForIp (destIp);
        NS_LOG_INFO ("Destination " << destIp << ":" << destPort
                     << " MAC for XPU" << dest.destXpuId << ": " << destMac);
    }

    // Check SUE managed device status
    NS_LOG_INFO("SUE Managed Devices: " << m_managedDevices.size());
    for (size_t i = 0; i < m_managedDevices.size(); ++i) {
        Ptr<PointToPointSueNetDevice> dev = m_managedDevices[i];
        if (dev) {
            NS_LOG_INFO("  Device " << dev->GetIfIndex() << ": " << dev->GetAddress());
        }
    }
}

Mac48Address
SueClient::GetMacForIp(Ipv4Address ip){
    auto it = s_ipToMacMap.find(ip);
    if (it != s_ipToMacMap.end()) {
        return it->second;
    }
    return Mac48Address::GetBroadcast(); // Use broadcast address if not found
}

// Packing function: pack transactions for specified destination queue, return multiple packed packets
// Note: Since destination queues are already keyed by {destXpuId, vcId}, this function no longer needs to group by VC
std::vector<Ptr<Packet>>
SueClient::Packing(const Destination& dest) {
    std::vector<Ptr<Packet>> packedPackets;

    // Get destination queue (already keyed by {destXpuId, vcId})
    auto it = m_destQueues.find(dest);
    if (it == m_destQueues.end()) {
        return packedPackets; // Return empty list
    }

    auto& queueInfo = it->second;

    if (queueInfo.queue.empty()) {
        return packedPackets; // Return empty list if queue is empty
    }

    // Record pending transaction info and timestamps, but don't remove from queue
    std::vector<std::pair<Time, Ptr<Packet>>> transactionsToProcess;

    // 1. Iterate through queue, extract all pending transactions (Peek not Pop)
    // Limit number of transactions to process to avoid excessive processing
    size_t maxTransactionsToProcess = std::min(static_cast<size_t>(50), queueInfo.queue.size());
    
    // Use temporary queue to iterate without modifying original queue
    std::queue<std::pair<Time, Ptr<Packet>>> tempQueue = queueInfo.queue;
    
    for (size_t i = 0; i < maxTransactionsToProcess && !tempQueue.empty(); ++i) {
        Time enqueueTime = tempQueue.front().first;
        Ptr<Packet> transaction = tempQueue.front().second;

        transactionsToProcess.emplace_back(enqueueTime, transaction);
        tempQueue.pop(); // Remove from temporary queue
        // Note: Don't pop original queue, don't modify currentBurstSize, don't modify queue
    }

    // 2. Create packed packets directly for current queue (already separated by VC)
    if (!transactionsToProcess.empty()) {
        // Store current batch transactions
        std::vector<Ptr<Packet>> currentBatch;
        uint32_t currentBatchSize = 0;
        uint32_t targetXpuId = dest.destXpuId; // Get directly from dest key
        uint8_t vcId = dest.vcId; // Get directly from dest key

        // 3. Process all transactions, batch by maximum burst size
        for (auto const& transItem : transactionsToProcess) {
            Time enqueueTime = transItem.first;
            Ptr<Packet> transaction = transItem.second;

            // Extract transaction information
            SueHeader sueHeader;
            transaction->PeekHeader(sueHeader);
            uint32_t transactionSize = transaction->GetSize();

            // Check if need to start new batch (exceeds max burst size or batch is not empty)
            if (currentBatchSize + transactionSize > m_maxBurstSize && !currentBatch.empty()) {
                // Create packed packet
                Ptr<Packet> packedPacket = CreateCombinedPacket(currentBatch, vcId, targetXpuId);
                if (packedPacket) {
                    packedPackets.push_back(packedPacket);
                }

                // Reset batch
                currentBatch.clear();
                currentBatchSize = 0;
            }

            // Remove SUE header and add payload to current batch
            Ptr<Packet> payloadPacket = transaction->Copy();
            payloadPacket->RemoveHeader(sueHeader);
            currentBatch.push_back(payloadPacket);
            currentBatchSize += transactionSize;
        }

        // 4. Process the last batch
        if (!currentBatch.empty()) {
            Ptr<Packet> packedPacket = CreateCombinedPacket(currentBatch, vcId, targetXpuId);
            if (packedPacket) {
                packedPackets.push_back(packedPacket);
            }
        }
    }

    NS_LOG_INFO("Packing: destination XPU" << dest.destXpuId << "-VC" << (uint32_t)dest.vcId
               << " processed " << transactionsToProcess.size()
               << " transactions into " << packedPackets.size() << " packed packets");

    // Store packing statistics for unified log writing
    if (!transactionsToProcess.empty()) {
        Time now = Simulator::Now();
        Time firstEnqueueTime = transactionsToProcess[0].first;
        int64_t waitTimeNs = (now - firstEnqueueTime).GetNanoSeconds();

        // Trigger packing delay statistics (event-driven)
        SueStatsUtils::ProcessPackDelayStats(m_xpuId, m_sueId, dest.destXpuId, dest.vcId, waitTimeNs);

        // Trigger packing number statistics (event-driven)
        SueStatsUtils::ProcessPackNumStats(m_xpuId, m_sueId, dest.destXpuId, dest.vcId, packedPackets.size());

        NS_LOG_DEBUG("Pack statistics triggered for XPU" << m_xpuId
                    << " - Delay: " << waitTimeNs << "ns, Packets: " << packedPackets.size()
                    << " (event-driven logging)");
    }

    return packedPackets;
}

// Helper function: create combined data packet
Ptr<Packet>
SueClient::CreateCombinedPacket(const std::vector<Ptr<Packet>>& payloads,
                                uint8_t vcId, uint32_t targetXpuId) {
    if (payloads.empty()) {
        return nullptr;
    }

    // Create empty combined packet
    Ptr<Packet> combinedPacket = Create<Packet>();

    // Concatenate all payload packets
    for (const auto& payload : payloads) {
        combinedPacket->AddAtEnd(payload);
    }

    // Create new SUE header
    SueHeader newHeader;
    newHeader.SetPsn(m_psn);
    newHeader.SetXpuId(targetXpuId);  // Set target XPU ID
    newHeader.SetVc(vcId);           // Set VC ID
    newHeader.SetOp(0);              // Data packet operation

    // Add SUE header
    combinedPacket->AddHeader(newHeader);

    // Keep the flow identity from the earliest fragment so src-dst FCT survives packing.
    Time earliest = Time::Max ();
    bool foundFct = false;
    FctTag keptTag;
    for (const auto& payload : payloads)
    {
        FctTag fctTag;
        if (payload->PeekPacketTag (fctTag))
        {
            if (!foundFct || fctTag.GetTimestamp () < earliest)
            {
                earliest = fctTag.GetTimestamp ();
                foundFct = true;
                keptTag = fctTag;
            }
        }
    }
    if (foundFct)
    {
        FctTag existing;
        combinedPacket->RemovePacketTag (existing);
        combinedPacket->AddPacketTag (keptTag);
    }

    return combinedPacket;
}

// Device capacity query function
std::vector<DeviceCapacityInfo>
SueClient::GetDeviceCapacities() {
    std::vector<DeviceCapacityInfo> deviceCapacities;

    for (uint32_t i = 0; i < m_managedDevices.size(); ++i) {
        DeviceCapacityInfo capacityInfo;
        capacityInfo.device = m_managedDevices[i];
        capacityInfo.deviceIndex = i;
        capacityInfo.totalCapacity = 0;
        capacityInfo.usedCapacity = 0;

        // Initialize VC capacities vector
        capacityInfo.vcCapacities.resize(m_vcNum, 0);

        if (capacityInfo.device) {
            auto queueManager = capacityInfo.device->GetQueueManager();
            if (queueManager) {
                for (uint8_t vcId = 0; vcId < m_vcNum; ++vcId) {
                    // Get available capacity for each VC
                    uint32_t availableCapacity = queueManager->GetVcAvailableCapacity(vcId);
                    capacityInfo.vcCapacities[vcId] = availableCapacity;
                    capacityInfo.totalCapacity += availableCapacity;

                    // Calculate used capacity as total - available for this device
                    // Note: This is a simplified calculation, actual implementation may vary
                    uint32_t maxVcCapacity = queueManager->GetVcQueueMaxBytes();
                    uint32_t usedVcCapacity = (availableCapacity < maxVcCapacity) ? (maxVcCapacity - availableCapacity) : 0;
                    capacityInfo.usedCapacity += usedVcCapacity;
                }
            }
        }

        deviceCapacities.push_back(capacityInfo);
    }

    return deviceCapacities;
}

// Smart packing function based on available device capacity
std::vector<Ptr<Packet>>
SueClient::SmartPacking(const Destination& dest, uint32_t maxPackets) {
    std::vector<Ptr<Packet>> packedPackets;

    // Get destination queue
    auto it = m_destQueues.find(dest);
    if (it == m_destQueues.end() || it->second.queue.empty()) {
        return packedPackets;
    }

    auto& queueInfo = it->second;

    // Use temporary queue to iterate without modifying original queue
    std::queue<std::pair<Time, Ptr<Packet>>> tempQueue = queueInfo.queue;

    std::vector<Ptr<Packet>> currentBatch;
    uint32_t currentBatchSize = 0;
    uint32_t transactionsProcessed = 0;

    while (!tempQueue.empty() && transactionsProcessed < maxPackets) {
        Time enqueueTime = tempQueue.front().first;
        Ptr<Packet> transaction = tempQueue.front().second;

        // Extract transaction information
        SueHeader sueHeader;
        transaction->PeekHeader(sueHeader);
        Ptr<Packet> payloadPeek = transaction->Copy();
        payloadPeek->RemoveHeader(sueHeader);
        uint32_t payloadSize = payloadPeek->GetSize();

        // Check if need to start new batch (exceeds max burst size or batch is not empty)
        if (currentBatchSize + payloadSize > m_maxBurstSize && !currentBatch.empty()) {
            // Create packed packet
            Ptr<Packet> packedPacket = CreateCombinedPacket(currentBatch, dest.vcId, dest.destXpuId);
            if (packedPacket) {
                packedPackets.push_back(packedPacket);
            }

            // Reset batch
            currentBatch.clear();
            currentBatchSize = 0;
        }

        // Remove SUE header and add payload to current batch
        Ptr<Packet> payloadPacket = transaction->Copy();
        payloadPacket->RemoveHeader(sueHeader);
        currentBatch.push_back(payloadPacket);
        currentBatchSize += payloadPacket->GetSize();
        transactionsProcessed++;

        tempQueue.pop();
    }

    // Process the last batch
    if (!currentBatch.empty()) {
        Ptr<Packet> packedPacket = CreateCombinedPacket(currentBatch, dest.vcId, dest.destXpuId);
        if (packedPacket) {
            packedPackets.push_back(packedPacket);
        }
    }

    NS_LOG_INFO("SmartPacking: destination XPU" << dest.destXpuId << "-VC" << (uint32_t)dest.vcId
               << " processed up to " << maxPackets
               << " packets into " << packedPackets.size() << " packed packets");

    // Trigger packing statistics if packets were processed
    if (!packedPackets.empty()) {
        // Get the destination queue to calculate wait time
        auto it = m_destQueues.find(dest);
        if (it != m_destQueues.end() && !it->second.queue.empty()) {
            Time now = Simulator::Now();
            Time firstEnqueueTime = it->second.queue.front().first;
            int64_t waitTimeNs = (now - firstEnqueueTime).GetNanoSeconds();

            // Trigger packing delay statistics (event-driven)
            SueStatsUtils::ProcessPackDelayStats(m_xpuId, m_sueId, dest.destXpuId, dest.vcId, waitTimeNs);

            for(uint8_t i = 0; i < packedPackets.size(); i++){
                // Trigger packing number statistics (event-driven)
                SueStatsUtils::ProcessPackNumStats(m_xpuId, m_sueId, dest.destXpuId, dest.vcId, packedPackets[i]->GetSize()/m_transactionSize);
            }

            NS_LOG_DEBUG("Pack statistics triggered for XPU" << m_xpuId
                        << " - Delay: " << waitTimeNs << "ns, Packets: " << packedPackets.size()
                        << " (event-driven logging in SmartPacking)");
        }
    }

    return packedPackets;
}

// Credit Management Implementation with HPC Delay and Batch Processing



// Analyze transaction count in packet
uint32_t
SueClient::AnalyzeTransactionCount(Ptr<Packet> packet) const {
    if (!packet) {
        return 0;
    }

    // Remove SUE header to analyze payload
    Ptr<Packet> packetCopy = packet->Copy();
    SueHeader sueHeader;

    try {
        packetCopy->RemoveHeader(sueHeader);
    } catch (...) {
        NS_LOG_WARN("Failed to extract SUE header for transaction analysis");
        return 1; // Return 1 by default, at least contains one transaction
    }

    uint32_t payloadSize = packetCopy->GetSize();

    // If no payload size information, return 1 transaction by default
    if (payloadSize == 0) {
        return 1;
    }

    // Calculate transaction count: estimate based on average transaction size
    uint32_t estimatedTransactionCount = (payloadSize + m_transactionSize - 1) / m_transactionSize;

    // Ensure at least 1 transaction is returned
    estimatedTransactionCount = std::max(estimatedTransactionCount, uint32_t(1));

    NS_LOG_DEBUG("Analyzed packet: payloadSize=" << payloadSize
                << " bytes, transactionSize=" << m_transactionSize
                << " bytes, estimatedTransactions=" << estimatedTransactionCount);

    return estimatedTransactionCount;
}


// Check if there are pending transactions
bool
SueClient::HasPendingTransactions() const {
    // Check if there are pending transaction queues
    for (const auto& pair : m_destQueues) {
        if (!pair.second.queue.empty()) {
            return true;
        }
    }
    return false;
}

uint32_t
SueClient::GetPendingTransactionCount() const {
    uint32_t totalCount = 0;

    // Calculate total transaction count in all destination queues
    for (const auto& pair : m_destQueues) {
        totalCount += pair.second.queue.size();
    }

    return totalCount;
}

// Log destination queue usage
void
SueClient::LogDestinationQueueUsage() {
    if (!m_loggingEnabled) {
        return;
    }

    uint64_t timeNs = Simulator::Now().GetNanoSeconds();

    // Iterate through all destination queues, log byte-level usage
    for (const auto& pair : m_destQueues) {
        uint32_t destXpuId = pair.first.destXpuId;
        uint8_t vcId = pair.first.vcId;
        const auto& queueInfo = pair.second;

        uint32_t currentBytes = queueInfo.currentBurstSize;
        uint32_t maxBytes = m_destQueueMaxBytes; // Configurable destination queue maximum capacity

        // Log byte-level usage to PerformanceLogger, add VC ID information
        PerformanceLogger::GetInstance().LogDestinationQueueUsage(
            timeNs, m_xpuId, m_sueId, destXpuId, vcId, currentBytes, maxBytes);
    }
}

// Credit Management Implementation

uint32_t
SueClient::GetManagedDeviceCount () const
{
  NS_LOG_FUNCTION (this);
  return m_managedDevices.size ();
}

uint32_t
SueClient::GetDestQueueMaxBytes () const
{
  NS_LOG_FUNCTION (this);
  return m_destQueueMaxBytes;
}

uint32_t
SueClient::GetDestQueueCurrentUsage (uint32_t destXpuId, uint8_t vcId) const
{
  NS_LOG_FUNCTION (this << destXpuId << static_cast<uint32_t> (vcId));

  Destination dest;
  dest.destXpuId = destXpuId;
  dest.vcId = vcId;

  auto it = m_destQueues.find (dest);
  if (it == m_destQueues.end ())
    {
      return 0; // Queue does not exist, usage is 0
    }

  return it->second.currentBurstSize;
}



} // namespace ns3