/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

// Disable warnings about unused parameters for kernel functions
#pragma GCC diagnostic ignored "-Wunused-parameter"

#include <chrono>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <thread>
#include <vector>
#include <map>
#include <mutex>
#include <random>

#if REX_PLATFORM_MAC
#include <sys/select.h>
#endif

#include <rex/cvar.h>
#include <rex/chrono/clock.h>
#include <rex/kernel/xam/module.h>
#include <rex/kernel/xam/online_provider.h>
#include <rex/net/socket.h>
#include <rex/kernel/xam/private.h>
#include <rex/kernel/xboxkrnl/error.h>
#include <rex/kernel/xboxkrnl/threading.h>
#include <rex/logging.h>
#include <rex/hook.h>
#include <rex/types.h>
#include <rex/string.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xevent.h>
#include <rex/system/xsocket.h>
#include <rex/system/xthread.h>
#include <rex/thread.h>
#include <rex/system/xtypes.h>

#if REX_PLATFORM_WIN32
// NOTE: must be included last as it expects windows.h to already be included.
#define _WINSOCK_DEPRECATED_NO_WARNINGS  // inet_addr
#include <winsock2.h>                    // NOLINT(build/include_order)
#elif REX_PLATFORM_LINUX || REX_PLATFORM_MAC
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

REXCVAR_DECLARE(bool, net_offline_sockets);  // system/xsocket.cpp (port 55)

namespace rex {
namespace kernel {
namespace xam {
using namespace rex::system;
using namespace rex::system::xam;

// https://github.com/G91/TitanOffLine/blob/1e692d9bb9dfac386d08045ccdadf4ae3227bb5e/xkelib/xam/xamNet.h
enum {
  XNCALLER_INVALID = 0x0,
  XNCALLER_TITLE = 0x1,
  XNCALLER_SYSAPP = 0x2,
  XNCALLER_XBDM = 0x3,
  XNCALLER_TEST = 0x4,
  NUM_XNCALLER_TYPES = 0x4,
};

// https://github.com/pmrowla/hl2sdk-csgo/blob/master/common/xbox/xboxstubs.h
typedef struct {
  // FYI: IN_ADDR should be in network-byte order.
  in_addr ina;                    // IP address (zero if not static/DHCP)
  in_addr inaOnline;              // Online IP address (zero if not online)
  rex::be<uint16_t> wPortOnline;  // Online port
  uint8_t abEnet[6];              // Ethernet MAC address
  uint8_t abOnline[20];           // Online identification
} XNADDR;

typedef struct {
  rex::be<int32_t> status;
  rex::be<uint32_t> cina;
  in_addr aina[8];
} XNDNS;

typedef struct {
  uint8_t flags;
  uint8_t reserved;
  rex::be<uint16_t> probes_xmit;
  rex::be<uint16_t> probes_recv;
  rex::be<uint16_t> data_len;
  rex::be<uint32_t> data_ptr;
  rex::be<uint16_t> rtt_min_in_msecs;
  rex::be<uint16_t> rtt_med_in_msecs;
  rex::be<uint32_t> up_bits_per_sec;
  rex::be<uint32_t> down_bits_per_sec;
} XNQOSINFO;

typedef struct {
  rex::be<uint32_t> count;
  rex::be<uint32_t> count_pending;
  XNQOSINFO info[1];
} XNQOS;

struct Xsockaddr_t {
  rex::be<uint16_t> sa_family;
  char sa_data[14];
};

struct X_WSADATA {
  rex::be<uint16_t> version;
  rex::be<uint16_t> version_high;
  char description[256 + 1];
  char system_status[128 + 1];
  rex::be<uint16_t> max_sockets;
  rex::be<uint16_t> max_udpdg;
  rex::be<uint32_t> vendor_info_ptr;
};

struct XWSABUF {
  rex::be<uint32_t> len;
  rex::be<uint32_t> buf_ptr;
};

struct XWSAOVERLAPPED {
  rex::be<uint32_t> internal;
  rex::be<uint32_t> internal_high;
  union {
    struct {
      rex::be<uint32_t> low;
      rex::be<uint32_t> high;
    } offset;  // must be named to avoid GCC error
    rex::be<uint32_t> pointer;
  };
  rex::be<uint32_t> event_handle;
};

void LoadSockaddr(const uint8_t* ptr, sockaddr* out_addr) {
  out_addr->sa_family = memory::load_and_swap<uint16_t>(ptr + 0);
  switch (out_addr->sa_family) {
    case AF_INET: {
      auto in_addr = reinterpret_cast<sockaddr_in*>(out_addr);
      in_addr->sin_port = memory::load_and_swap<uint16_t>(ptr + 2);
      // Maybe? Depends on type.
      in_addr->sin_addr.s_addr = *(uint32_t*)(ptr + 4);
      break;
    }
    default:
      assert_unhandled_case(out_addr->sa_family);
      break;
  }
}

void StoreSockaddr(const sockaddr& addr, uint8_t* ptr) {
  switch (addr.sa_family) {
    case AF_UNSPEC:
      std::memset(ptr, 0, sizeof(addr));
      break;
    case AF_INET: {
      auto& in_addr = reinterpret_cast<const sockaddr_in&>(addr);
      memory::store_and_swap<uint16_t>(ptr + 0, in_addr.sin_family);
      memory::store_and_swap<uint16_t>(ptr + 2, in_addr.sin_port);
      // Maybe? Depends on type.
      memory::store_and_swap<uint32_t>(ptr + 4, in_addr.sin_addr.s_addr);
      break;
    }
    default:
      assert_unhandled_case(addr.sa_family);
      break;
  }
}

// https://github.com/joolswills/mameox/blob/master/MAMEoX/Sources/xbox_Network.cpp#L136
struct XNetStartupParams {
  uint8_t cfgSizeOfStruct;
  uint8_t cfgFlags;
  uint8_t cfgSockMaxDgramSockets;
  uint8_t cfgSockMaxStreamSockets;
  uint8_t cfgSockDefaultRecvBufsizeInK;
  uint8_t cfgSockDefaultSendBufsizeInK;
  uint8_t cfgKeyRegMax;
  uint8_t cfgSecRegMax;
  uint8_t cfgQosDataLimitDiv4;
  uint8_t cfgQosProbeTimeoutInSeconds;
  uint8_t cfgQosProbeRetries;
  uint8_t cfgQosSrvMaxSimultaneousResponses;
  uint8_t cfgQosPairWaitTimeInSeconds;
};

XNetStartupParams xnet_startup_params = {};

u32 NetDll_XNetStartup_entry(u32 caller, ppc_ptr_t<XNetStartupParams> params) {
  if (params) {
    assert_true(params->cfgSizeOfStruct == sizeof(XNetStartupParams));
    std::memcpy(&xnet_startup_params, params, sizeof(XNetStartupParams));
  }

  auto xam = REX_KERNEL_STATE()->GetKernelModule<XamModule>("xam.xex");

  /*
  if (!xam->xnet()) {
    auto xnet = new XNet(REX_KERNEL_STATE());
    xnet->Initialize();

    xam->set_xnet(xnet);
  }
  */

  return 0;
}

u32 NetDll_XNetCleanup_entry(u32 caller, mapped_void params) {
  auto xam = REX_KERNEL_STATE()->GetKernelModule<XamModule>("xam.xex");
  // auto xnet = xam->xnet();
  // xam->set_xnet(nullptr);

  // TODO: Shut down and delete.
  // delete xnet;

  return 0;
}

u32 NetDll_XNetGetOpt_entry(u32 one, u32 option_id, mapped_void buffer_ptr,
                            mapped_u32 buffer_size) {
  assert_true(one == 1);
  switch (option_id) {
    case 1:
      if (*buffer_size < sizeof(XNetStartupParams)) {
        *buffer_size = sizeof(XNetStartupParams);
        return 0x2738;  // WSAEMSGSIZE
      }
      std::memcpy(buffer_ptr, &xnet_startup_params, sizeof(XNetStartupParams));
      return 0;
    default:
      REXKRNL_ERROR("NetDll_XNetGetOpt: option {} unimplemented", option_id);
      return 0x2726;  // WSAEINVAL
  }
}

u32 NetDll_XNetRandom_entry(u32 caller, mapped_void buffer_ptr, u32 length) {
  // For now, constant values.
  // This makes replicating things easier.
  std::memset(buffer_ptr, 0xBB, length);
  rex::memory::MarkExportWrite(buffer_ptr.host_address(), length);  // port 1737

  return 0;
}

u32 NetDll_WSAStartup_entry(u32 caller, u16 version, ppc_ptr_t<X_WSADATA> data_ptr) {
// TODO(benvanik): abstraction layer needed.
#if REX_PLATFORM_WIN32
  WSADATA wsaData;
  ZeroMemory(&wsaData, sizeof(WSADATA));
  int ret = WSAStartup(version, &wsaData);

  auto data_out = REX_KERNEL_MEMORY()->TranslateVirtual(data_ptr.guest_address());

  if (data_ptr) {
    data_ptr->version = wsaData.wVersion;
    data_ptr->version_high = wsaData.wHighVersion;
    std::memcpy(&data_ptr->description, wsaData.szDescription, 0x100);
    std::memcpy(&data_ptr->system_status, wsaData.szSystemStatus, 0x80);
    data_ptr->max_sockets = wsaData.iMaxSockets;
    data_ptr->max_udpdg = wsaData.iMaxUdpDg;

    // Some games (5841099F) want this value round-tripped - they'll compare if
    // it changes and bugcheck if it does.
    uint32_t vendor_ptr = memory::load_and_swap<uint32_t>(data_out + 0x190);
    memory::store_and_swap<uint32_t>(data_out + 0x190, vendor_ptr);
  }
#else
  int ret = 0;
  if (data_ptr) {
    // Guess these values!
    data_ptr->version = version;
    data_ptr->description[0] = '\0';
    data_ptr->system_status[0] = '\0';
    data_ptr->max_sockets = 100;
    data_ptr->max_udpdg = 1024;
  }
#endif

  // DEBUG
  /*
  auto xam = REX_KERNEL_STATE()->GetKernelModule<XamModule>("xam.xex");
  if (!xam->xnet()) {
    auto xnet = new XNet(REX_KERNEL_STATE());
    xnet->Initialize();

    xam->set_xnet(xnet);
  }
  */

  return ret;
}

u32 NetDll_WSACleanup_entry(u32 caller) {
  // This does nothing. Xenia needs WSA running.
  return 0;
}

u32 NetDll_WSAGetLastError_entry() {
  return XThread::GetLastError();
}

// burnout-nx MP-B (2026-12-06): WSARecvFrom for real. One non-blocking receive first; when nothing has arrived and the
// title gave an OVERLAPPED, the receive stays pending (WSA_IO_PENDING) and a 1 ms poller completes it: the count in
// InternalHigh, the event set. WSAGetOverlappedResult then gives the count once. Only the first buffer is filled (the
// title here passes one).
bool GuestNetworkOn();  // the guest_network cvar (defined below, with socket())
namespace {
#if REX_PLATFORM_WIN32
using NativeSocket = SOCKET;
void CloseNativeSocket(NativeSocket s) { closesocket(s); }
#else
using NativeSocket = int;
void CloseNativeSocket(NativeSocket s) { close(s); }
#endif

// Has the native socket something to read (within `wait_ms`)?
bool NativeReadable(uint64_t handle, int wait_ms) {
  const NativeSocket s = NativeSocket(handle);
  fd_set set;
  FD_ZERO(&set);
  FD_SET(s, &set);
  timeval tv;
  tv.tv_sec = wait_ms / 1000;
  tv.tv_usec = (wait_ms % 1000) * 1000;
  return select(int(s) + 1, &set, nullptr, nullptr, &tv) > 0;
}

struct PendingRecv {
  object_ref<XSocket> socket;
  uint32_t buffer = 0, length = 0, from = 0, from_length = 0, overlapped = 0;
};
// burnout-nx MP-B (console run 2, 2026-12-06): the background workers below are the SDK's own threads. A std::thread
// cannot be made in the Switch build (its constructor fails and detach() then throws: the title ended at its first
// XNetQosLookup). Each worker is started once and stays (it sleeps while it has nothing to do).
std::mutex g_net_threads_mutex;
std::vector<std::unique_ptr<rex::thread::Thread>> g_net_threads;
bool StartNetThread(const char* name, std::function<void()> body) {
  rex::thread::Thread::CreationParameters params;
  params.stack_size = 256 * 1024;
  auto thread = rex::thread::Thread::Create(params, std::move(body));
  if (!thread) {
    REXLOG_WARN("[mp] the {} thread was not made", name);
    return false;
  }
  thread->set_name(name);
  std::lock_guard lock(g_net_threads_mutex);
  g_net_threads.push_back(std::move(thread));
  return true;
}

std::mutex g_recv_mutex;
std::vector<PendingRecv> g_recv_pending;
std::map<uint32_t, uint32_t> g_recv_completed;  // by the guest OVERLAPPED: bytes received
bool g_recv_poller = false;

// One receive into guest memory; -2: nothing there yet; -1: an error; else the byte count.
int ReceiveInto(XSocket* socket, uint32_t buffer, uint32_t length, uint32_t from, uint32_t from_length) {
  if (socket->offline() || !NativeReadable(socket->native_handle(), 0)) return -2;
  N_XSOCKADDR_IN native_from;
  uint32_t native_length = sizeof(native_from);
  const int got = socket->RecvFrom(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(buffer), length, 0, &native_from,
                                   &native_length);
  if (got < 0) return -1;
  rex::memory::MarkExportWrite(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(buffer), size_t(got));  // port 1737
  if (from) {
    auto* out = REX_KERNEL_MEMORY()->TranslateVirtual<XSOCKADDR_IN*>(from);
    out->sin_family = native_from.sin_family;
    out->sin_port = native_from.sin_port;
    out->sin_addr = native_from.sin_addr;
    std::memset(out->x_sin_zero, 0, sizeof(out->x_sin_zero));
  }
  if (from_length) *REX_KERNEL_MEMORY()->TranslateVirtual<rex::be<uint32_t>*>(from_length) = sizeof(XSOCKADDR_IN);
  return got;
}

void RecvPoller() {
  bool idle = false;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(idle ? 20 : 1));
    std::lock_guard lock(g_recv_mutex);
    for (size_t i = 0; i < g_recv_pending.size();) {
      const PendingRecv& p = g_recv_pending[i];
      const int got = ReceiveInto(p.socket.get(), p.buffer, p.length, p.from, p.from_length);
      if (got == -2) {
        ++i;
        continue;
      }
      auto* ov = REX_KERNEL_MEMORY()->TranslateVirtual<XWSAOVERLAPPED*>(p.overlapped);
      const uint32_t count = got < 0 ? 0 : uint32_t(got);
      ov->internal = 0;
      ov->internal_high = count;
      g_recv_completed[p.overlapped] = count;
      if (const uint32_t event = ov->event_handle) xboxkrnl::xeNtSetEvent(event, nullptr);
      g_recv_pending.erase(g_recv_pending.begin() + ptrdiff_t(i));
    }
    idle = g_recv_pending.empty();
  }
}
}  // namespace

u32 NetDll_WSARecvFrom_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XWSABUF> buffers_ptr,
                             u32 buffer_count, mapped_u32 num_bytes_recv, mapped_u32 flags_ptr, u32 from_addr,
                             u32 from_length_ptr, u32 overlapped_ptr, mapped_void completion_routine_ptr) {
  if (!ActiveOnlineProvider() && !GuestNetworkOn()) {
    return -1;  // as before MP-B: nothing is received offline
  }
  if (!buffers_ptr || !buffer_count) {
    XThread::SetLastError(0x2726);  // WSAEINVAL
    return -1;
  }
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    XThread::SetLastError(0x2736);  // WSAENOTSOCK
    return -1;
  }
  const uint32_t buffer = buffers_ptr[0].buf_ptr, length = buffers_ptr[0].len;
  const int got = ReceiveInto(socket.get(), buffer, length, from_addr, from_length_ptr);
  {
    static std::atomic<uint32_t> traced{0};  // MP-B, console run 5: which receives the title asks for
    if (traced.fetch_add(1) < 60) {
      REXKRNL_INFO("[net] WSARecvFrom: socket {:08X} (port {}) overlapped {:08X} length {} -> {}", socket_handle,
                   socket->bound_port(), overlapped_ptr, length, got);
    }
  }
  if (got >= 0) {
    if (num_bytes_recv) *num_bytes_recv = uint32_t(got);
    return 0;
  }
  if (got == -2 && overlapped_ptr) {
    auto* ov = REX_KERNEL_MEMORY()->TranslateVirtual<XWSAOVERLAPPED*>(overlapped_ptr);
    ov->internal = 0x103;  // STATUS_PENDING
    if (const uint32_t event = ov->event_handle) xboxkrnl::xeNtClearEvent(event);
    std::lock_guard lock(g_recv_mutex);
    g_recv_completed.erase(overlapped_ptr);
    for (size_t i = 0; i < g_recv_pending.size();) {
      if (g_recv_pending[i].overlapped == overlapped_ptr) g_recv_pending.erase(g_recv_pending.begin() + ptrdiff_t(i));
      else ++i;
    }
    PendingRecv p;
    p.socket = socket;
    p.buffer = buffer;
    p.length = length;
    p.from = from_addr;
    p.from_length = from_length_ptr;
    p.overlapped = overlapped_ptr;
    g_recv_pending.push_back(std::move(p));
    if (!g_recv_poller) {
      g_recv_poller = StartNetThread("MP receive poller", &RecvPoller);
    }
    XThread::SetLastError(0x3E5);  // WSA_IO_PENDING
    return -1;
  }
  XThread::SetLastError(0x2733);  // WSAEWOULDBLOCK
  return -1;
}

