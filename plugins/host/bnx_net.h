// burnout-nx MP-B 0.1.0 (2026-12-06): the plugin network service. See bnx_net.cpp.
#pragma once

#include <cstdint>
#include <string>

#include <bnx_plugin.h>

namespace bnx::net {

// Starts the platform's socket service once. False (with the reason) when it cannot.
bool Start(std::string* error);

// `owner` is the calling plugin's BnxHost: a handle works only for the plugin that opened it.
int32_t Open(const void* owner, uint32_t kind);
int32_t Bind(const void* owner, int32_t s, uint32_t address, uint16_t port, uint32_t flags);
int32_t Listen(const void* owner, int32_t s, int32_t backlog);
int32_t Accept(const void* owner, int32_t s, uint32_t* address, uint16_t* port);
int32_t Connect(const void* owner, int32_t s, uint32_t address, uint16_t port);
int32_t Send(const void* owner, int32_t s, const void* data, uint32_t size);
int32_t Recv(const void* owner, int32_t s, void* data, uint32_t size);
int32_t SendTo(const void* owner, int32_t s, const void* data, uint32_t size, uint32_t address, uint16_t port);
int32_t RecvFrom(const void* owner, int32_t s, void* data, uint32_t size, uint32_t* address, uint16_t* port);
int32_t Poll(const void* owner, BnxNetPoll* items, uint32_t count, uint32_t timeout_ms);
int32_t Multicast(const void* owner, int32_t s, uint32_t group, uint32_t join);
int32_t Error(const void* owner, int32_t s);
void Close(const void* owner, int32_t s);
void CloseAll(const void* owner);  // a plugin's init failed or the game exits
bool Status(BnxNetStatus* out);
bool Resolve(const char* name, uint32_t* address);

}  // namespace bnx::net
