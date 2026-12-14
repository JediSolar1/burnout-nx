/**
 * @file        net/socket.h
 * @brief       Platform-agnostic socket operations
 */
#pragma once

#include <cstdint>

namespace rex::net {

using SocketHandle = int64_t;
constexpr SocketHandle kInvalidSocket = -1;

int socket_close(SocketHandle handle);
int socket_ioctl(SocketHandle handle, uint32_t cmd, uint8_t* arg);

// burnout-nx MP-B: the last socket error of this thread as a Winsock code (what the guest expects).
uint32_t last_error_wsa();
// Non-blocking mode on or off. 0 on success.
int socket_set_nonblocking(SocketHandle handle, bool on);
// Bytes waiting to be read (FIONREAD). -1 on failure.
int socket_bytes_waiting(SocketHandle handle);
// Starts the platform's socket service once (libnx on the Switch; nothing elsewhere). true when sockets work.
bool socket_service_start();

}  // namespace rex::net
