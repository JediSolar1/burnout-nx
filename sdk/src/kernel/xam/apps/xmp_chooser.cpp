/**
 * burnout-nx (2026-12-02, release 0.5.0): see xmp_chooser.h.
 */

#include <rex/kernel/xam/apps/xmp_chooser.h>

#include <rex/logging.h>

namespace rex {
namespace kernel {
namespace xam {
namespace apps {

XmpChooser& XmpChooser::Get() {
  static XmpChooser instance;
  return instance;
}

int XmpChooser::SongNumber(const std::string& title_path) {
  // ...\NN.wma: the digits before the extension.
  const size_t dot = title_path.find_last_of('.');
  const size_t slash = title_path.find_last_of("\\/");
  const size_t begin = slash == std::string::npos ? 0 : slash + 1;
  const size_t end = dot == std::string::npos || dot < begin ? title_path.size() : dot;
  if (end <= begin || end - begin > 4) return -1;
  int n = 0;
  for (size_t i = begin; i < end; ++i) {
    if (title_path[i] < '0' || title_path[i] > '9') return -1;
    n = n * 10 + (title_path[i] - '0');
  }
  return n;
}

std::shared_ptr<const XmpChooserFunctions> XmpChooser::Functions() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return functions_;
}

bool XmpChooser::Set(const std::string& owner, XmpChooserFunctions functions) {
  std::shared_ptr<const XmpChooserFunctions> f;
  std::vector<Original> originals;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (functions_) {
      REXKRNL_WARN("XMP: '{}' asked to choose the songs, but '{}' does already", owner, owner_);
      return false;
    }
    owner_ = owner;
    functions_ = std::make_shared<const XmpChooserFunctions>(std::move(functions));
    f = functions_;
    originals = originals_;
  }
  REXKRNL_INFO("XMP: the songs are chosen by '{}' from now on", owner);
  if (f->on_original)
    for (const Original& o : originals) f->on_original(o.number, o.path, o.title, o.artist, o.album);
  return true;
}

void XmpChooser::Clear(const std::string& owner) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!functions_ || owner_ != owner) return;
    functions_.reset();
    owner_.clear();
  }
  REXKRNL_INFO("XMP: '{}' no longer chooses the songs: the title's own, as it asks for them", owner);
  Changed();
}

bool XmpChooser::active() const { return Functions() != nullptr; }

void XmpChooser::Changed() {
  std::function<void()> hook;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    hook = change_hook_;
  }
  if (hook) hook();
}

void XmpChooser::SetChangeHook(std::function<void()> hook) {
  std::lock_guard<std::mutex> lock(mutex_);
  change_hook_ = std::move(hook);
}

void XmpChooser::SetControlHooks(std::function<XmpMusicStatus()> status, std::function<bool(XmpControl)> control) {
  std::lock_guard<std::mutex> lock(mutex_);
  status_hook_ = std::move(status);
  control_hook_ = std::move(control);
}

XmpMusicStatus XmpChooser::Status() const {
  std::function<XmpMusicStatus()> hook;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    hook = status_hook_;
  }
  return hook ? hook() : XmpMusicStatus{};
}

bool XmpChooser::Control(XmpControl what) {
  std::function<bool(XmpControl)> hook;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    hook = control_hook_;
  }
  return hook && hook(what);
}

void XmpChooser::AddOriginal(const std::string& title_path, const std::string& title, const std::string& artist,
                             const std::string& album) {
  const int number = SongNumber(title_path);
  if (number < 0) return;
  std::shared_ptr<const XmpChooserFunctions> f;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const Original& o : originals_)
      if (o.number == number) return;
    originals_.push_back({number, title_path, title, artist, album});
    f = functions_;
  }
  if (f && f->on_original) f->on_original(number, title_path, title, artist, album);
}

XmpChoice XmpChooser::Choose(const std::string& title_path) {
  XmpChoice choice;
  choice.requested = SongNumber(title_path);
  const auto f = Functions();
  if (!f || !f->choose) return choice;
  XmpChoice given = f->choose(title_path, choice.requested);
  given.requested = choice.requested;
  if (!given.as_asked && !given.silence && given.path.empty()) {
    REXKRNL_WARN("XMP: the chooser named no file for song {}: played as asked", choice.requested);
    return choice;
  }
  return given;
}

void XmpChooser::SongFailed(const std::string& id, const std::string& why) {
  const auto f = Functions();
  if (f && f->song_failed && !id.empty()) f->song_failed(id, why);
}

void XmpChooser::SetPlayerState(bool playing, bool paused, bool parked) {
  const auto f = Functions();
  if (f && f->player_state) f->player_state(playing, paused, parked);
}

bool XmpChooser::CurrentEligible() const {
  const auto f = Functions();
  return !f || !f->current_eligible || f->current_eligible();
}

bool XmpChooser::HasEligible() const {
  const auto f = Functions();
  return !f || !f->has_eligible || f->has_eligible();
}

void XmpChooser::NotifySongStarted(const XmpChoice& song) {
  const auto f = Functions();
  if (f && f->song_started) f->song_started(song);
}

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