u32 NetDll_WSAGetOverlappedResult_entry(u32 caller, u32 socket_handle, u32 overlapped_ptr, mapped_u32 transferred,
                                        u32 wait, mapped_u32 flags) {
  std::lock_guard lock(g_recv_mutex);
  const auto it = g_recv_completed.find(overlapped_ptr);
  {
    static std::atomic<uint32_t> traced{0};
    if (traced.fetch_add(1) < 60) {
      REXKRNL_INFO("[net] WSAGetOverlappedResult: overlapped {:08X} -> {}", overlapped_ptr,
                   it == g_recv_completed.end() ? -1 : int(it->second));
    }
  }
  if (it == g_recv_completed.end()) {
    XThread::SetLastError(0x3E4);  // WSA_IO_INCOMPLETE
    return 0;
  }
  if (transferred) *transferred = it->second;
  if (flags) *flags = 0;
  g_recv_completed.erase(it);
  return 1;
}

// getsockname / getpeername: the native socket's own answer.
namespace {
uint32_t SocketName(uint32_t socket_handle, ppc_ptr_t<XSOCKADDR_IN> name, mapped_u32 name_length, bool peer) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket || socket->offline()) {
    XThread::SetLastError(0x2736);  // WSAENOTSOCK
    return uint32_t(-1);
  }
  sockaddr_in native{};
#if REX_PLATFORM_WIN32
  int length = sizeof(native);
#else
  socklen_t length = sizeof(native);
