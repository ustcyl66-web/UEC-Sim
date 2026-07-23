# 小 Buffer 实现长距无损：学术界与工业界方案调研

> 文档定位：面向 AI/HPC 数据中心互联（DCI）与超以太网（Ultra Ethernet, UE）场景，系统调研“**用尽可能小的交换机/网卡缓冲，在长距离链路上实现无损（zero-loss）传输**”这一命题的学术研究与工业方案。本文为**纯文献与方案调研**，不含仿真。
>
> 关联项目：本仓库 UE-Sim 是基于 ns-3 的超以太网端到端仿真平台，其 PDS/PDC/CMS 与链路层机制与本主题高度相关，文末给出对 UE-Sim 的落地建议。
>
> 术语约定：文中 BDP = Bandwidth-Delay Product（带宽时延积）。光纤单向传播时延约 **5 µs/km**（光在光纤中约 2×10⁸ m/s）。除非特别说明，链路速率以 100 Gbps 为基准举例。

---

## 目录

1. [问题定义：为什么“小 buffer + 长距 + 无损”天生矛盾](#1-问题定义)
2. [理论基础：无损所需缓冲的下界](#2-理论基础)
3. [技术路线分类（Taxonomy）](#3-技术路线分类)
4. [学术界方案详解](#4-学术界方案详解)
5. [工业界方案详解](#5-工业界方案详解)
6. [横向对比与关键权衡](#6-横向对比与关键权衡)
7. [对 UE-Sim / Ultra Ethernet 的启示](#7-对-ue-sim--ultra-ethernet-的启示)
8. [结论与建议](#8-结论与建议)
9. [参考文献](#9-参考文献)

---

## 1. 问题定义

### 1.1 场景

AI/HPC 训练与高性能云服务正从单数据中心走向**多数据中心区域互联（geo-distributed DC / DCI）**：机房之间通过专用光纤 + DWDM 直连，距离从数公里到上百公里（RoCE 长距部署一般受 SLA 限制在 ~120 km 以内）。这些业务希望在跨机房时**继续沿用 RDMA（RoCEv2）**以保持 API 一致、单流高吞吐、低 CPU 占用，因此需要“**长距无损 RDMA（long-range lossless RDMA）**”。[Swing]

### 1.2 无损的两条经典技术路径

- **RoCEv2 + PFC（Priority Flow Control, IEEE 802.1Qbb）**：交换机入口队列超过 XOFF 阈值时向上游发 PAUSE，低于 XON 时发 RESUME。为保证零丢包，必须预留 **headroom** 缓冲吸收“PAUSE 在途生效前”仍会到达的报文。
- **InfiniBand / 信用制流控（Credit-based Flow Control, CBFC）**：接收端以“信用”授权发送端，发送端只在有足够信用（=接收端有空间）时才发包，天然无丢包。

### 1.3 核心矛盾

PFC headroom 的大小**正比于链路往返时延（RTT）**，因此**正比于距离**。链路层无损流控（PFC/CBFC）的“信号—生效”存在一个往返的滞后，这段时间内在途的报文都必须由缓冲吸收：

- **IEEE 802.1 的 headroom（Delay Value, DV）模型**：
  `DV = 2×(Max Frame) + (PFC Frame) + 2×(Cable Delay) + (接口/处理时延)`
  当速率升到 100G+ 或线缆变长（DCI 场景），**Cable Delay 项成为主导**，headroom 急剧膨胀。[IEEE802-Gravel][IEEE802-Lv][IEEE802-Ghanwani]
- **量化直觉（100 Gbps）**：为保证长距 PFC 既不丢包又不掉吞吐，Swing 给出的结论是**每端口至少需 ≈125 KB 缓冲/公里**；一条支持 400 µs 单向时延（约 80 km）的 100G 端口需要约 **10 MB** 缓冲，一块 32 MB 缓冲的交换机只能支撑约 3 条这样的 DCI 链路。[Swing]
- **矛盾三角**：**小缓冲**（省芯片 SRAM/降排队时延）、**长距离**（大 BDP）、**无损**（零丢包）三者不可能同时轻松满足。要长距无损，朴素做法就得堆“深缓冲（deep buffer）交换机”，但深缓冲芯片昂贵、且大排队会带来高时延与抖动。

### 1.4 “小 buffer” 为什么重要

- 交换 ASIC 的片上缓冲是**固定且共享**的稀缺资源；给每个面向 DCI 的端口预留几十 MB headroom，本质是“换一套硬件预算”，而非改配置。[AI-Infra-KB]
- 深缓冲 + 大排队 → **高排队时延、大抖动**，反而伤害 RDMA 的低时延目标；PFC 还会引入队头阻塞（HoL）、拥塞扩散（congestion spreading）、PFC 风暴与死锁（CBD deadlock）。[IRN][Swing]
- 因此“**用小 buffer 实现长距无损**”是 DCI/超以太网的关键工程与研究命题。

---

## 2. 理论基础

### 2.1 缓冲定量模型（Buffer Sizing）

- **经典经验法则（单条 TCP 长流）**：`B = RTT × C`（一个 BDP），用于保证瓶颈链路不空转、维持 100% 利用率。链路越快、时延越大，所需缓冲线性增大。[Appenzeller-SIGCOMM04]
- **小缓冲结果（大量并发流）**：Appenzeller / Keslassy / McKeown 证明当 N 条流统计复用时，缓冲可降到 `B = (RTT × C)/√N`，主干路由器可省 90%+ 缓冲。此结论奠定了“**多流复用 → 小缓冲可行**”的理论基础。[Appenzeller-SIGCOMM04][Sizing-Redux2019]
- **对无损网络的启示**：上述结论建立在“**允许丢包**、由 TCP 拥塞控制自愈”前提下。无损网络不能靠丢包解耦，缓冲下界由“**流控信号往返时延**”而非“统计复用”决定，因此这两类下界必须分开讨论。

### 2.2 无损所需缓冲的下界（关键结论）

| 机制 | 保证零丢包所需缓冲 | 兼顾“不掉吞吐”所需缓冲 | 说明 |
|---|---|---|---|
| 原生 PFC（上游信号驱动） | ≥ 1 BDP（headroom 吸收在途包） | **≥ 2 BDP** | 额外 1 BDP 用于补偿 RESUME 在途时延导致的链路空转 [Swing] |
| 下游信号驱动的理想流控 | — | **1 BDP（理论下界）** | Bifrost 证明：任何基于下游端口信号的无损流控，最小缓冲即“在途包上界”=1 BDP [Bifrost] |
| PFC-Relay（Swing） | — | **1 BDP**（= 原生 PFC 的一半） | 用继电器就地反馈 PFC，消除 RESUME 滞后 [Swing] |
| 信用制（CBFC/IB） | 取决于信用回补周期 | 与 RTT 相关，但可按 VC 精细分配 | 比 PFC 更省缓冲、配置更简单 [UEC-CBFC][UE-arxiv] |

> 结论：**长距无损的缓冲下界≈1 个 BDP**（在途包必须有地方放）；原生 PFC 因反馈滞后要 2 个 BDP。因此“小 buffer 长距无损”的空间在于——(a) 把每个 BDP 的缓冲需求**逼近 1 BDP 下界**；(b) 用**端到端拥塞控制压低队列**让实际占用远小于最坏情况；(c) 用**有损 + 快速重传**彻底绕开“预留 BDP”。

---

## 3. 技术路线分类

按“如何应对长距大 BDP”可分为五大类：

- **A. 深缓冲硬件（Brute-force deep buffer）**：直接堆大缓冲（片外 DRAM/HBM 或大片上缓冲）吸收在途包。简单但贵、时延大、扩展性差。代表：Broadcom Jericho/DNX、深缓冲 DCI 交换机。
- **B. 链路层流控改进（把缓冲逼近下界）**：
  - **PFC 中继 / 继电器**：Swing（PFC-Relay）——就近反馈 PFC，砍掉 RESUME 滞后。
  - **下游驱动流控**：Bifrost / BifrostX——用“虚拟在途包”把缓冲压到 1 BDP。
  - **自适应/预测 PFC**：自动测量 headroom、按队列变化率提前发 PFC、防死锁（anti-lock / gentle flow control）。
  - **信用制流控（CBFC）**：UEC-CBFC、InfiniBand credit——按 VC 精细授信，更省缓冲。
  - **链路级重传（LLR）**：UEC-LLR——把“无损”转化为“逐跳快速重传”，用重放缓冲替代大 headroom。
- **C. 端到端拥塞控制压低队列（间接使能小缓冲）**：DCQCN、TIMELY、Swift、HPCC、UE-NSCC——让在网队列稳定接近零，从而实际所需缓冲远小于最坏值。
- **D. 接收端驱动 / 信用调度（Receiver-driven / credit scheduling）**：ExpressPass、pHost、Homa、NDP、dcPIM、SIRD、UE-RCCC——由接收端/信用主动“拉取”数据，从源头避免缓冲堆积。
- **E. 有损 + 快速重传（Lossy + fast recovery，绕开预留 BDP）**：IRN（选择性重传 + BDP-FC）、AWS SRD（多路径喷洒 + 硬件重传）、NDP/Packet Trimming（截断报文头快速探测丢包）。

> 现实系统往往**组合使用**：如 UE = 端到端 CC（NSCC/RCCC）+ 可选链路层（CBFC/LLR）+ 可选 packet trimming；DCI = 深缓冲/中继（链路层）+ DCQCN/HPCC（端到端）。

---

## 4. 学术界方案详解

### 4.1 Swing：通过 PFC-Relay 实现长距无损 RDMA（TPDS 2022）

- **问题**：长距下 PFC 的 RESUME 无法及时生效，浅缓冲交换机在 resume 流量到达前就把队列抽干，导致**吞吐下降**；且原生 PFC 需 **2 BDP** 缓冲。IRN（有损）在跨 DC 多 RTT 混合流下的固定 bitmap 也难以适配。[Swing]
- **核心思想**：在长距链路两端**紧贴外部交换机各插一个 “relay” 继电器设备**，由它接管长距链路上的 PFC。本地交换机对本地 relay 的 PFC 反馈是“瞬时”的，从而产生**高频循环 PFC 信号**，强迫 relay 以“交换机抽干速率（draining rate）”发送；relay 再把 PFC 信号透明转发到对端，对端 relay 以同样速率发送——像“秋千（swing）”一样往返。
- **效果**：
  - 缓冲需求从 2 BDP 降到 **1 BDP（减半）**；
  - 长距吞吐**不再随时延/缓冲变化**，只由 draining rate 决定；
  - **不改数据中心内部网络**，仅在 DCI 链路加设备；
  - 评测（80 km / 400 µs / DCQCN）：相比原生 PFC，跨 DC 流平均 FCT 降 14%–66%，尾时延显著改善。
- **代价/局限**：需新增专用继电器硬件；未根本解决跨 DC 的拥塞控制问题（论文指出 DCQCN 在长距收益有限）。

### 4.2 Bifrost / BifrostX：下游驱动的长距无损流控（ICNP 2023 / IEEE TON 2024）

- **核心思想**：PFC “近视”，只看队列长度暂停上游，造成大排队。Bifrost 改为**下游驱动（downstream-driven）**：用**虚拟到达报文（virtual incoming packets）**表征“在途包上界”，结合已缓冲报文来控制发送速率。
- **理论贡献**：证明**任何基于下游端口信号的无损流控，最小缓冲即在途包量 = 1 BDP**；Bifrost 把缓冲需求压到该下界，同时保证**零丢包、无吞吐损失、低单向时延**。
- **BifrostX**：扩展到当前交换机的**多优先级队列**，每队列独立流控且仍保持低缓冲预留。
- **效果**：原型交换机 + **80 km 实链路**实测，相比 PFC 平均/尾 FCT 最多降 22.5%/42.0%；兼容现有基础设施，可支撑数千公里。[Bifrost]

### 4.3 IRN：重新审视 RDMA 的网络支持（SIGCOMM 2018）——有损路线代表

- **观点**：RoCE 对 PFC 的依赖是**当前网卡设计的产物，而非根本需求**。
- **两处改动**：(1) **选择性重传（selective retransmission）** 取代 go-back-N（接收端保留乱序包，发送端只重传丢失包）；(2) **BDP-FC**——把在途字节数上限设为网络 BDP。
- **结果**：无需 PFC，IRN 比“RoCE+PFC”性能好 6%–83%，网卡开销仅 3%–10%。[IRN]
- **长距局限**（Swing 指出）：IRN 的 **bitmap 固定大小**难以同时适配跨 DC（大 BDP）与 DC 内（小 BDP）两种 RTT；且长距下 bitmap 占用巨大（按 125 B/km/QP 估算，120 km、2000 QP 需 ≈30 MB 片上资源），成本高。[Swing]

### 4.4 接收端驱动 / 信用调度类

| 方案 | 会议 | 机制要点 | 与“小缓冲”的关系 |
|---|---|---|---|
| **pHost** | CoNEXT 2015 | RTS + 逐包 token 授权 + 接收端选择待发流；假设全对分带宽、简单交换机、小缓冲 | 端主机调度使接入链路几乎不排队，丢包可忽略 [pHost] |
| **ExpressPass** | SIGCOMM 2017 | **端到端信用制**：交换机对**信用包**限速，数据包在反向严格无丢包；据此可激进快启 | 用信用“预约”带宽 → 近零队列、低缓冲占用；比 DCTCP 收敛快达 80× [ExpressPass] |
| **NDP** | SIGCOMM 2017 | 接收端拉取 + **packet trimming**（满队列时截断为包头）+ 极小缓冲快速重传 | 极小交换机缓冲即可近最优；trimming 被 UEC 采纳 |
| **Homa** | SIGCOMM 2018 | 接收端授予（grant）+ 网络内优先级 + 受控 overcommit | 短消息低尾时延，队列受控 |
| **dcPIM / SIRD** | 2022 / 2024 | 发送-接收显式匹配（dcPIM）；发送端告知 + 接收端驱动、对共享链路用 ECN 反馈（SIRD） | SIRD 兼顾高利用率、极小排队与近最优时延 [SIRD] |

> 这类方案的共性：**把“何时发、发多少”交给接收端/信用**，让在网队列从源头趋近于零，从而**用很小的交换机缓冲**即可无（近无）丢包运行。其代价通常是需要交换机优先级队列、或专门的信用/授权控制回路。

### 4.5 压低队列的端到端拥塞控制

- **HPCC（SIGCOMM 2019，阿里）**：用 **INT（在网遥测）** 获取精确链路负载，直接控制**在途字节数**而非仅速率，通常一步收敛，**维持接近零的在网队列**；相比 DCQCN 缩短 FCT 达 95%；PINT（SIGCOMM 2020）把 INT 开销降到 ≤2 字节。**“近零队列”正是使能小缓冲无损的关键前提。**[HPCC]
- **DCQCN（SIGCOMM 2015，微软）/ TIMELY（SIGCOMM 2015，谷歌）**：基于 ECN / RTT 的 RDMA 拥塞控制，配合 PFC 使用，减少 PFC 触发频率与队列堆积。
- **意义**：CC 压低队列 → 实际缓冲占用远小于“2 BDP”最坏值 → 让浅缓冲交换机在多数工况下也能无损。但 CC 本身不保证零丢包（仍需链路层兜底），且长距下反馈滞后使 CC 收益受限（Swing 观察 DCQCN 在长距改善有限）。

---

## 5. 工业界方案详解

### 5.1 Ultra Ethernet Consortium（UEC）——链路层双可选特性

UE 1.0 主打 backend（scale-out）网络，链路层定义**两个可选、互相独立、且与标准以太网兼容**的扩展，经 **LLDP 协商**启用：[UE-arxiv][UEC-CBFC][Cisco-UE]

- **CBFC（Credit-Based Flow Control）**：
  - 接收端以**信用**表示可用缓冲，发送端只在信用足够覆盖包长时才发 → 天然无溢出。
  - 用**两个 20-bit 循环计数器**（发端/收端）跟踪已消费/已释放信用，按**虚拟通道（VC）**维护并周期同步。
  - 两种消息：接收端→发送端的高频更新（8B Control Ordered Set）与发送端→接收端的低频更新（64B 包）。
  - **相对 PFC 的优势**：(1) **保证交付所需缓冲更少**；(2) 发送端可按 VC 的信用做本地调度；(3) 配置更简单；(4) 对限吞吐的 VC 可用更少缓冲。可**替代或补充 PFC**。
- **LLR（Link Level Retry）——逐跳链路级重传**：
  - 发送端把 LLR 帧存入**重放缓冲（replay buffer）**并在前导码里编序号；接收端确认后释放；用 **go-back-N + 短超时**恢复（含尾包/NACK 超时保护）；(N)ACK 用 PCS 的 8B Control Ordered Set 编码。
  - **关键洞见**：链路级环境与端到端不同——RTT 极短（≈1 µs），丢包只因物理层错误（FEC/FCS）而非拥塞，因此 go-back-N + 短超时足够，且**超时可由链路 RTT 紧致上界**。
  - **对“小缓冲长距”的意义**：LLR 用“**重放缓冲 + 逐跳重传**”把可靠性做在链路层，避免昂贵的端到端恢复与巨大 headroom；对高误码/边缘链路（长距、临界光模块）尤其有价值，可抑制尾时延放大。

- **配套（网络层/传输层）**：
  - **Packet Trimming（可选，交换机支持）**：将要丢弃的数据包**截断为包头**并（可提升优先级）转发到目的端，使目的端快速探测丢包并请求重传——**用极小缓冲实现快速丢包反应**，源自 NDP。[UE-arxiv]
  - **传输层 CMS 双算法**：**NSCC**（基于 RTT + ECN 的网络信号 CC，每卡必备）与 **RCCC**（可选的接收端信用制 CC，天然应对 incast）；二者可单用或合用。UE 亦支持无损网络（如 Slingshot），并用**两个流量类**避免请求/响应死锁。[UE-arxiv]

> UE 的整体哲学：**优先在 best-effort（有损）网络上跑得好**（多路径喷洒 + trimming + 快速重传 + 强 CC），**同时把 CBFC/LLR 作为可选的链路层无损/近无损增强**——即“**能小缓冲就小缓冲，需要无损时再按 VC 精细上信用/重传**”。

### 5.2 InfiniBand / NVIDIA

- **InfiniBand**：原生**信用制流控**，链路级无损，HPC 长期使用；跨 metro 需专用扩展设备（如 NVIDIA **MetroX**，支持最长约 40 km 的 IB/RDMA 跨楼扩展，自带缓冲与 DWDM，把 metro 跳“搬离”标准 fabric 交换机）。[AI-Infra-KB]
- **要点**：把长距缓冲与 DCI 光传输**下沉到专用长距设备**，避免在标准交换 ASIC 上预留海量 headroom——与 Swing “继电器”思路殊途同归。

### 5.3 Broadcom

- **深缓冲 DCI/路由芯片（Jericho/DNX 系列）**：用**大缓冲（片外 HBM/DRAM）+ VOQ** 吸收长距在途流量，是 DCI/WAN 边缘的“大缓冲”工业主力（A 类路线）。
- **UEC 生态**：Broadcom 是 UEC 发起成员，其 Tomahawk/Trident 面向 AI backend 强调**浅缓冲 + 强 CC + trimming/CBFC/LLR**（B/C 路线）。两条产品线对应“长距 DCI 大缓冲”与“scale-out 小缓冲”两种取向。

### 5.4 华为 iLossless（智能无损网络）

- **iLossless** 是一组技术合集（AI-ECN、PFC 优化、动态 headroom 等），为 RoCEv2 提供零丢包、低时延、高吞吐。
- **针对长距 DCI 的关键特性**：**anti-lock PFC（防锁 PFC）**——优化流控机制以支持**长距无损传输**场景，缓解长距下 PFC 反馈滞后导致的吞吐/死锁问题。[Huawei-iLossless]

### 5.5 阿里巴巴

- **HPCC**（见 4.5）已在阿里生产部署，用精确遥测把**在网队列压到接近零**，是“用小缓冲跑无损/近无损 RDMA”的工业落地范例。[HPCC]

### 5.6 AWS SRD（Scalable Reliable Datagram）——有损路线的工业代表

- **不是无损协议**：SRD 在 Nitro 硬件实现，**主动检测丢包并做亚毫秒级硬件重传**；核心是**把单流喷洒到最多 64 条并行路径**（从数百/上千条中动态选），**允许乱序交付**以消除队头阻塞。[AWS-SRD][SRD-txt]
- **收益**：P99.9 尾时延约降 10×；靠“多路径 + 快速重传”而非“预留 BDP 缓冲”来抗丢包，从而**不需要在交换机堆大缓冲**。
- **启示**：在超大规模、路径丰富的 fabric 里，“**有损 + 多路径 + 硬件快重传**”是绕开“长距无损大 headroom”的另一条工程主路径（与 UE 的 RUD + spraying + trimming 同源）。

---

## 6. 横向对比与关键权衡

### 6.1 方案对比表

| 方案 | 路线 | 无损性 | 缓冲需求 | 长距适配 | 是否改硬件 | 代表出处 |
|---|---|---|---|---|---|---|
| 深缓冲 DCI 交换机 | A | 无损 | 大（≥2 BDP，10 MB@80km/100G） | 好但贵 | 深缓冲 ASIC | 工业通用 |
| Swing（PFC-Relay） | B | 无损 | **1 BDP（减半）** | 好 | 加继电器 | [Swing] |
| Bifrost/BifrostX | B | 无损 | **1 BDP（下界）** | 好（实测 80 km/数千 km） | 交换机流控改动 | [Bifrost] |
| 自适应/预测 PFC、anti-lock | B | 无损 | 逼近 headroom 下界 | 中-好 | 交换机固件 | [IEEE802-Lv][Huawei-iLossless] |
| UEC-CBFC | B | 无损 | 小于 PFC、按 VC 精细 | 好 | NIC/交换机+PHY | [UEC-CBFC][UE-arxiv] |
| UEC-LLR | B | 近无损（逐跳重传） | 重放缓冲（小） | 好（抗误码） | NIC/交换机+PHY | [UE-arxiv] |
| HPCC / NSCC（强 CC） | C | 依赖链路层兜底 | 实际占用近零 | 中（反馈滞后） | 可编程 NIC/交换机 | [HPCC][UE-arxiv] |
| ExpressPass/Homa/NDP/RCCC | D | 近无损 | 小（源头不堆积） | 中 | 交换机优先级/信用 | [ExpressPass][SIRD] |
| IRN | E | 有损+选择重传 | 小（无 PFC） | 差（bitmap 难适配多 RTT） | NIC | [IRN] |
| AWS SRD | E | 有损+硬件重传 | 小（多路径） | 好 | Nitro 硬件 | [AWS-SRD] |
| Packet Trimming (NDP/UE) | E | 有损+快探测 | **极小** | 好 | 交换机支持 | [UE-arxiv] |

### 6.2 关键权衡维度

- **缓冲 vs 距离**：无损缓冲下界随距离线性增长（≈125 KB/km/100G）。要“小 buffer”，要么把每 BDP 逼近 1（Bifrost/Swing/CBFC），要么彻底换成“有损+重传”（IRN/SRD/trimming）。
- **无损 vs 时延**：深缓冲无损 = 大排队 = 高时延/抖动；强 CC + 小缓冲 = 低时延但需兜底防丢；有损+快重传 = 偶发重传时延但平均时延低。
- **兼容性 vs 改造成本**：Swing/HPCC/anti-lock PFC 对既有网改动小；CBFC/LLR 需 PHY/NIC/交换机协同（新部署）；IRN/SRD 需换 NIC/自研硬件。
- **单流 vs 多流**：长距单流高吞吐更依赖“1 BDP 精确流控”；多流可借统计复用（√N）与多路径（SRD）缓解。
- **拥塞丢包 vs 误码丢包**：CC/流控解决“拥塞丢包”；长距/高速链路的“**误码丢包**”需 FEC + LLR（逐跳重传）兜底——这是 UE 把 LLR 列为链路层特性的直接动因。

---

## 7. 对 UE-Sim / Ultra Ethernet 的启示

结合本仓库 UE-Sim（SES / PDS / PDC / 及 CMS 相关）的架构，长距无损小缓冲的研究可在仿真平台上落地为若干可评估的能力：

1. **链路层无损建模**：为 `soft-ue-net-device` / `soft-ue-channel` 增加可选 **CBFC（按 VC 循环计数器信用）** 与 **LLR（重放缓冲 + go-back-N + 短超时）** 模型，对照原生 PFC 评估长距缓冲占用与吞吐。
2. **传输层 CC 对照**：在 CMS 中实现/对比 **NSCC（RTT+ECN 四象限）** 与 **RCCC（接收端信用）**，量化其“压低队列 → 减小所需缓冲”的效果。
3. **有损路线**：在 PDS/PDC 中引入 **packet trimming + 快速丢包探测/重传（RUD + spraying）**，对比 IRN 式选择重传，评估长距多 RTT 场景。
4. **DCI 拓扑与继电器**：搭建“两 DC + 长距链路（可配 5 µs/km 时延）”拓扑，复现 **Swing PFC-Relay** 与 **Bifrost 下游驱动流控**，验证“1 BDP vs 2 BDP”缓冲结论。
5. **评测指标**：端口缓冲占用、长距链路利用率、平均/尾 FCT、PFC 暂停时长、重传字节——与本文献结论交叉验证。

> 说明：以上为**方案层面的落地建议**，本调研不含仿真实现与运行。

---

## 8. 结论与建议

1. **理论上限清晰**：长距无损的缓冲下界≈**1 个 BDP**（在途包必须缓冲）；原生 PFC 因 RESUME 滞后需 **2 BDP**。“小 buffer 长距无损”的核心就是**逼近 1 BDP 下界**或**改用有损+快速重传**。
2. **三条主路径**：
   - **B 类（逼近下界）**：Swing（PFC-Relay，减半到 1 BDP）、Bifrost（下游驱动，达 1 BDP 下界）、UEC-CBFC（按 VC 精细信用）、anti-lock/自适应 PFC——**保持无损、把缓冲压到最小**。
   - **C/D 类（源头不堆积）**：HPCC/NSCC 强 CC + ExpressPass/Homa/NDP/RCCC 接收端信用——**让实际队列近零**，使浅缓冲够用。
   - **E 类（绕开预留）**：IRN、AWS SRD、Packet Trimming/LLR——**有损/近无损 + 快速重传/多路径**，彻底摆脱“预留 BDP”。
3. **工业趋势**：Ultra Ethernet 把上述能力**模块化、可选化**（CBFC/LLR/trimming/NSCC/RCCC），本质是“**默认有损跑得好 + 需要时按 VC 上无损**”；华为 anti-lock PFC、阿里 HPCC、AWS SRD、NVIDIA MetroX/IB-credit 各自代表一条工程主路径。
4. **选型建议**：
   - 既有 RoCE DCI、要求最小改造 → **anti-lock/自适应 PFC + Swing 继电器 + HPCC/DCQCN**。
   - 新建 AI backend、可协同升级 NIC/交换机 → **UEC：NSCC(+RCCC) + 可选 CBFC/LLR + packet trimming**。
   - 超大规模多路径 fabric、可接受乱序 → **有损 + 多路径喷洒 + 硬件快重传（SRD 式）**。
   - 极致省缓冲且需严格无损 → **Bifrost 式下游驱动流控（1 BDP 下界）**。

---

## 9. 参考文献

**理论 / 缓冲定量**
- [Appenzeller-SIGCOMM04] G. Appenzeller, I. Keslassy, N. McKeown. *Sizing Router Buffers*. SIGCOMM 2004. https://yuba.stanford.edu/~nickm/papers/sigcomm2004.pdf
- [Sizing-Redux2019] N. McKeown et al. *Sizing Router Buffers (Redux)*. ACM CCR 2019. https://yuba.stanford.edu/~nickm/papers/sizing-redux2019.pdf

**PFC headroom / IEEE 802.1**
- [IEEE802-Gravel] *PFC Delay Value Constraint Model*, IEEE 802.1, 2009. https://www.ieee802.org/1/files/public/docs2009/bb-gravel-pfc-delay-constraints-0109-v01.pdf
- [IEEE802-Ghanwani] *Supporting Lossless Traffic Over Long Distance Links*, IEEE 802.1, 2014. https://ieee802.org/1/files/public/docs2014/new-dcb-ghanwani-lossless-long-dist-0914-v01.pdf
- [IEEE802-Lv] *Adaptive PFC Headroom*, IEEE 802.1, 2021. https://www.ieee802.org/1/files/public/docs2021/new-lv-adaptive-pfc-headroom-0121-v02.pdf

**长距无损 RDMA（学术）**
- [Swing] Y. Qing, C. Tian et al. *Swing: Providing Long-Range Lossless RDMA via PFC-Relay*. IEEE TPDS 2022. https://doi.org/10.1109/tpds.2022.3215517 ｜ PDF: https://cs.nju.edu.cn/tianchen/lunwen/2023/tpds23yanqing.pdf
- [Bifrost] P. Yu, C. Tian et al. *Bifrost: Extending RoCE for Long Distance Inter-DC Links* (ICNP 2023) / *Minimizing Buffer Utilization for Lossless Inter-DC Links* (IEEE/ACM TON 2024). https://doi.org/10.1109/tnet.2024.3443600 ｜ PDF: https://www.wfl818.com/tianchen/lunwen/2023/icnp23-peiwenyu.pdf

**有损 RDMA / 快速重传**
- [IRN] R. Mittal et al. *Revisiting Network Support for RDMA*. SIGCOMM 2018. https://doi.org/10.1145/3230543.3230557 ｜ PDF: http://radhikam.web.illinois.edu/irn.pdf

**接收端驱动 / 信用调度**
- [pHost] P. Gao et al. *pHost: Distributed Near-Optimal Datacenter Transport Over Commodity Network Fabric*. CoNEXT 2015. https://www.cs.cornell.edu/~ragarwal/pubs/pHost.pdf
- [ExpressPass] I. Cho, K. Jang, D. Han. *ExpressPass: End-to-End Credit-based Congestion Control for Datacenters*. SIGCOMM 2017. https://doi.org/10.48550/arxiv.1610.04688
- [SIRD] *SIRD: A Sender-Informed, Receiver-Driven Datacenter Transport Protocol*. 2024. https://arxiv.org/html/2312.15403v5
- （另见 Homa, NDP, dcPIM, FlexPass 等，均属接收端驱动/信用调度谱系）

**端到端拥塞控制**
- [HPCC] Y. Li et al. *HPCC: High Precision Congestion Control*. SIGCOMM 2019. https://liyuliang001.github.io/publications/hpcc.pdf ｜ 项目页: https://hpcc-group.github.io/

**Ultra Ethernet / 工业**
- [UE-arxiv] T. Hoefler et al. *Ultra Ethernet's Design Principles and Architectural Innovations*. 2025. https://arxiv.org/html/2508.08906
- [UEC-CBFC] *UEC-CBFC: Credit-Based Flow Control For Next-Gen Ethernet In AI And HPC*. SemiEngineering. https://semiengineering.com/uec-cbfc-credit-based-flow-control-for-next-gen-ethernet-in-ai-and-hpc/
- [Cisco-UE] *Ultra Ethernet for Scalable AI Network Deployment*. Cisco Blogs. https://blogs.cisco.com/datacenter/ultra-ethernet-for-scalable-ai-network-deployment
- [UEC-Spec] *Ultra Ethernet Specification Update*. UEC. https://ultraethernet.org/ultra-ethernet-specification-update/
- [Huawei-iLossless] *Overview of Intelligent Lossless Network Technologies (iLossless, anti-lock PFC)*, CloudEngine 16800. https://support.huawei.com/enterprise/en/doc/EDOC1100561870/7f20ad40
- [AWS-SRD] L. Shalev et al. *A Cloud-Optimized Transport Protocol for Elastic and Scalable HPC (SRD)*. IEEE Micro 2020. https://doi.org/10.1109/mm.2020.3016891 ｜ [SRD-txt] https://github.com/amzn/amzn-drivers/blob/master/kernel/linux/efa/SRD.txt
- [AI-Infra-KB] *RDMA/InfiniBand Fabric Extension Across Metro Distances (MetroX)*. https://ai-infrastructure.net/rdma-fabric-metro-extension/

---

*本调研文档编制于 2026-07，供 UE-Sim 项目长距无损研究方向参考。*
