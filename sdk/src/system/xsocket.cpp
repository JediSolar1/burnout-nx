/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2013 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/kernel/xam/module.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/platform.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xsocket.h>
// #include <rex/system/xnet.h>

#include <rex/net/socket.h>

// Standard socket types used by Xbox API emulation
#if REX_PLATFORM_WIN32
#include <WinSock2.h>

#include <WS2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <sys/socket.h>
#endif

// peggle2-nx (2026-10-13): sockets without a host socket. Peggle 2 starts RakNet while it boots
// (RakPeer::Startup from the constructor of its network manager, sub_822CAF38): socket, setsockopt, bind, then two
// threads, one blocked in recvfrom. On the Switch nothing initialises libnx's socket service (only log_network
// does), so socket() failed, Startup returned an error and the game took a path the Xbox 360 never takes: it
// destroyed the half-built manager and went on using it. One second later the main thread read freed memory (guest
// 0x00750064: the text of XAudio2's device name in the manager's old block). That was the "heap crash" of every
// console boot since 2026-10-05. With real sockets it would still fail there: libnx's sockaddr_in has BSD's
// sin_len / sin_family bytes, and bind is handed Winsock's 16-bit family.
// An offline socket gives the game what a console with a network cable and no traffic gives it: every call
// succeeds, nothing ever arrives from outside, a blocking recvfrom blocks. A datagram sent to a port another
// offline socket of this process is bound to is delivered to it (RakNet wakes its own receive thread that way).
// renut-ultimate (port 55, from feedingfrenzy2-nx's SDK): off by default here, so a game keeps guest_network's answer
// (xam_net.cpp: socket() fails, as with the cable unplugged) unless its toml turns this on. On, it takes the place of
// that failure and of host sockets alike; a game that crashes when its network start-up fails needs it.
REXCVAR_DEFINE_BOOL(net_offline_sockets, false, "Net",
                    "Guest sockets have no host socket behind them: every call succeeds, nothing arrives from "
                    "outside, datagrams between the process's own sockets are delivered (for a game that crashes when "
                    "socket() fails; it takes precedence over guest_network). false = guest_network decides");
// The console's failure on any machine: with this the PC reproduces what the Switch did before net_offline_sockets.
REXCVAR_DEFINE_BOOL(net_diag_socket_fail, false, "Net",
                    "Test only: every guest socket() fails, as on a Switch whose socket service is not started "
                    "(Peggle 2 then crashes about a second after its network manager's start-up fails)");