#endif
  const NativeSocket s = NativeSocket(socket->native_handle());
  const int result = peer ? getpeername(s, reinterpret_cast<sockaddr*>(&native), &length)
                          : getsockname(s, reinterpret_cast<sockaddr*>(&native), &length);
  if (result != 0) {
    XThread::SetLastError(rex::net::last_error_wsa());
    return uint32_t(-1);
  }
  if (name) {
    name->sin_family = 2;  // AF_INET
    name->sin_port = ntohs(native.sin_port);
    name->sin_addr = ntohl(native.sin_addr.s_addr);
    std::memset(name->x_sin_zero, 0, sizeof(name->x_sin_zero));
  }
  if (name_length) *name_length = sizeof(XSOCKADDR_IN);
  return 0;
}
}  // namespace

u32 NetDll_getsockname_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XSOCKADDR_IN> name, mapped_u32 name_length) {
  return SocketName(socket_handle, name, name_length, false);
}

u32 NetDll_getpeername_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XSOCKADDR_IN> name, mapped_u32 name_length) {
  return SocketName(socket_handle, name, name_length, true);
}

// If the socket is a VDP socket, buffer 0 is the game data length, and buffer 1
// is the unencrypted game data.
u32 NetDll_WSASendTo_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XWSABUF> buffers,
                           u32 num_buffers, mapped_u32 num_bytes_sent, u32 flags,
                           ppc_ptr_t<XSOCKADDR_IN> to_ptr, u32 to_len,
                           ppc_ptr_t<XWSAOVERLAPPED> overlapped, mapped_void completion_routine) {
  assert(!overlapped);
  assert(!completion_routine);

  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  // Our sockets implementation doesn't support multiple buffers, so we need
  // to combine the buffers the game has given us!
  std::vector<uint8_t> combined_buffer_mem;
  uint32_t combined_buffer_size = 0;
  uint32_t combined_buffer_offset = 0;
  for (uint32_t i = 0; i < num_buffers; i++) {
    combined_buffer_size += buffers[i].len;
    combined_buffer_mem.resize(combined_buffer_size);
    uint8_t* combined_buffer = combined_buffer_mem.data();

    std::memcpy(combined_buffer + combined_buffer_offset,
                REX_KERNEL_MEMORY()->TranslateVirtual(buffers[i].buf_ptr), buffers[i].len);
    combined_buffer_offset += buffers[i].len;
  }

  N_XSOCKADDR_IN native_to(to_ptr);
  socket->SendTo(combined_buffer_mem.data(), combined_buffer_size, flags, &native_to, to_len);

  // TODO: Instantly complete overlapped

  return 0;
}

u32 NetDll_WSAWaitForMultipleEvents_entry(u32 num_events, mapped_u32 events, u32 wait_all,
                                          u32 timeout, u32 alertable) {
  if (num_events > 64) {
    XThread::SetLastError(87);  // ERROR_INVALID_PARAMETER
    return ~0u;
  }

  uint64_t timeout_wait = (uint64_t)timeout;

  X_STATUS result = 0;
  do {
    // burnout-nx MP-B (console run 5, 2026-12-06): the kernel's wait type is 0 for "all" and 1 for "any", the
    // reverse of Winsock's fWaitAll, which was passed through as it was. The title's receive thread waits for ANY of
    // its wake event and its sockets' events; waiting for all of them it took one datagram per socket and then
    // slept for good, so no link between two players ever came up. (Xerenge's SDK has this conversion.)
    result = xboxkrnl::xeNtWaitForMultipleObjectsEx(num_events, events, wait_all ? 0 : 1, 1, alertable,
                                                    timeout != -1 ? &timeout_wait : nullptr);
  } while (result == X_STATUS_ALERTED);

  {
    static std::atomic<uint32_t> traced{0};
    if (traced.fetch_add(1) < 60) {
      REXKRNL_INFO("[net] WSAWaitForMultipleEvents: {} events, timeout {} -> status {:08X}", num_events, timeout,
                   uint32_t(result));
    }
  }
  if (XFAILED(result)) {
    uint32_t error = xboxkrnl::xeRtlNtStatusToDosError(result);
    XThread::SetLastError(error);
    return ~0u;
  }
  return 0;
}

u32 NetDll_WSACreateEvent_entry() {
  auto ev = object_ref<XEvent>(new XEvent(REX_KERNEL_STATE()));
  ev->Initialize(true, false);
  return ev->handle();
}

u32 NetDll_WSACloseEvent_entry(u32 event_handle) {
  X_STATUS result = REX_KERNEL_OBJECTS()->ReleaseHandle(event_handle);
  if (XFAILED(result)) {
    uint32_t error = xboxkrnl::xeRtlNtStatusToDosError(result);
    XThread::SetLastError(error);
    return 0;
  }
  return 1;
}

u32 NetDll_WSAResetEvent_entry(u32 event_handle) {
  X_STATUS result = xboxkrnl::xeNtClearEvent(event_handle);
  if (XFAILED(result)) {
    uint32_t error = xboxkrnl::xeRtlNtStatusToDosError(result);
    XThread::SetLastError(error);
    return 0;
  }
  return 1;
}

u32 NetDll_WSASetEvent_entry(u32 event_handle) {
  X_STATUS result = xboxkrnl::xeNtSetEvent(event_handle, nullptr);
  if (XFAILED(result)) {
    uint32_t error = xboxkrnl::xeRtlNtStatusToDosError(result);
    XThread::SetLastError(error);
    return 0;
  }
  return 1;
}

struct XnAddrStatus {
  // Address acquisition is not yet complete
  static const uint32_t XNET_GET_XNADDR_PENDING = 0x00000000;
  // XNet is uninitialized or no debugger found
  static const uint32_t XNET_GET_XNADDR_NONE = 0x00000001;
  // Host has ethernet address (no IP address)
  static const uint32_t XNET_GET_XNADDR_ETHERNET = 0x00000002;
  // Host has statically assigned IP address
  static const uint32_t XNET_GET_XNADDR_STATIC = 0x00000004;
  // Host has DHCP assigned IP address
  static const uint32_t XNET_GET_XNADDR_DHCP = 0x00000008;
  // Host has PPPoE assigned IP address
  static const uint32_t XNET_GET_XNADDR_PPPOE = 0x00000010;
  // Host has one or more gateways configured
  static const uint32_t XNET_GET_XNADDR_GATEWAY = 0x00000020;
  // Host has one or more DNS servers configured
  static const uint32_t XNET_GET_XNADDR_DNS = 0x00000040;
  // Host is currently connected to online service
  static const uint32_t XNET_GET_XNADDR_ONLINE = 0x00000080;
  // Network configuration requires troubleshooting
  static const uint32_t XNET_GET_XNADDR_TROUBLESHOOT = 0x00008000;
};

u32 NetDll_XNetGetTitleXnAddr_entry(u32 caller, ppc_ptr_t<XNADDR> addr_ptr) {
  // Just return a loopback address atm.
  addr_ptr->ina.s_addr = htonl(INADDR_LOOPBACK);
  // burnout-nx MP-B: while online play is active the title's address is this console's LAN address, marked as
  // connected to the online service (EA's DirtySock waits for XNET_GET_XNADDR_ONLINE before it reports 'onln'), with
  // an Ethernet and an online identity made from the address so that two consoles never share one.
  if (const auto* provider = ActiveOnlineProvider()) {
    if (const uint32_t local = provider->local_address(provider->user)) {
      addr_ptr->ina.s_addr = local;
      addr_ptr->inaOnline.s_addr = local;
      addr_ptr->wPortOnline = 3074;
      uint8_t ip[4];
      std::memcpy(ip, &local, 4);
      addr_ptr->abEnet[0] = 0x02;  // locally administered
      addr_ptr->abEnet[1] = 0x58;
      std::memcpy(addr_ptr->abEnet + 2, ip, 4);
      for (int i = 0; i < 20; ++i) addr_ptr->abOnline[i] = uint8_t((0x5A + i) ^ ip[i % 4]);
      return XnAddrStatus::XNET_GET_XNADDR_ETHERNET | XnAddrStatus::XNET_GET_XNADDR_STATIC |
             XnAddrStatus::XNET_GET_XNADDR_GATEWAY | XnAddrStatus::XNET_GET_XNADDR_DNS |
             XnAddrStatus::XNET_GET_XNADDR_ONLINE;
    }
  }
  addr_ptr->inaOnline.s_addr = 0;
  addr_ptr->wPortOnline = 0;

  // TODO(gibbed): A proper mac address.
  // RakNet's 360 version appears to depend on abEnet to create "random" 64-bit
  // numbers. A zero value will cause RakPeer::Startup to fail. This causes
  // 58411436 to crash on startup.
  // The 360-specific code is scrubbed from the RakNet repo, but there's still
  // traces of what it's doing which match the game code.
  // https://github.com/facebookarchive/RakNet/blob/master/Source/RakPeer.cpp#L382
  // https://github.com/facebookarchive/RakNet/blob/master/Source/RakPeer.cpp#L4527
  // https://github.com/facebookarchive/RakNet/blob/master/Source/RakPeer.cpp#L4467
  // "Mac address is a poor solution because you can't have multiple connections
  // from the same system"
  std::memset(addr_ptr->abEnet, 0xCC, 6);

  std::memset(addr_ptr->abOnline, 0, 20);

  return XnAddrStatus::XNET_GET_XNADDR_STATIC;
}

u32 NetDll_XNetGetDebugXnAddr_entry(u32 caller, ppc_ptr_t<XNADDR> addr_ptr) {
  addr_ptr.Zero();

  // XNET_GET_XNADDR_NONE causes caller to gracefully return.
  return XnAddrStatus::XNET_GET_XNADDR_NONE;
}

u32 NetDll_XNetXnAddrToMachineId_entry(u32 caller, ppc_ptr_t<XNADDR> addr_ptr, mapped_u32 id_ptr) {
  // Tell the caller we're not signed in to live (non-zero ret)
  return 1;
}

