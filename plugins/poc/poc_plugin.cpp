// burnout-nx plugin proof of concept (2026-12-02): the smallest plugin that shows the mechanism works.
//
// At init it uses the C++ library a little (strings, a vector, a hash map, a sort: code that lives in this module,
// not in the host), calls the host's services (log, heap, clock, a mutex, a task on a host thread, its folder's
// files) and writes "poc_result.txt" into its own folder with what it saw. The host's log and that file are the
// evidence of a run. Built three ways for the tests:
//   (default)          a good plugin
//   -DPOC_WRONG_ABI    its descriptor claims another ABI: the host must refuse it
//   -DPOC_FAIL_INIT    its init returns an error: the host must drop it and go on
#include <bnx_runtime.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

bnx::Mutex g_mutex;
int g_task_ran = 0;

struct Counter {  // a static constructor: must have run before Init
  int value;
  Counter() : value(41) { ++value; }
} g_counter;

void Task(void* user) {
  bnx::Lock lock(g_mutex);
  g_task_ran = *static_cast<int*>(user);
  bnx::Log(BNX_LOG_INFO, "[poc] task ran on a host thread (value %d)", g_task_ran);
}

int g_task_value = 7;

int32_t Init(const BnxHost* host) {
#if defined(POC_FAIL_INIT)
  bnx::Log(BNX_LOG_WARN, "[poc] this build's init fails on purpose");
  return 5;
#else
  g_mutex.Create();
  std::vector<std::string> words = {"plugin", "burnout", "module", "host"};
  std::sort(words.begin(), words.end());
  std::unordered_map<std::string, int> lengths;
  for (const auto& w : words) lengths[w] = int(w.size());
  std::string joined;
  for (const auto& w : words) joined += w + ":" + std::to_string(lengths[w]) + " ";

  const uint64_t t0 = host->time_ms(host);
  void* block = host->alloc(host, 1 << 16);
  const bool heap_ok = block != nullptr;
  host->free(host, block);
  const bool queued = host->task_run(host, &Task, &g_task_value) != 0;

  std::string report = "poc plugin ran\n";
  report += std::string("host = ") + host->host_name + " " + host->host_version + " (" + host->platform + ")\n";
  report += "static constructor = " + std::to_string(g_counter.value) + " (42 expected)\n";
  report += "c++ library = " + joined + "\n";
  report += std::string("host heap = ") + (heap_ok ? "ok" : "FAILED") + "\n";
  report += std::string("task queued = ") + (queued ? "yes" : "NO") + "\n";
  report += std::string("folder = ") + host->folder_display(host) + "\n";
  const bool wrote = host->file_write(host, "poc_result.txt", report.data(), report.size()) != 0;

  void* back = nullptr;
  size_t back_size = 0;
  const bool read = host->file_read(host, "poc_result.txt", &back, &back_size) != 0;
  const bool same = read && back_size == report.size() && std::equal(report.begin(), report.end(), static_cast<char*>(back));
  if (back) host->free(host, back);

  // The host must keep the plugin inside its own folder.
  void* outside = nullptr;
  size_t outside_size = 0;
  const bool escaped = host->file_write(host, "../poc_escaped.txt", "x", 1) != 0 ||
                       host->file_write(host, "/poc_escaped.txt", "x", 1) != 0 ||
                       host->file_write(host, "sub/../../poc_escaped.txt", "x", 1) != 0 ||
                       host->file_read(host, "../mods.ini", &outside, &outside_size) != 0;
  if (outside) host->free(host, outside);
  const bool nested = host->file_write(host, "poc_data/nested/note.txt", "nested", 6) != 0;
  int listed = 0;
  host->dir_list(host, "poc_data", 1, [](void* user, const char*, uint64_t, uint32_t) { ++*static_cast<int*>(user); }, &listed);

  bnx::Log(BNX_LOG_INFO, "[poc] init: static ctor %d, strings '%s', heap %s, file write %s, read back %s, "
           "outside its folder %s, nested folder %s (%d entries), %u ms",
           g_counter.value, joined.c_str(), heap_ok ? "ok" : "FAILED", wrote ? "ok" : "FAILED",
           same ? "identical" : "DIFFERENT", escaped ? "REACHED" : "refused", nested ? "ok" : "FAILED", listed,
           unsigned(host->time_ms(host) - t0));
  return (g_counter.value == 42 && heap_ok && wrote && same && !escaped && nested && listed == 2) ? 0 : 1;
#endif
}

void Shutdown() { bnx::Log(BNX_LOG_INFO, "[poc] shutdown (the task ran: %s)", g_task_ran == 7 ? "yes" : "no"); }

}  // namespace

#if defined(POC_WRONG_ABI)
// A descriptor for an ABI this host does not speak, handed out whatever the host asks for.
static const BnxPluginInfo bnx_info_ = {BNX_PLUGIN_ABI + 98u, uint32_t(sizeof(BnxPluginInfo)), "poc", "Proof of concept",
                                        "0.0.1", uint32_t(sizeof(BnxHost)), 0u, nullptr, nullptr};
extern "C" BNX_PLUGIN_EXPORT BNX_ENTRY_SECTION const BnxPluginInfo* bnx_plugin_main(uint32_t) { return &bnx_info_; }
#else
BNX_PLUGIN_DEFINE("poc", "Proof of concept", "0.0.1", Init, Shutdown)
#endif