namespace rex::system {

namespace {
// Winsock error codes the offline sockets report.
constexpr uint32_t kWsaEIntr = 10004, kWsaEWouldBlock = 10035, kWsaENetUnreach = 10051;
constexpr uint32_t kFionbio = 0x8004667E, kFionread = 0x4004667F;

// burnout-nx MP-B: a native sockaddr_in from the guest's logical port and address (host-order values). The old
// code copied the guest structure's bytes, which is right only where sockaddr_in has a 16-bit family first
// (Windows); BSD/libnx put sin_len and an 8-bit family there, and SendTo/RecvFrom swapped port and address wrongly.
constexpr uint16_t AF_INET_GUEST = 2;  // Winsock's AF_INET, as the guest reads it

sockaddr_in NativeIn(uint16_t port, uint32_t address) {
  sockaddr_in out;
  std::memset(&out, 0, sizeof(out));
#if defined(__SWITCH__) || defined(__APPLE__)
  out.sin_len = sizeof(out);
#endif
  out.sin_family = AF_INET;
  out.sin_port = htons(port);
  out.sin_addr.s_addr = htonl(address);
  return out;
}

// burnout-nx MP-B 0.2.0, PC test runs only: two copies of the game on one PC each need an address of their own,
// because every player's game ports are the same (1000, 8192, 3075). BNX_LOCAL_ADDRESS (for example 127.0.0.2)
// makes this copy bind its sockets to that address instead of every address. Host order; 0: not set. Never on
// the Switch.
uint32_t TestLocalAddress() {
#if defined(__SWITCH__)
  return 0;
#else
  static const uint32_t address = [] {
    const char* text = std::getenv("BNX_LOCAL_ADDRESS");
    in_addr a{};
    return (text && *text && inet_pton(AF_INET, text, &a) == 1) ? ntohl(a.s_addr) : 0u;
  }();
  return address;
#endif
}

// The guest's option names (Winsock numbering) as the host's. false: unknown, passed through unchanged.
bool NativeOption(uint32_t level, uint32_t optname, int* native_level, int* native_name) {
  if (level == 0xFFFF) {
    *native_level = SOL_SOCKET;
    switch (optname) {
      case 0x0004: *native_name = SO_REUSEADDR; return true;
      case 0x0008: *native_name = SO_KEEPALIVE; return true;
      case 0x0020: *native_name = SO_BROADCAST; return true;
      case 0x0080: *native_name = SO_LINGER; return true;
      case 0x1001: *native_name = SO_SNDBUF; return true;
      case 0x1002: *native_name = SO_RCVBUF; return true;
      default: return false;
    }
  }
  if (level == 6 && optname == 1) {  // IPPROTO_TCP, TCP_NODELAY
    *native_level = IPPROTO_TCP;
    *native_name = 1;
    return true;
  }
  return false;
}

// Every open offline socket, for the delivery between them.
std::mutex g_offline_mutex;
std::vector<XSocket*> g_offline_sockets;
std::atomic<uint32_t> g_offline_logged{0};

// The first few events of the offline sockets go to the log: what the game asked of the network while it started.
template <typename... Args>
void OfflineLog(fmt::format_string<Args...> text, Args&&... args) {
  if (g_offline_logged.fetch_add(1, std::memory_order_relaxed) < 24) {
    REXSYS_INFO("[net] offline socket: {}", fmt::format(text, std::forward<Args>(args)...));
  }
}
}  // namespace

XSocket::XSocket(KernelState* kernel_state) : XObject(kernel_state, kObjectType) {}

XSocket::XSocket(KernelState* kernel_state, uint64_t native_handle)
    : XObject(kernel_state, kObjectType), native_handle_(native_handle) {}

XSocket::~XSocket() {
  Close();
  std::lock_guard<std::mutex> lock(incoming_packet_mutex_);
  while (!incoming_packets_.empty()) {
    delete[] incoming_packets_.front();
    incoming_packets_.pop();
  }
}

X_STATUS XSocket::Initialize(AddressFamily af, Type type, Protocol proto) {
  af_ = af;
  type_ = type;
  proto_ = proto;

  if (proto == Protocol::X_IPPROTO_VDP) {
    // VDP is a layer on top of UDP.
    proto = Protocol::X_IPPROTO_UDP;
  }

  if (REXCVAR_GET(net_diag_socket_fail)) [[unlikely]] {
    REXSYS_WARN("[net] net_diag_socket_fail: socket({}, {}, {}) fails", uint32_t(af), uint32_t(type), uint32_t(proto));
    return X_STATUS_UNSUCCESSFUL;
  }
  if (REXCVAR_GET(net_offline_sockets)) {
    offline_ = true;
    {
      std::lock_guard<std::mutex> lock(g_offline_mutex);
      g_offline_sockets.push_back(this);
    }
    OfflineLog("created (family {}, type {}, protocol {})", uint32_t(af), uint32_t(type), uint32_t(proto_));
    return X_STATUS_SUCCESS;
  }

  native_handle_ = socket(af, type, proto);
  if (native_handle_ == -1) {
    REXSYS_WARN("[net] host socket({}, {}, {}) failed (errno {}); net_offline_sockets = true gives the game "
                "sockets without a network",
                uint32_t(af), uint32_t(type), uint32_t(proto), errno);
    return X_STATUS_UNSUCCESSFUL;
  }

  return X_STATUS_SUCCESS;
}

X_STATUS XSocket::Close() {
  if (offline_) {
    {
      std::lock_guard<std::mutex> lock(g_offline_mutex);
      std::erase(g_offline_sockets, this);
    }
    {
      std::lock_guard<std::mutex> lock(incoming_packet_mutex_);
      closed_ = true;
    }
    incoming_cv_.notify_all();  // a thread blocked in RecvFrom returns
    return X_STATUS_SUCCESS;
  }
  // fable2-nx (the himdo fork): a second Close of a native socket does nothing.
  if (native_handle_ == uint64_t(-1)) {
    return X_STATUS_SUCCESS;
  }

  int ret = rex::net::socket_close(native_handle_);
  native_handle_ = -1;
  if (ret != 0) {
    return X_STATUS_UNSUCCESSFUL;
  }

  return X_STATUS_SUCCESS;
}

X_STATUS XSocket::SetOption(uint32_t level, uint32_t optname, void* optval_ptr, uint32_t optlen) {
  if (level == 0xFFFF && (optname == 0x5801 || optname == 0x5802)) {
    // Disable socket encryption
    secure_ = false;
    return X_STATUS_SUCCESS;
  }

  if (offline_) {
    if (level == 0xFFFF && optname == 0x0020) broadcast_socket_ = true;  // SO_BROADCAST
    return X_STATUS_SUCCESS;
  }

  int native_level = int(level), native_name = int(optname);
  int ret;
  if (NativeOption(level, optname, &native_level, &native_name) && optlen >= 4 && optname != 0x0080) {
    // An int option: the guest wrote it big-endian.
    const int value = int(memory::load_and_swap<uint32_t>(static_cast<uint8_t*>(optval_ptr)));
    ret = setsockopt(native_handle_, native_level, native_name, (const char*)&value, sizeof(value));
  } else {
    ret = setsockopt(native_handle_, native_level, native_name, (char*)optval_ptr, optlen);
  }
  if (ret < 0) {
    last_error_ = rex::net::last_error_wsa();
    return X_STATUS_UNSUCCESSFUL;
  }

  // SO_BROADCAST
  if (level == 0xFFFF && optname == 0x0020) {
    broadcast_socket_ = true;
  }

  return X_STATUS_SUCCESS;
}

X_STATUS XSocket::IOControl(uint32_t cmd, uint8_t* arg_ptr) {
  if (offline_) {
    if (cmd == kFionbio && arg_ptr) {
      std::lock_guard<std::mutex> lock(incoming_packet_mutex_);
      nonblocking_ = memory::load_and_swap<uint32_t>(arg_ptr) != 0;
      OfflineLog("{} mode", nonblocking_ ? "non-blocking" : "blocking");
    } else if (cmd == kFionread && arg_ptr) {
      std::lock_guard<std::mutex> lock(incoming_packet_mutex_);
      const uint32_t waiting =
          incoming_packets_.empty() ? 0 : reinterpret_cast<packet*>(incoming_packets_.front())->data_len;
      memory::store_and_swap<uint32_t>(arg_ptr, waiting);
    }
    return X_STATUS_SUCCESS;
  }

  int ret;
  if (cmd == kFionbio && arg_ptr) {
    nonblocking_ = memory::load_and_swap<uint32_t>(arg_ptr) != 0;
    ret = rex::net::socket_set_nonblocking(native_handle_, nonblocking_);
  } else if (cmd == kFionread && arg_ptr) {
    const int waiting = rex::net::socket_bytes_waiting(native_handle_);
    ret = waiting < 0 ? -1 : 0;
    if (waiting >= 0) memory::store_and_swap<uint32_t>(arg_ptr, uint32_t(waiting));
  } else {
    ret = rex::net::socket_ioctl(native_handle_, cmd, arg_ptr);
  }
  if (ret < 0) {
    last_error_ = rex::net::last_error_wsa();
    return X_STATUS_UNSUCCESSFUL;
  }

  return X_STATUS_SUCCESS;
}

X_STATUS XSocket::Connect(N_XSOCKADDR* name, int name_len) {
  if (offline_) {
    last_error_ = kWsaENetUnreach;  // nobody to connect to
    return X_STATUS_UNSUCCESSFUL;
  }

  // sa_data holds the port and the address in network order (the guest's bytes).
  uint16_t port_be;
  uint32_t address_be;
  std::memcpy(&port_be, name->sa_data + 0, 2);
  std::memcpy(&address_be, name->sa_data + 2, 4);
  sockaddr_in native = NativeIn(ntohs(port_be), ntohl(address_be));
  if (const uint32_t local = TestLocalAddress(); local && !bound_) {  // PC test runs: leave from the test address
    sockaddr_in from = NativeIn(0, local);
    bind(native_handle_, (sockaddr*)&from, sizeof(from));
  }
  int ret = connect(native_handle_, (sockaddr*)&native, sizeof(native));
  if (ret < 0) {
    last_error_ = rex::net::last_error_wsa();
    return X_STATUS_UNSUCCESSFUL;
  }

  return X_STATUS_SUCCESS;
}

// burnout-nx MP-B (console runs 7 and 8, 2026-12-07): the game's messages between players use UDP port 1000 on every
// player. The Switch refuses a homebrew program a port below 1024 (bind: EACCES; asking libnx for the system socket
// service first made no difference in run 8), so there the socket is bound to the port + 10000 instead and the game
// is not told. Two rules keep the players reachable, for a datagram socket the game bound below 1024:
//   - a datagram that arrives from another port than the game's own teaches where that player really is: later
//     datagrams for that player's game port go there, and the game is shown the game port as the sender's;
//   - a Switch that has not heard from a player yet sends to the game port and to the port + 10000 (another Switch).
// A PC build never sends the second copy (a closed port answers a Windows socket with an error on its next read).
// A peer that does neither (Xerenge as it is) sends to port 1000 of a Switch, where nothing listens.
namespace {
constexpr uint16_t kLowPortShift = 10000;
std::mutex g_low_port_mutex;
std::map<uint64_t, uint16_t> g_low_port_peers;  // (player's address << 16 | game port) -> the port it really uses
uint64_t LowPortKey(uint32_t address, uint16_t port) { return (uint64_t(address) << 16) | port; }
}  // namespace

X_STATUS XSocket::Bind(N_XSOCKADDR_IN* name, int name_len) {
  if (offline_) {
    std::lock_guard<std::mutex> lock(g_offline_mutex);  // SendTo reads the port under it
    bound_ = true;
    bound_port_ = name->sin_port;
    OfflineLog("bound to port {}", bound_port_);
    return X_STATUS_SUCCESS;
  }

  uint32_t bind_address = uint32_t(name->sin_addr);
  if (!bind_address) bind_address = TestLocalAddress();  // PC test runs only (0 otherwise)
  sockaddr_in native = NativeIn(uint16_t(name->sin_port), bind_address);
  int ret = bind(native_handle_, (sockaddr*)&native, sizeof(native));
  // burnout-nx MP-B (console run 3, 2026-12-06): the link between two players timed out with nothing in either
  // log to say which side's datagrams were lost, so binds and the first datagrams each way are logged.
  REXSYS_INFO("[net] bind: socket type {} protocol {} to {:08X}:{} -> {} (errno {})", uint32_t(type_), uint32_t(proto_),
              uint32_t(name->sin_addr), uint16_t(name->sin_port), ret, ret < 0 ? errno : 0);
  if (ret < 0 && errno == EACCES && uint32_t(type_) == 2 && uint16_t(name->sin_port) != 0 &&
      uint16_t(name->sin_port) < 1024) {
    native = NativeIn(uint16_t(uint16_t(name->sin_port) + kLowPortShift), bind_address);
    ret = bind(native_handle_, (sockaddr*)&native, sizeof(native));
    REXSYS_INFO("[net] bind: port {} is refused here; bound to {} instead -> {} (errno {})", uint16_t(name->sin_port),
                uint16_t(uint16_t(name->sin_port) + kLowPortShift), ret, ret < 0 ? errno : 0);
  }
  if (ret < 0) {
    last_error_ = rex::net::last_error_wsa();
    return X_STATUS_UNSUCCESSFUL;
  }

  bound_ = true;
  bound_port_ = name->sin_port;

  return X_STATUS_SUCCESS;
}

X_STATUS XSocket::Listen(int backlog) {
  if (offline_) {
    return X_STATUS_SUCCESS;  // nobody will connect
  }

  int ret = listen(native_handle_, backlog);
  if (ret < 0) {
    return X_STATUS_UNSUCCESSFUL;
  }

  return X_STATUS_SUCCESS;
}

object_ref<XSocket> XSocket::Accept(N_XSOCKADDR* name, int* name_len) {
  if (offline_) {
    last_error_ = kWsaEWouldBlock;  // no connection is ever pending
    std::memset(static_cast<void*>(name), 0, *name_len);
    *name_len = 0;
    return nullptr;
  }

  sockaddr_in n_sockaddr;
  socklen_t n_name_len = sizeof(n_sockaddr);
  uintptr_t ret = accept(native_handle_, (sockaddr*)&n_sockaddr, &n_name_len);
  if (ret == uintptr_t(-1)) {
    last_error_ = rex::net::last_error_wsa();
    std::memset(name, 0, *name_len);
    *name_len = 0;
    return nullptr;
  }

  // The guest's layout: family, then port and address in network order.
  name->address_family = AF_INET_GUEST;
  std::memcpy(name->sa_data + 0, &n_sockaddr.sin_port, 2);
  std::memcpy(name->sa_data + 2, &n_sockaddr.sin_addr.s_addr, 4);
  std::memset(name->sa_data + 6, 0, 8);
  *name_len = 16;

  // Create a kernel object to represent the new socket, and copy parameters
  // over.
  auto socket = object_ref<XSocket>(new XSocket(kernel_state_, ret));
  socket->af_ = af_;
  socket->type_ = type_;
  socket->proto_ = proto_;

  return socket;
}

int XSocket::Shutdown(int how) {
  if (offline_) {
    return 0;
  }
  return shutdown(native_handle_, how);
}

int XSocket::Recv(uint8_t* buf, uint32_t buf_len, uint32_t flags) {
  if (offline_) {
    return RecvFrom(buf, buf_len, flags, nullptr, nullptr);
  }
  return recv(native_handle_, reinterpret_cast<char*>(buf), buf_len, flags);
}

int XSocket::RecvFrom(uint8_t* buf, uint32_t buf_len, uint32_t flags, N_XSOCKADDR_IN* from,
                      uint32_t* from_len) {
  if (offline_) {
    // A datagram one of the process's own sockets sent here, else what a socket with no traffic does: a
    // non-blocking one reports WSAEWOULDBLOCK, a blocking one waits (until the socket is closed).
    std::unique_lock<std::mutex> lock(incoming_packet_mutex_);
    if (incoming_packets_.empty() && !closed_) {
      if (nonblocking_) {
        last_error_ = kWsaEWouldBlock;
        return -1;
      }
      OfflineLog("a blocking recvfrom waits (nothing arrives from outside)");
      incoming_cv_.wait(lock, [this] { return !incoming_packets_.empty() || closed_; });
    }
    if (incoming_packets_.empty()) {
      last_error_ = kWsaEIntr;  // closed while it waited
      return -1;
    }
    uint8_t* raw = incoming_packets_.front();
    incoming_packets_.pop();
    const packet* pkt = reinterpret_cast<const packet*>(raw);
    const uint32_t data_len = pkt->data_len;
    std::memcpy(buf, pkt->data, std::min(data_len, buf_len));
    if (from) {
      from->sin_family = 2;  // AF_INET
      from->sin_addr = pkt->src_ip;
      from->sin_port = pkt->src_port;
      std::memset(from->x_sin_zero, 0, sizeof(from->x_sin_zero));
    }
    if (from_len) {
      *from_len = sizeof(XSOCKADDR_IN);
    }
    delete[] raw;
    return int(std::min(data_len, buf_len));
  }

  // Pop from secure packets first
  // TODO(DrChat): Enable when I commit XNet
  /*
  {
    std::lock_guard<std::mutex> lock(incoming_packet_mutex_);
    if (incoming_packets_.size()) {
      packet* pkt = (packet*)incoming_packets_.front();
      int data_len = pkt->data_len;
      std::memcpy(buf, pkt->data, std::min((uint32_t)pkt->data_len, buf_len));

      from->sin_family = 2;
      from->sin_addr = pkt->src_ip;
      from->sin_port = pkt->src_port;

      incoming_packets_.pop();
      uint8_t* pkt_ui8 = (uint8_t*)pkt;
      delete[] pkt_ui8;

      return data_len;
    }
  }
  */

  sockaddr_in nfrom;
  socklen_t nfromlen = sizeof(sockaddr_in);
  int ret = recvfrom(native_handle_, reinterpret_cast<char*>(buf), buf_len, flags,
                     (sockaddr*)&nfrom, &nfromlen);
  if (ret >= 0 && uint32_t(type_) == 2) {  // a datagram arrived
    static std::atomic<uint32_t> traced{0};
    const uint32_t n = traced.fetch_add(1);
    if (n < 40 || n % 500 == 0) {
      REXSYS_INFO("[net] datagram {} in: {} bytes from {:08X}:{} on port {} (first bytes {:02X} {:02X} {:02X} {:02X})", n + 1,
                  ret, ntohl(nfrom.sin_addr.s_addr), ntohs(nfrom.sin_port), uint16_t(bound_port_), ret > 0 ? buf[0] : 0,
                  ret > 1 ? buf[1] : 0, ret > 2 ? buf[2] : 0, ret > 3 ? buf[3] : 0);
    }
  }
  uint16_t from_port = ntohs(nfrom.sin_port);
  if (ret >= 0 && uint32_t(type_) == 2 && bound_ && bound_port_ != 0 && bound_port_ < 1024) {
    // See kLowPortShift: where this player really sends from, and the game port in its place for the game.
    const uint64_t key = LowPortKey(ntohl(nfrom.sin_addr.s_addr), bound_port_);
    std::lock_guard<std::mutex> lock(g_low_port_mutex);
    if (from_port == bound_port_) {
      g_low_port_peers.erase(key);
    } else {
      uint16_t& known = g_low_port_peers[key];
      if (known != from_port) {
        REXSYS_INFO("[net] player {:08X} uses port {} for game port {}", ntohl(nfrom.sin_addr.s_addr), from_port,
                    uint16_t(bound_port_));
        known = from_port;
      }
      from_port = bound_port_;
    }
  }
  if (from) {
    from->sin_family = AF_INET_GUEST;
    from->sin_addr = ntohl(nfrom.sin_addr.s_addr);  // logical value; stored big-endian
    from->sin_port = from_port;                     // burnout-nx MP-B: was copied unswapped
    std::memset(from->x_sin_zero, 0, sizeof(from->x_sin_zero));
  }

  if (from_len) {
    *from_len = nfromlen;
  }

  return ret;
}

int XSocket::RecvFromNoWait(uint8_t* buf, uint32_t buf_len, N_XSOCKADDR_IN* from) {
  if (!offline_) {
    return -1;
  }
  std::unique_lock<std::mutex> lock(incoming_packet_mutex_);
  if (incoming_packets_.empty()) {
    return -1;
  }
  uint8_t* raw = incoming_packets_.front();
  incoming_packets_.pop();
  const packet* pkt = reinterpret_cast<const packet*>(raw);
  const uint32_t data_len = pkt->data_len;
  std::memcpy(buf, pkt->data, std::min(data_len, buf_len));
  if (from) {
    from->sin_family = 2;  // AF_INET
    from->sin_addr = pkt->src_ip;
    from->sin_port = pkt->src_port;
    std::memset(from->x_sin_zero, 0, sizeof(from->x_sin_zero));
  }
  delete[] raw;
  return int(std::min(data_len, buf_len));
}

int XSocket::Send(const uint8_t* buf, uint32_t buf_len, uint32_t flags) {
  if (offline_) {
    return int(buf_len);  // never connected: sent to nobody
  }
  return send(native_handle_, reinterpret_cast<const char*>(buf), buf_len, flags);
}

int XSocket::SendTo(uint8_t* buf, uint32_t buf_len, uint32_t flags, N_XSOCKADDR_IN* to,
                    uint32_t to_len) {
  if (offline_) {
    // Sent, as far as the game can tell. Delivered when one of the process's own sockets is bound to the port
    // (whatever the address: there is no other machine); lost otherwise, as on a network with nobody listening.
    bool delivered = false;
    uint16_t port = 0;
    if (to) {
      port = to->sin_port;
      std::lock_guard<std::mutex> lock(g_offline_mutex);
      for (XSocket* target : g_offline_sockets) {
        if (target->bound_ && target->bound_port_ == port && target->type_ == type_) {
          delivered = target->QueuePacket(0x7F000001u, bound_port_, buf, buf_len);  // from 127.0.0.1
          break;
        }
      }
    }
    OfflineLog("sendto of {} bytes to port {}: {}", buf_len, port,
               delivered ? "delivered to this process's own socket" : "nobody listens there");
    return int(buf_len);
  }

  // Send 2 copies of the packet: One to XNet (for network security) and an
  // unencrypted copy for other Xenia hosts.
  // TODO(DrChat): Enable when I commit XNet.
  /*
  auto xam = kernel_state()->GetKernelModule<xam::XamModule>("xam.xex");
  auto xnet = xam->xnet();
  if (xnet) {
    xnet->SendPacket(this, to, buf, buf_len);
  }
  */

  sockaddr_in nto = to ? NativeIn(uint16_t(to->sin_port), uint32_t(to->sin_addr)) : sockaddr_in{};
  if (to && uint32_t(type_) == 2 && uint16_t(to->sin_port) != 0 && uint16_t(to->sin_port) < 1024) {
    // See kLowPortShift.
    uint16_t known = 0;
    {
      std::lock_guard<std::mutex> lock(g_low_port_mutex);
      const auto it = g_low_port_peers.find(LowPortKey(uint32_t(to->sin_addr), uint16_t(to->sin_port)));
      if (it != g_low_port_peers.end()) known = it->second;
    }
    if (known) {
      nto = NativeIn(known, uint32_t(to->sin_addr));
    } else {
#if defined(__SWITCH__)
      sockaddr_in other = NativeIn(uint16_t(uint16_t(to->sin_port) + kLowPortShift), uint32_t(to->sin_addr));
      sendto(native_handle_, reinterpret_cast<char*>(buf), buf_len, flags, (sockaddr*)&other, socklen_t(sizeof(other)));
#endif
    }
  }
  const int sent = sendto(native_handle_, reinterpret_cast<char*>(buf), buf_len, flags,
                          to ? (sockaddr*)&nto : nullptr, to ? socklen_t(sizeof(nto)) : 0);
  if (sent < 0) last_error_ = rex::net::last_error_wsa();
  if (uint32_t(type_) == 2) {
    static std::atomic<uint32_t> traced{0};
    const uint32_t n = traced.fetch_add(1);
    if (n < 40 || n % 500 == 0 || sent < 0) {
      REXSYS_INFO("[net] datagram {} out: {} bytes to {:08X}:{} from port {} -> {} (errno {}; first bytes {:02X} {:02X} {:02X} {:02X})",
                  n + 1, buf_len, to ? uint32_t(to->sin_addr) : 0, to ? uint16_t(to->sin_port) : 0, uint16_t(bound_port_),
                  sent, sent < 0 ? errno : 0, buf_len > 0 ? buf[0] : 0, buf_len > 1 ? buf[1] : 0, buf_len > 2 ? buf[2] : 0,
                  buf_len > 3 ? buf[3] : 0);
    }
  }
  return sent;
}

bool XSocket::QueuePacket(uint32_t src_ip, uint16_t src_port, const uint8_t* buf, size_t len) {
  packet* pkt = reinterpret_cast<packet*>(new uint8_t[sizeof(packet) + len]);
  pkt->src_ip = src_ip;
  pkt->src_port = src_port;

  pkt->data_len = (uint16_t)len;
  std::memcpy(pkt->data, buf, len);

  {
    std::lock_guard<std::mutex> lock(incoming_packet_mutex_);
    incoming_packets_.push((uint8_t*)pkt);
  }
  incoming_cv_.notify_one();  // an offline socket's blocked RecvFrom

  // TODO: Limit on number of incoming packets?
  return true;
}

}  // namespace rex::system