// burnout-nx MP-B (2026-12-06): the XNet address calls while online play is active. There is no Xbox secure
// channel here: an XNADDR's IN_ADDR is the peer's real IPv4, keys are random numbers nobody checks, and a
// "connection" is up at once. The XNADDRs seen are kept so that XNetInAddrToXnAddr can give them back. A guest
// IN_ADDR passed by value is the address with its first octet in the top byte; `Octets` gives its bytes in order.
namespace {
std::mutex g_xnaddr_mutex;
std::map<uint32_t, XNADDR> g_known_xnaddrs;  // by guest IN_ADDR value

void Octets(uint32_t guest_in_addr, uint8_t out[4]) {
  out[0] = uint8_t(guest_in_addr >> 24);
  out[1] = uint8_t(guest_in_addr >> 16);
  out[2] = uint8_t(guest_in_addr >> 8);
  out[3] = uint8_t(guest_in_addr);
}

uint32_t GuestInAddr(const in_addr& a) {
  uint8_t b[4];
  std::memcpy(b, &a.s_addr, 4);
  return (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
}

// The Ethernet and online identity of the console at an address: made from the address, so every console differs.
void FillXnAddrFor(const uint8_t ip[4], XNADDR* out) {
  std::memset(out, 0, sizeof(*out));
  std::memcpy(&out->ina.s_addr, ip, 4);
  std::memcpy(&out->inaOnline.s_addr, ip, 4);
  out->wPortOnline = 3074;
  out->abEnet[0] = 0x02;  // locally administered
  out->abEnet[1] = 0x58;
  std::memcpy(out->abEnet + 2, ip, 4);
  for (int i = 0; i < 20; ++i) out->abOnline[i] = uint8_t((0x5A + i) ^ ip[i % 4]);
}
}  // namespace

void NetDll_XNetInAddrToString_entry(u32 caller, u32 in_addr, mapped_string string_out,
                                     u32 string_size) {
  if (ActiveOnlineProvider()) {
    uint8_t b[4];
    Octets(in_addr, b);
    rex::string::copy_truncating(string_out, fmt::format("{}.{}.{}.{}", b[0], b[1], b[2], b[3]), string_size);
    return;
  }
  rex::string::copy_truncating(string_out, "666.666.666.666", string_size);
}

// The service's address is the lobby server's own (no security gateway in between).
u32 NetDll_XNetServerToInAddr_entry(u32 caller, u32 in_addr, u32 service_id, mapped_u32 out_in_addr) {
  if (!ActiveOnlineProvider()) return 1;
  if (out_in_addr) *out_in_addr = uint32_t(in_addr);
  return 0;
}

u32 NetDll_XNetConnect_entry(u32 caller, u32 in_addr) {
  return ActiveOnlineProvider() ? 0 : 1;
}

u32 NetDll_XNetGetConnectStatus_entry(u32 caller, u32 in_addr) {
  return ActiveOnlineProvider() ? 2 /* XNET_CONNECT_STATUS_CONNECTED */ : 1;
}

u32 NetDll_XNetCreateKey_entry(u32 caller, mapped_void xnkid, mapped_void xnkey) {
  if (!ActiveOnlineProvider()) return 1;
  std::mt19937 random(uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()) ^
                       uint32_t(std::chrono::system_clock::now().time_since_epoch().count() >> 7));  // no random_device on Switch
  if (xnkid) {
    uint8_t* id = xnkid.as<uint8_t*>();
    for (int i = 0; i < 8; ++i) id[i] = uint8_t(random());
    id[0] = uint8_t((id[0] & 0x0F) | 0x80);  // an online session's id
  }
  if (xnkey) {
    uint8_t* key = xnkey.as<uint8_t*>();
    for (int i = 0; i < 16; ++i) key[i] = uint8_t(random());
  }
  return 0;
}

u32 NetDll_XNetRegisterKey_entry(u32 caller, mapped_void xnkid, mapped_void xnkey) {
  return ActiveOnlineProvider() ? 0 : 1;
}

u32 NetDll_XNetUnregisterKey_entry(u32 caller, mapped_void xnkid) {
  return ActiveOnlineProvider() ? 0 : 1;
}

u32 NetDll_XNetUnregisterInAddr_entry(u32 caller, u32 in_addr) {
  return ActiveOnlineProvider() ? 0 : 1;
}

// This converts a XNet address to an IN_ADDR. The IN_ADDR is used for
// subsequent socket calls (like a handle to a XNet address)
u32 NetDll_XNetXnAddrToInAddr_entry(u32 caller, ppc_ptr_t<XNADDR> xn_addr, mapped_void xid,
                                    mapped_void in_addr) {
  if (!ActiveOnlineProvider() || !xn_addr) return 1;
  struct in_addr source = xn_addr->ina;
  if (!source.s_addr) source = xn_addr->inaOnline;
  if (!source.s_addr) source.s_addr = htonl(INADDR_LOOPBACK);
  const uint32_t value = GuestInAddr(source);
  {
    std::lock_guard lock(g_xnaddr_mutex);
    g_known_xnaddrs[value] = *xn_addr;
  }
  if (in_addr) rex::memory::store_and_swap<uint32_t>(in_addr.as<uint8_t*>(), value);
  return 0;
}

// Does the reverse of the above.
// FIXME: Arguments may not be correct.
u32 NetDll_XNetInAddrToXnAddr_entry(u32 caller, u32 in_addr, ppc_ptr_t<XNADDR> xn_addr,
                                    mapped_void xid) {
  if (!ActiveOnlineProvider()) return 1;
  if (xn_addr) {
    bool known = false;
    {
      std::lock_guard lock(g_xnaddr_mutex);
      const auto it = g_known_xnaddrs.find(uint32_t(in_addr));
      if (it != g_known_xnaddrs.end()) {
        *xn_addr = it->second;
        known = true;
      }
    }
    if (!known) {
      uint8_t ip[4];
      Octets(in_addr, ip);
      FillXnAddrFor(ip, xn_addr.host_address());
    }
  }
  if (xid) std::memset(xid.as<uint8_t*>(), 0, 8);
  return 0;
}

// https://www.google.com/patents/WO2008112448A1?cl=en
// Reserves a port for use by system link
u32 NetDll_XNetSetSystemLinkPort_entry(u32 caller, u32 port) {
  return 1;
}

// https://github.com/ILOVEPIE/Cxbx-Reloaded/blob/master/src/CxbxKrnl/EmuXOnline.h#L39
struct XEthernetStatus {
  static const uint32_t XNET_ETHERNET_LINK_ACTIVE = 0x01;
  static const uint32_t XNET_ETHERNET_LINK_100MBPS = 0x02;
  static const uint32_t XNET_ETHERNET_LINK_10MBPS = 0x04;
  static const uint32_t XNET_ETHERNET_LINK_FULL_DUPLEX = 0x08;
  static const uint32_t XNET_ETHERNET_LINK_HALF_DUPLEX = 0x10;
};

u32 NetDll_XNetGetEthernetLinkStatus_entry(u32 caller) {
  // burnout-nx MP-B: a link while online play is active (the provider only activates with a working network).
  if (ActiveOnlineProvider()) {
    return XEthernetStatus::XNET_ETHERNET_LINK_ACTIVE | XEthernetStatus::XNET_ETHERNET_LINK_100MBPS |
           XEthernetStatus::XNET_ETHERNET_LINK_FULL_DUPLEX;
  }
  return 0;
}

u32 NetDll_XNetDnsLookup_entry(u32 caller, mapped_string host, u32 event_handle, mapped_u32 pdns) {
  // TODO(gibbed): actually implement this
  if (pdns) {
    auto dns_guest = REX_KERNEL_MEMORY()->SystemHeapAlloc(sizeof(XNDNS));
    auto dns = REX_KERNEL_MEMORY()->TranslateVirtual<XNDNS*>(dns_guest);
    dns->status = 1;  // non-zero = error
    *pdns = dns_guest;
  }
  if (event_handle) {
    auto ev = REX_KERNEL_OBJECTS()->LookupObject<XEvent>(event_handle);
    assert_not_null(ev);
    ev->Set(0, false);
  }
  return 0;
}

u32 NetDll_XNetDnsRelease_entry(u32 caller, ppc_ptr_t<XNDNS> dns) {
  if (!dns) {
    return X_STATUS_INVALID_PARAMETER;
  }
  REX_KERNEL_MEMORY()->SystemHeapFree(dns.guest_address());
  return 0;
}

u32 NetDll_XNetQosServiceLookup_entry(u32 caller, u32 flags, u32 event_handle, mapped_u32 pqos) {
  // Set pqos as some games will try accessing it despite non-successful result
  if (pqos) {
    auto qos_guest = REX_KERNEL_MEMORY()->SystemHeapAlloc(sizeof(XNQOS));
    auto qos = REX_KERNEL_MEMORY()->TranslateVirtual<XNQOS*>(qos_guest);
    qos->count = qos->count_pending = 0;
    *pqos = qos_guest;
  }
  if (event_handle) {
    auto ev = REX_KERNEL_OBJECTS()->LookupObject<XEvent>(event_handle);
    assert_not_null(ev);
    ev->Set(0, false);
  }
  return 0;
}

u32 NetDll_XNetQosRelease_entry(u32 caller, ppc_ptr_t<XNQOS> qos) {
  if (!qos) {
    return X_STATUS_INVALID_PARAMETER;
  }
  REX_KERNEL_MEMORY()->SystemHeapFree(qos.guest_address());
  return 0;
}

// burnout-nx MP-B (2026-12-06): quality-of-service probes between consoles, in the wire format of Xerenge's SDK so
// that the two can probe each other: UDP port 3075; a probe is "XQS?" and the session's 8 XNKID bytes; the answer is
// "XQS!", the same 8 bytes, then the host's listen data. A host answers only for a session it listens for (enabled).
namespace {
constexpr uint16_t kQosPort = 3075;
struct QosListener {
  bool enabled = false;
  std::vector<uint8_t> data;
};
std::mutex g_qos_mutex;
std::map<uint64_t, QosListener> g_qos_listeners;  // by the XNKID's bytes
bool g_qos_responder = false;

uint64_t KidKey(const uint8_t* kid) {
  uint64_t key = 0;
  std::memcpy(&key, kid, 8);
  return key;
}

void QosResponder() {
  const NativeSocket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_port = htons(kQosPort);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(s, reinterpret_cast<sockaddr*>(&at), sizeof(at)) != 0) {
    REXLOG_WARN("[mp] QoS: UDP port {} could not be bound; other players cannot measure this console", kQosPort);
    CloseNativeSocket(s);
    std::lock_guard lock(g_qos_mutex);
    g_qos_responder = false;
    return;
  }
  for (;;) {
    if (!NativeReadable(uint64_t(s), 250)) continue;
    uint8_t in[64];
    sockaddr_in from{};
#if REX_PLATFORM_WIN32
    int from_length = sizeof(from);
#else
    socklen_t from_length = sizeof(from);
#endif
    const int got = int(recvfrom(s, reinterpret_cast<char*>(in), sizeof(in), 0, reinterpret_cast<sockaddr*>(&from),
                                 &from_length));
    if (got < 12 || std::memcmp(in, "XQS?", 4) != 0) continue;
    std::vector<uint8_t> out(in, in + 12);
    std::memcpy(out.data(), "XQS!", 4);
    {
      std::lock_guard lock(g_qos_mutex);
      const auto it = g_qos_listeners.find(KidKey(in + 4));
      if (it == g_qos_listeners.end() || !it->second.enabled) continue;
      out.insert(out.end(), it->second.data.begin(), it->second.data.end());
    }
    sendto(s, reinterpret_cast<const char*>(out.data()), int(out.size()), 0, reinterpret_cast<sockaddr*>(&from),
           from_length);
  }
}

struct QosTarget {
  uint32_t address = 0;  // network order; 0: nothing to probe (a service, or no address)
  uint64_t kid = 0;
  bool answered = false;
  uint32_t rtt = 20;
  std::vector<uint8_t> data;
};

void QosLookupWork(std::vector<QosTarget> targets, uint32_t qos_guest, uint32_t event_handle) {
  const NativeSocket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  const auto sent = std::chrono::steady_clock::now();
  bool any = false;
  for (const QosTarget& t : targets) {
    if (!t.address) continue;
    uint8_t probe[12];
    std::memcpy(probe, "XQS?", 4);
    std::memcpy(probe + 4, &t.kid, 8);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(kQosPort);
    to.sin_addr.s_addr = t.address;
    sendto(s, reinterpret_cast<const char*>(probe), sizeof(probe), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
    any = true;
  }
  const auto deadline = sent + std::chrono::milliseconds(600);
  while (any) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    if (left.count() <= 0 || !NativeReadable(uint64_t(s), int(left.count()))) break;
    uint8_t in[1500];
    sockaddr_in from{};
#if REX_PLATFORM_WIN32
    int from_length = sizeof(from);
#else
    socklen_t from_length = sizeof(from);
#endif
    const int got = int(recvfrom(s, reinterpret_cast<char*>(in), sizeof(in), 0, reinterpret_cast<sockaddr*>(&from),
                                 &from_length));
    if (got < 12 || std::memcmp(in, "XQS!", 4) != 0) continue;
    for (QosTarget& t : targets) {
      if (t.answered || t.address != from.sin_addr.s_addr || t.kid != KidKey(in + 4)) continue;
      t.answered = true;
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - sent);
      t.rtt = uint32_t(std::max<int64_t>(1, ms.count()));
      t.data.assign(in + 12, in + got);
      break;
    }
  }
  CloseNativeSocket(s);
  auto* qos = REX_KERNEL_MEMORY()->TranslateVirtual<XNQOS*>(qos_guest);
  for (size_t i = 0; i < targets.size(); ++i) {
    const QosTarget& t = targets[i];
    XNQOSINFO& info = qos->info[i];
    info.flags = 0x01 | 0x02;  // complete, target contacted
    if (!t.data.empty()) {
      const uint32_t copy = REX_KERNEL_MEMORY()->SystemHeapAlloc(uint32_t(t.data.size()));
      std::memcpy(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(copy), t.data.data(), t.data.size());
      info.data_ptr = copy;
      info.data_len = uint16_t(t.data.size());
      info.flags |= 0x08;  // data received
    }
    info.probes_xmit = 4;
    info.probes_recv = 4;
    info.rtt_min_in_msecs = uint16_t(t.rtt);
    info.rtt_med_in_msecs = uint16_t(t.rtt);
    info.up_bits_per_sec = 10'000'000;
    info.down_bits_per_sec = 10'000'000;
  }
  qos->count_pending = 0;
  if (event_handle) {
    if (auto ev = REX_KERNEL_OBJECTS()->LookupObject<XEvent>(event_handle)) ev->Set(0, false);
  }
}

// The lookups wait here for the one worker thread (see StartNetThread): one at a time, in the order asked.
struct QosJob {
  std::vector<QosTarget> targets;
  uint32_t qos_guest = 0;
  uint32_t event_handle = 0;
};
std::mutex g_qos_jobs_mutex;
std::deque<QosJob> g_qos_jobs;
bool g_qos_worker = false;
void QosLookupWorker() {
  for (;;) {
    QosJob job;
    bool have = false;
    {
      std::lock_guard lock(g_qos_jobs_mutex);
      if (!g_qos_jobs.empty()) {
        job = std::move(g_qos_jobs.front());
        g_qos_jobs.pop_front();
        have = true;
      }
    }
    if (have) {
      QosLookupWork(std::move(job.targets), job.qos_guest, job.event_handle);
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
}
}  // namespace

u32 NetDll_XNetQosListen_entry(u32 caller, mapped_void id, mapped_void data, u32 data_size, u32 r7,
                               u32 flags) {
  if (!ActiveOnlineProvider()) return X_ERROR_FUNCTION_FAILED;
  if (!id) return X_STATUS_INVALID_PARAMETER;
  const uint64_t key = KidKey(id.as<uint8_t*>());
  std::lock_guard lock(g_qos_mutex);
  if (flags & 0x10) {  // release
    g_qos_listeners.erase(key);
    return 0;
  }
  QosListener& listener = g_qos_listeners[key];
  if (flags & 0x04) {  // set data
    listener.data.clear();
    if (data && data_size) listener.data.assign(data.as<uint8_t*>(), data.as<uint8_t*>() + uint32_t(data_size));
  }
  if (flags & 0x01) listener.enabled = true;
  if (flags & 0x02) listener.enabled = false;
  if (!g_qos_responder) {
    g_qos_responder = StartNetThread("MP QoS responder", &QosResponder);
  }
  return 0;
}

u32 NetDll_XNetQosLookup_entry(u32 caller, u32 xnaddr_count, mapped_u32 xnaddrs, mapped_u32 xnkids, mapped_u32 xnkeys,
                               u32 service_count, mapped_u32 service_addrs, mapped_u32 service_ids, u32 probes,
                               u32 bits_per_sec, u32 flags, u32 event_handle, mapped_u32 pqos) {
  if (!ActiveOnlineProvider()) return X_ERROR_FUNCTION_FAILED;
  const uint32_t count = uint32_t(xnaddr_count) + uint32_t(service_count);
  std::vector<QosTarget> targets(count);
  for (uint32_t i = 0; i < uint32_t(xnaddr_count); ++i) {
    const uint32_t xn = xnaddrs ? uint32_t(xnaddrs[i]) : 0, kid = xnkids ? uint32_t(xnkids[i]) : 0;
    if (!xn || !kid) continue;
    const auto* address = REX_KERNEL_MEMORY()->TranslateVirtual<const XNADDR*>(xn);
    targets[i].address = address->ina.s_addr ? address->ina.s_addr : address->inaOnline.s_addr;
    targets[i].kid = KidKey(REX_KERNEL_MEMORY()->TranslateVirtual<const uint8_t*>(kid));
  }
  const uint32_t size = 8 + std::max<uint32_t>(count, 1) * sizeof(XNQOSINFO);
  const uint32_t qos_guest = REX_KERNEL_MEMORY()->SystemHeapAlloc(size);
  auto* qos = REX_KERNEL_MEMORY()->TranslateVirtual<XNQOS*>(qos_guest);
  std::memset(qos, 0, size);
  qos->count = count;
  qos->count_pending = count;
  if (pqos) *pqos = qos_guest;
  {
    std::lock_guard lock(g_qos_jobs_mutex);
    g_qos_jobs.push_back({std::move(targets), qos_guest, uint32_t(event_handle)});
    if (!g_qos_worker) g_qos_worker = StartNetThread("MP QoS lookups", &QosLookupWorker);
    if (!g_qos_worker) {  // no thread: answer at once, with nothing measured, so the title does not wait for ever
      QosJob job = std::move(g_qos_jobs.back());
      g_qos_jobs.pop_back();
      QosLookupWork(std::move(job.targets), job.qos_guest, job.event_handle);
    }
  }
  return 0;
}

u32 NetDll_inet_addr_entry(mapped_string addr_ptr) {
  if (!addr_ptr) {
    return -1;
  }

  uint32_t addr = inet_addr(addr_ptr);
  // https://docs.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-inet_addr#return-value
  // Based on console research it seems like x360 uses old version of inet_addr
  // In case of empty string it return 0 instead of -1
  if (addr == -1 && !addr_ptr.value().length()) {
    return 0;
  }

  return rex::byte_swap(addr);
}

// banjo-nx: the game's own sockets (Xbox Live / system link) open host sockets, and a listening one makes
// Windows Firewall ask for permission on every new build. With guest_network = false socket() fails with
// WSAENETDOWN, as on a console with no network cable, and nothing is ever opened on the host.
REXCVAR_DEFINE_BOOL(guest_network, false, "Kernel",
                    "Let the game open network sockets (Xbox Live / system link). false = no network, as with the "
                    "cable unplugged");
bool GuestNetworkOn() { return REXCVAR_GET(guest_network); }

u32 NetDll_socket_entry(u32 caller, u32 af, u32 type, u32 protocol) {
  // port 55: net_offline_sockets gives the game sockets without a host socket (XSocket::Initialize) instead.
  // burnout-nx MP-B: an active online provider opens the guest's network as guest_network would.
  if (!REXCVAR_GET(guest_network) && !REXCVAR_GET(net_offline_sockets) && !ActiveOnlineProvider()) {
    XThread::SetLastError(0x2742);  // WSAENETDOWN
    return uint32_t(-1);
  }
  // burnout-nx MP-B: the Switch starts its socket service only when online play needs it (its buffers cost memory).
  if (!REXCVAR_GET(net_offline_sockets) && !rex::net::socket_service_start()) {
    XThread::SetLastError(0x2742);  // WSAENETDOWN
    return uint32_t(-1);
  }
  auto socket = object_ref<XSocket>(new XSocket(REX_KERNEL_STATE()));
  X_STATUS result =
      socket->Initialize(XSocket::AddressFamily((uint32_t)af), XSocket::Type((uint32_t)type),
                         XSocket::Protocol((uint32_t)protocol));

  if (XFAILED(result)) {
    socket->ReleaseHandle();

    uint32_t error = xboxkrnl::xeRtlNtStatusToDosError(result);
    XThread::SetLastError(error);
    return -1;
  }

  return socket->handle();
}

u32 NetDll_closesocket_entry(u32 caller, u32 socket_handle) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  // TODO: Absolutely delete this object. It is no longer valid after calling
  // closesocket.
  socket->Close();
  socket->ReleaseHandle();
  return 0;
}

i32 NetDll_shutdown_entry(u32 caller, u32 socket_handle, i32 how) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  auto ret = socket->Shutdown(how);
  if (ret == -1) {
    XThread::SetLastError(rex::net::last_error_wsa());  // burnout-nx MP-B: errno mapped off Windows
  }
  return ret;
}

u32 NetDll_setsockopt_entry(u32 caller, u32 socket_handle, u32 level, u32 optname,
                            mapped_void optval_ptr, u32 optlen) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  X_STATUS status = socket->SetOption(level, optname, optval_ptr, optlen);
  return XSUCCEEDED(status) ? 0 : -1;
}

u32 NetDll_ioctlsocket_entry(u32 caller, u32 socket_handle, u32 cmd, mapped_void arg_ptr) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  X_STATUS status = socket->IOControl(cmd, arg_ptr);
  if (XFAILED(status)) {
    XThread::SetLastError(xboxkrnl::xeRtlNtStatusToDosError(status));
    return -1;
  }

  // TODO
  return 0;
}

u32 NetDll_bind_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XSOCKADDR_IN> name, u32 namelen) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  N_XSOCKADDR_IN native_name(name);
  X_STATUS status = socket->Bind(&native_name, namelen);
  if (XFAILED(status)) {
    // burnout-nx MP-B: the host's Winsock code (WSAEWOULDBLOCK for a non-blocking connect) when it has one.
    XThread::SetLastError(socket->last_error() ? socket->last_error()
                                               : xboxkrnl::xeRtlNtStatusToDosError(status));
    return -1;
  }

  return 0;
}

u32 NetDll_connect_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XSOCKADDR> name, u32 namelen) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  N_XSOCKADDR native_name(name);
  // burnout-nx MP-B 0.2.0: the title connects to the lobby's directory on its own fixed port (31860). A server on
  // another port is reached by changing that one destination port here; the directory's answer names the lobby's
  // port itself.
  if (const auto* provider = ActiveOnlineProvider(); provider && provider->service_port) {
    const uint16_t custom = provider->service_port(provider->user);
    const uint8_t* at = reinterpret_cast<const uint8_t*>(native_name.sa_data);
    if (custom && custom != 31860 && ((uint16_t(at[0]) << 8) | at[1]) == 31860) {
      native_name.sa_data[0] = char(custom >> 8);
      native_name.sa_data[1] = char(custom & 0xFF);
      REXKRNL_INFO("[net] the lobby directory is on port {} (the title asked for 31860)", custom);
    }
  }
  X_STATUS status = socket->Connect(&native_name, namelen);
  if (XFAILED(status)) {
    // burnout-nx MP-B: the host's Winsock code (WSAEWOULDBLOCK for a non-blocking connect) when it has one.
    XThread::SetLastError(socket->last_error() ? socket->last_error()
                                               : xboxkrnl::xeRtlNtStatusToDosError(status));
    return -1;
  }

  return 0;
}

u32 NetDll_listen_entry(u32 caller, u32 socket_handle, i32 backlog) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  X_STATUS status = socket->Listen(backlog);
  if (XFAILED(status)) {
    XThread::SetLastError(xboxkrnl::xeRtlNtStatusToDosError(status));
    return -1;
  }

  return 0;
}

u32 NetDll_accept_entry(u32 caller, u32 socket_handle, ppc_ptr_t<XSOCKADDR> addr_ptr,
                        mapped_u32 addrlen_ptr) {
  if (!addr_ptr) {
    // WSAEFAULT
    XThread::SetLastError(0x271E);
    return -1;
  }

  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  N_XSOCKADDR native_addr(addr_ptr);
  int native_len = *addrlen_ptr;
  auto new_socket = socket->Accept(&native_addr, &native_len);
  if (new_socket) {
    addr_ptr->address_family = native_addr.address_family;
    std::memcpy(addr_ptr->sa_data, native_addr.sa_data, *addrlen_ptr - 2);
    *addrlen_ptr = native_len;

    return new_socket->handle();
  } else {
    return -1;
  }
}

struct x_fd_set {
  rex::be<uint32_t> fd_count;
  rex::be<uint32_t> fd_array[64];
};

struct host_set {
  uint32_t count;
  object_ref<XSocket> sockets[64];

  void Load(const x_fd_set* guest_set) {
    assert_true(guest_set->fd_count < 64);
    this->count = guest_set->fd_count;
    for (uint32_t i = 0; i < this->count; ++i) {
      auto socket_handle = static_cast<X_HANDLE>(guest_set->fd_array[i]);
      if (socket_handle == -1) {
        this->count = i;
        break;
      }
      // Convert from Xenia -> native
      auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
      if (!socket) {
        this->count = i;
        break;
      }
      this->sockets[i] = socket;
    }
  }

  void Store(x_fd_set* guest_set) {
    guest_set->fd_count = 0;
    for (uint32_t i = 0; i < this->count; ++i) {
      auto socket = this->sockets[i];
      guest_set->fd_array[guest_set->fd_count++] = socket->handle();
    }
  }

  void Store(fd_set* native_set) {
    FD_ZERO(native_set);
    for (uint32_t i = 0; i < this->count; ++i) {
      FD_SET(this->sockets[i]->native_handle(), native_set);
    }
  }

  void UpdateFrom(fd_set* native_set) {
    uint32_t new_count = 0;
    for (uint32_t i = 0; i < this->count; ++i) {
      auto socket = this->sockets[i];
      if (FD_ISSET(socket->native_handle(), native_set)) {
        this->sockets[new_count++] = socket;
      }
    }
    this->count = new_count;
  }
};

i32 NetDll_select_entry(i32 caller, i32 nfds, ppc_ptr_t<x_fd_set> readfds,
                        ppc_ptr_t<x_fd_set> writefds, ppc_ptr_t<x_fd_set> exceptfds,
                        mapped_void timeout_ptr) {
  host_set host_readfds = {};
  fd_set native_readfds = {};
  if (readfds) {
    host_readfds.Load(readfds);
    host_readfds.Store(&native_readfds);
  }
  host_set host_writefds = {};
  fd_set native_writefds = {};
  if (writefds) {
    host_writefds.Load(writefds);
    host_writefds.Store(&native_writefds);
  }
  host_set host_exceptfds = {};
  fd_set native_exceptfds = {};
  if (exceptfds) {
    host_exceptfds.Load(exceptfds);
    host_exceptfds.Store(&native_exceptfds);
  }
  timeval* timeout_in = nullptr;
  timeval timeout;
  if (timeout_ptr) {
    timeout = {static_cast<int32_t>(timeout_ptr.as_array<int32_t>()[0]),
               static_cast<int32_t>(timeout_ptr.as_array<int32_t>()[1])};
    chrono::Clock::ScaleGuestDurationTimeval(reinterpret_cast<int32_t*>(&timeout.tv_sec),
                                             reinterpret_cast<int32_t*>(&timeout.tv_usec));
    timeout_in = &timeout;
  }
#if !REX_PLATFORM_WIN32
  // burnout-nx MP-B: POSIX select wants the highest host descriptor + 1, not the guest's count.
  nfds = 0;
  for (const host_set* set : {&host_readfds, &host_writefds, &host_exceptfds}) {
    for (uint32_t i = 0; i < set->count; ++i) {
      nfds = std::max<i32>(nfds, i32(set->sockets[i]->native_handle()) + 1);
    }
  }
#endif
  int ret = select(nfds, readfds ? &native_readfds : nullptr, writefds ? &native_writefds : nullptr,
                   exceptfds ? &native_exceptfds : nullptr, timeout_in);
  if (readfds) {
    host_readfds.UpdateFrom(&native_readfds);
    host_readfds.Store(readfds);
  }
  if (writefds) {
    host_writefds.UpdateFrom(&native_writefds);
    host_writefds.Store(writefds);
  }
  if (exceptfds) {
    host_exceptfds.UpdateFrom(&native_exceptfds);
    host_exceptfds.Store(exceptfds);
  }

  // TODO(gibbed): modify ret to be what's actually copied to the guest fd_sets?
  return ret;
}

u32 NetDll_recv_entry(u32 caller, u32 socket_handle, mapped_void buf_ptr, u32 buf_len, u32 flags) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  const int received = socket->Recv(buf_ptr, buf_len, flags);
  if (received > 0) rex::memory::MarkExportWrite(buf_ptr.host_address(), size_t(received));  // port 1737
  if (received < 0) XThread::SetLastError(socket->offline() ? socket->last_error() : rex::net::last_error_wsa());
  return received;
}

u32 NetDll_recvfrom_entry(u32 caller, u32 socket_handle, mapped_void buf_ptr, u32 buf_len,
                          u32 flags, ppc_ptr_t<XSOCKADDR_IN> from_ptr, mapped_u32 fromlen_ptr) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  N_XSOCKADDR_IN native_from;
  if (from_ptr) {
    native_from = *from_ptr;
  }
  uint32_t native_fromlen = fromlen_ptr ? fromlen_ptr.value() : 0;
  int ret =
      socket->RecvFrom(buf_ptr, buf_len, flags, &native_from, fromlen_ptr ? &native_fromlen : 0);
  if (ret > 0) rex::memory::MarkExportWrite(buf_ptr.host_address(), size_t(ret));  // port 1737

  if (from_ptr) {
    from_ptr->sin_family = native_from.sin_family;
    from_ptr->sin_port = native_from.sin_port;
    from_ptr->sin_addr = native_from.sin_addr;
    std::memset(from_ptr->x_sin_zero, 0, sizeof(from_ptr->x_sin_zero));
  }
  if (fromlen_ptr) {
    *fromlen_ptr = native_fromlen;
  }

  if (ret == -1) {
    if (socket->offline()) {
      // peggle2-nx: an offline socket names its own error (WSAEWOULDBLOCK, or WSAEINTR when it was closed).
      XThread::SetLastError(socket->last_error());
      return ret;
    }
// TODO: Better way of getting the error code
    XThread::SetLastError(rex::net::last_error_wsa());  // burnout-nx MP-B: errno mapped off Windows
  }

  return ret;
}

u32 NetDll_send_entry(u32 caller, u32 socket_handle, mapped_void buf_ptr, u32 buf_len, u32 flags) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  const int sent = socket->Send(buf_ptr, buf_len, flags);
  if (sent < 0) XThread::SetLastError(rex::net::last_error_wsa());
  return sent;
}

u32 NetDll_sendto_entry(u32 caller, u32 socket_handle, mapped_void buf_ptr, u32 buf_len, u32 flags,
                        ppc_ptr_t<XSOCKADDR_IN> to_ptr, u32 to_len) {
  auto socket = REX_KERNEL_OBJECTS()->LookupObject<XSocket>(socket_handle);
  if (!socket) {
    // WSAENOTSOCK
    XThread::SetLastError(0x2736);
    return -1;
  }

  N_XSOCKADDR_IN native_to;
  if (to_ptr) native_to = *to_ptr;
  const int sent = socket->SendTo(buf_ptr, buf_len, flags, to_ptr ? &native_to : nullptr, to_len);
  if (sent < 0) XThread::SetLastError(socket->last_error() ? socket->last_error() : rex::net::last_error_wsa());
  return sent;
}

u32 NetDll___WSAFDIsSet_entry(u32 socket_handle, ppc_ptr_t<x_fd_set> fd_set) {
  const uint8_t max_fd_count = std::min((uint32_t)fd_set->fd_count, uint32_t(64));
  for (uint8_t i = 0; i < max_fd_count; i++) {
    if (fd_set->fd_array[i] == socket_handle) {
      return 1;
    }
  }
  return 0;
}

void NetDll_WSASetLastError_entry(u32 error_code) {
  XThread::SetLastError(error_code);
}

}  // namespace xam
}  // namespace kernel
}  // namespace rex

REX_EXPORT(__imp__NetDll_XNetStartup, rex::kernel::xam::NetDll_XNetStartup_entry)
REX_EXPORT(__imp__NetDll_XNetCleanup, rex::kernel::xam::NetDll_XNetCleanup_entry)
REX_EXPORT(__imp__NetDll_XNetGetOpt, rex::kernel::xam::NetDll_XNetGetOpt_entry)
REX_EXPORT(__imp__NetDll_XNetRandom, rex::kernel::xam::NetDll_XNetRandom_entry)
REX_EXPORT(__imp__NetDll_WSAStartup, rex::kernel::xam::NetDll_WSAStartup_entry)
REX_EXPORT(__imp__NetDll_WSACleanup, rex::kernel::xam::NetDll_WSACleanup_entry)
REX_EXPORT(__imp__NetDll_WSAGetLastError, rex::kernel::xam::NetDll_WSAGetLastError_entry)
REX_EXPORT(__imp__NetDll_WSARecvFrom, rex::kernel::xam::NetDll_WSARecvFrom_entry)
REX_EXPORT(__imp__NetDll_WSASendTo, rex::kernel::xam::NetDll_WSASendTo_entry)
REX_EXPORT(__imp__NetDll_WSAWaitForMultipleEvents,
           rex::kernel::xam::NetDll_WSAWaitForMultipleEvents_entry)
REX_EXPORT(__imp__NetDll_WSACreateEvent, rex::kernel::xam::NetDll_WSACreateEvent_entry)
REX_EXPORT(__imp__NetDll_WSACloseEvent, rex::kernel::xam::NetDll_WSACloseEvent_entry)
REX_EXPORT(__imp__NetDll_WSAResetEvent, rex::kernel::xam::NetDll_WSAResetEvent_entry)
REX_EXPORT(__imp__NetDll_WSASetEvent, rex::kernel::xam::NetDll_WSASetEvent_entry)
REX_EXPORT(__imp__NetDll_XNetGetTitleXnAddr, rex::kernel::xam::NetDll_XNetGetTitleXnAddr_entry)
REX_EXPORT(__imp__NetDll_XNetGetDebugXnAddr, rex::kernel::xam::NetDll_XNetGetDebugXnAddr_entry)
REX_EXPORT(__imp__NetDll_XNetXnAddrToMachineId,
           rex::kernel::xam::NetDll_XNetXnAddrToMachineId_entry)
REX_EXPORT(__imp__NetDll_XNetInAddrToString, rex::kernel::xam::NetDll_XNetInAddrToString_entry)
REX_EXPORT(__imp__NetDll_XNetXnAddrToInAddr, rex::kernel::xam::NetDll_XNetXnAddrToInAddr_entry)
REX_EXPORT(__imp__NetDll_XNetInAddrToXnAddr, rex::kernel::xam::NetDll_XNetInAddrToXnAddr_entry)
REX_EXPORT(__imp__NetDll_XNetSetSystemLinkPort,
           rex::kernel::xam::NetDll_XNetSetSystemLinkPort_entry)
REX_EXPORT(__imp__NetDll_XNetGetEthernetLinkStatus,
           rex::kernel::xam::NetDll_XNetGetEthernetLinkStatus_entry)
REX_EXPORT(__imp__NetDll_XNetDnsLookup, rex::kernel::xam::NetDll_XNetDnsLookup_entry)
REX_EXPORT(__imp__NetDll_XNetDnsRelease, rex::kernel::xam::NetDll_XNetDnsRelease_entry)
REX_EXPORT(__imp__NetDll_XNetQosServiceLookup, rex::kernel::xam::NetDll_XNetQosServiceLookup_entry)
REX_EXPORT(__imp__NetDll_XNetQosRelease, rex::kernel::xam::NetDll_XNetQosRelease_entry)
REX_EXPORT(__imp__NetDll_XNetQosListen, rex::kernel::xam::NetDll_XNetQosListen_entry)
REX_EXPORT(__imp__NetDll_inet_addr, rex::kernel::xam::NetDll_inet_addr_entry)
REX_EXPORT(__imp__NetDll_socket, rex::kernel::xam::NetDll_socket_entry)
REX_EXPORT(__imp__NetDll_closesocket, rex::kernel::xam::NetDll_closesocket_entry)
REX_EXPORT(__imp__NetDll_shutdown, rex::kernel::xam::NetDll_shutdown_entry)
REX_EXPORT(__imp__NetDll_setsockopt, rex::kernel::xam::NetDll_setsockopt_entry)
REX_EXPORT(__imp__NetDll_ioctlsocket, rex::kernel::xam::NetDll_ioctlsocket_entry)
REX_EXPORT(__imp__NetDll_bind, rex::kernel::xam::NetDll_bind_entry)
REX_EXPORT(__imp__NetDll_connect, rex::kernel::xam::NetDll_connect_entry)
REX_EXPORT(__imp__NetDll_listen, rex::kernel::xam::NetDll_listen_entry)
REX_EXPORT(__imp__NetDll_accept, rex::kernel::xam::NetDll_accept_entry)
REX_EXPORT(__imp__NetDll_select, rex::kernel::xam::NetDll_select_entry)
REX_EXPORT(__imp__NetDll_recv, rex::kernel::xam::NetDll_recv_entry)
REX_EXPORT(__imp__NetDll_recvfrom, rex::kernel::xam::NetDll_recvfrom_entry)
REX_EXPORT(__imp__NetDll_send, rex::kernel::xam::NetDll_send_entry)
REX_EXPORT(__imp__NetDll_sendto, rex::kernel::xam::NetDll_sendto_entry)
REX_EXPORT(__imp__NetDll___WSAFDIsSet, rex::kernel::xam::NetDll___WSAFDIsSet_entry)
REX_EXPORT(__imp__NetDll_WSASetLastError, rex::kernel::xam::NetDll_WSASetLastError_entry)

REX_EXPORT_STUB(__imp__NetDll_UpnpActionCalculateWorkBufferSize);
REX_EXPORT_STUB(__imp__NetDll_UpnpActionCreate);
REX_EXPORT_STUB(__imp__NetDll_UpnpActionGetResults);
REX_EXPORT_STUB(__imp__NetDll_UpnpCleanup);
REX_EXPORT_STUB(__imp__NetDll_UpnpCloseHandle);
REX_EXPORT_STUB(__imp__NetDll_UpnpDescribeCreate);
REX_EXPORT_STUB(__imp__NetDll_UpnpDescribeGetResults);
REX_EXPORT_STUB(__imp__NetDll_UpnpDoWork);
REX_EXPORT_STUB(__imp__NetDll_UpnpEventCreate);
REX_EXPORT_STUB(__imp__NetDll_UpnpEventGetCurrentState);
REX_EXPORT_STUB(__imp__NetDll_UpnpEventUnsubscribe);
REX_EXPORT_STUB(__imp__NetDll_UpnpSearchCreate);
REX_EXPORT_STUB(__imp__NetDll_UpnpSearchGetDevices);
REX_EXPORT_STUB(__imp__NetDll_UpnpStartup);
REX_EXPORT_STUB(__imp__NetDll_WSACancelOverlappedIO);
REX_EXPORT_STUB(__imp__NetDll_WSAEventSelect);
REX_EXPORT(__imp__NetDll_WSAGetOverlappedResult, rex::kernel::xam::NetDll_WSAGetOverlappedResult_entry)
REX_EXPORT_STUB(__imp__NetDll_WSARecv);
REX_EXPORT_STUB(__imp__NetDll_WSASend);
REX_EXPORT_STUB(__imp__NetDll_WSAStartupEx);
REX_EXPORT_STUB(__imp__NetDll_XHttpCloseHandle);
REX_EXPORT_STUB(__imp__NetDll_XHttpConnect);
REX_EXPORT_STUB(__imp__NetDll_XHttpCrackUrl);
REX_EXPORT_STUB(__imp__NetDll_XHttpCrackUrlW);
REX_EXPORT_STUB(__imp__NetDll_XHttpCreateUrl);
REX_EXPORT_STUB(__imp__NetDll_XHttpCreateUrlW);
REX_EXPORT_STUB(__imp__NetDll_XHttpDoWork);
REX_EXPORT_STUB(__imp__NetDll_XHttpGetPerfCounters);
REX_EXPORT_STUB(__imp__NetDll_XHttpOpen);
REX_EXPORT_STUB(__imp__NetDll_XHttpOpenRequest);
REX_EXPORT_STUB(__imp__NetDll_XHttpOpenRequestUsingMemory);
REX_EXPORT_STUB(__imp__NetDll_XHttpQueryAuthSchemes);
REX_EXPORT_STUB(__imp__NetDll_XHttpQueryHeaders);
REX_EXPORT_STUB(__imp__NetDll_XHttpQueryOption);
REX_EXPORT_STUB(__imp__NetDll_XHttpReadData);
REX_EXPORT_STUB(__imp__NetDll_XHttpReceiveResponse);
REX_EXPORT_STUB(__imp__NetDll_XHttpResetPerfCounters);
REX_EXPORT_STUB(__imp__NetDll_XHttpSendRequest);
REX_EXPORT_STUB(__imp__NetDll_XHttpSetCredentials);
REX_EXPORT_STUB(__imp__NetDll_XHttpSetOption);
REX_EXPORT_STUB(__imp__NetDll_XHttpSetStatusCallback);
REX_EXPORT_STUB(__imp__NetDll_XHttpShutdown);
REX_EXPORT_STUB(__imp__NetDll_XHttpStartup);
REX_EXPORT_STUB(__imp__NetDll_XHttpWriteData);
REX_EXPORT(__imp__NetDll_XNetConnect, rex::kernel::xam::NetDll_XNetConnect_entry)
REX_EXPORT(__imp__NetDll_XNetCreateKey, rex::kernel::xam::NetDll_XNetCreateKey_entry)
REX_EXPORT_STUB(__imp__NetDll_XNetDnsReverseLookup);
REX_EXPORT_STUB(__imp__NetDll_XNetDnsReverseRelease);
REX_EXPORT_STUB(__imp__NetDll_XNetGetBroadcastVersionStatus);
REX_EXPORT(__imp__NetDll_XNetGetConnectStatus, rex::kernel::xam::NetDll_XNetGetConnectStatus_entry)
REX_EXPORT_STUB(__imp__NetDll_XNetGetSystemLinkPort);
REX_EXPORT_STUB(__imp__NetDll_XNetGetXnAddrPlatform);
REX_EXPORT_STUB(__imp__NetDll_XNetInAddrToServer);
REX_EXPORT_STUB(__imp__NetDll_XNetQosGetListenStats);
REX_EXPORT(__imp__NetDll_XNetQosLookup, rex::kernel::xam::NetDll_XNetQosLookup_entry)
REX_EXPORT(__imp__NetDll_XNetRegisterKey, rex::kernel::xam::NetDll_XNetRegisterKey_entry)
REX_EXPORT_STUB(__imp__NetDll_XNetReplaceKey);
REX_EXPORT(__imp__NetDll_XNetServerToInAddr, rex::kernel::xam::NetDll_XNetServerToInAddr_entry)
REX_EXPORT_STUB(__imp__NetDll_XNetSetOpt);
REX_EXPORT_STUB(__imp__NetDll_XNetStartupEx);
REX_EXPORT_STUB(__imp__NetDll_XNetTsAddrToInAddr);
REX_EXPORT(__imp__NetDll_XNetUnregisterInAddr, rex::kernel::xam::NetDll_XNetUnregisterInAddr_entry)
REX_EXPORT(__imp__NetDll_XNetUnregisterKey, rex::kernel::xam::NetDll_XNetUnregisterKey_entry)
REX_EXPORT_STUB(__imp__NetDll_XmlDownloadContinue);
REX_EXPORT_STUB(__imp__NetDll_XmlDownloadGetParseTime);
REX_EXPORT_STUB(__imp__NetDll_XmlDownloadGetReceivedDataSize);
REX_EXPORT_STUB(__imp__NetDll_XmlDownloadStart);
REX_EXPORT_STUB(__imp__NetDll_XmlDownloadStop);
REX_EXPORT_STUB(__imp__NetDll_XnpCapture);
REX_EXPORT_STUB(__imp__NetDll_XnpConfig);
REX_EXPORT_STUB(__imp__NetDll_XnpConfigUPnP);
REX_EXPORT_STUB(__imp__NetDll_XnpConfigUPnPPortAndExternalAddr);
REX_EXPORT_STUB(__imp__NetDll_XnpEthernetInterceptRecv);
REX_EXPORT_STUB(__imp__NetDll_XnpEthernetInterceptSetCallbacks);
REX_EXPORT_STUB(__imp__NetDll_XnpEthernetInterceptSetExtendedReceiveCallback);
REX_EXPORT_STUB(__imp__NetDll_XnpEthernetInterceptXmit);
REX_EXPORT_STUB(__imp__NetDll_XnpEthernetInterceptXmitAsIp);
REX_EXPORT_STUB(__imp__NetDll_XnpGetActiveSocketList);
REX_EXPORT_STUB(__imp__NetDll_XnpGetConfigStatus);
REX_EXPORT_STUB(__imp__NetDll_XnpGetKeyList);
REX_EXPORT_STUB(__imp__NetDll_XnpGetQosLookupList);
REX_EXPORT_STUB(__imp__NetDll_XnpGetSecAssocList);
REX_EXPORT_STUB(__imp__NetDll_XnpGetVlanXboxName);
REX_EXPORT_STUB(__imp__NetDll_XnpLoadConfigParams);
REX_EXPORT_STUB(__imp__NetDll_XnpLoadMachineAccount);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonClearChallenge);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonClearQEvent);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonGetChallenge);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonGetQFlags);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonGetQVals);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonGetStatus);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonSetChallengeResponse);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonSetPState);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonSetQEvent);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonSetQFlags);
REX_EXPORT_STUB(__imp__NetDll_XnpLogonSetQVals);
REX_EXPORT_STUB(__imp__NetDll_XnpNoteSystemTime);
REX_EXPORT_STUB(__imp__NetDll_XnpPersistTitleState);
REX_EXPORT_STUB(__imp__NetDll_XnpQosHistoryGetAggregateMeasurement);
REX_EXPORT_STUB(__imp__NetDll_XnpQosHistoryGetEntries);
REX_EXPORT_STUB(__imp__NetDll_XnpQosHistoryLoad);
REX_EXPORT_STUB(__imp__NetDll_XnpQosHistorySaveMeasurements);
REX_EXPORT_STUB(__imp__NetDll_XnpRegisterKeyForCallerType);
REX_EXPORT_STUB(__imp__NetDll_XnpReplaceKeyForCallerType);
REX_EXPORT_STUB(__imp__NetDll_XnpSaveConfigParams);
REX_EXPORT_STUB(__imp__NetDll_XnpSaveMachineAccount);
REX_EXPORT_STUB(__imp__NetDll_XnpSetVlanXboxName);
REX_EXPORT_STUB(__imp__NetDll_XnpToolIpProxyInject);
REX_EXPORT_STUB(__imp__NetDll_XnpToolSetCallbacks);
REX_EXPORT_STUB(__imp__NetDll_XnpUnregisterKeyForCallerType);
REX_EXPORT_STUB(__imp__NetDll_XnpUpdateConfigParams);
REX_EXPORT(__imp__NetDll_getpeername, rex::kernel::xam::NetDll_getpeername_entry)
REX_EXPORT(__imp__NetDll_getsockname, rex::kernel::xam::NetDll_getsockname_entry)
REX_EXPORT_STUB(__imp__NetDll_getsockopt);
