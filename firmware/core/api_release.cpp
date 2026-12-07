// Updates from published releases (docs/releases.md). tools/release-firmware.sh publishes each module firmware with a
// small release file beside the website's copy (website/firmware/release.json):
//
//   {"version": "0.1.0+57f91f8", "url": "https://…/lawnbreak.bin", "size": 1885392, "sha256": "<hex>",
//    "sig": "<hex r||s>", "notes": "What changed", "page": "https://…"}
//
// `sig` is a P-256 signature, with the release key, of "lawnbreak firmware\n<version>\n<size>\n<sha256>". The module
// only installs an image whose size and SHA-256 match a release file signed with that key, so a changed file, a
// hijacked download or a stand-in server can't install anything. Uploading an image by hand (POST /api/update) is the
// owner's own choice and stays unsigned.
#include <chrono>
#include <ctime>
#include <thread>

#include "api.hpp"
#include "auth.hpp"
#include "json.hpp"
#include "jsonv.hpp"

namespace rb {
namespace {
const char kReleaseHost[] = "raw.githubusercontent.com";
const char kReleasePath[] = "/AndBobsYourUncle/lawnbreak/main/website/firmware/release.json";
// The public half of the release key (the private half stays with whoever publishes releases).
const char kReleaseKey[] = "d5b23c930d743ac80e835df63ae67fd05228a65269b11b69e6cb0cc9f9ad93e4"
                           "ffc9c3f3b0e87efe1ca263d7021048c401c1733906e3dd7183c0cccf8d63713a";
const size_t kMaxImage = 3 * 1024 * 1024;   // the app slot

bool is_hex(const std::string& s, size_t n) {
  if (s.size() != n) return false;
  for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  return true;
}
}  // namespace

void Api::set_release_source(const std::string& host, const std::string& path, const std::string& pubkey_hex) {
  std::lock_guard<std::mutex> g(mu_);
  release_host_ = host;
  release_path_ = path;
  release_key_ = pubkey_hex;
}

Api::Release Api::latest_release() {
  std::lock_guard<std::mutex> g(mu_);
  return latest_;
}

bool Api::check_release(std::string& err) {
  std::string host, path;
  {
    std::lock_guard<std::mutex> g(mu_);
    host = release_host_.empty() ? kReleaseHost : release_host_;
    path = release_path_.empty() ? kReleasePath : release_path_;
  }
  std::string body;
  json::Value v;
  Release r;
  auto fail = [&](const std::string& e) {
    err = e;
    std::lock_guard<std::mutex> g(mu_);
    release_error_ = e;
    release_checked_ = clock_ ? clock_() : int64_t(time(nullptr));
    return false;
  };
  if (!fetch_) return fail("this module can't reach the internet");
  if (!fetch_(host, path, body, err)) return fail("couldn't check for updates: " + err);
  if (!json::parse(body, v) || v.type != json::Value::Object) return fail("the release file isn't JSON");
  auto s = [&](const char* k) { const json::Value* x = v.get(k); return x && x->type == json::Value::String ? x->str : std::string(); };
  r.version = s("version");
  r.sha256 = s("sha256");
  r.sig = s("sig");
  r.notes = s("notes").substr(0, 1000);
  r.page = s("page");
  std::string url = s("url");
  const json::Value* size = v.get("size");
  if (size && size->is_int() && size->num > 0) r.size = size_t(size->num);
  if (url.compare(0, 8, "https://") != 0 || url.find('/', 8) == std::string::npos) return fail("the release file has no https address");
  r.host = url.substr(8, url.find('/', 8) - 8);
  r.path = url.substr(url.find('/', 8));
  if (r.version.empty() || r.version.size() > 40 || !r.size || r.size > kMaxImage || !is_hex(r.sha256, 64) || !is_hex(r.sig, 128))
    return fail("the release file is incomplete");
  // signed by the release key? (checked again against the image before anything is installed)
  std::string key, sig;
  {
    std::lock_guard<std::mutex> g(mu_);
    key = release_key_.empty() ? kReleaseKey : release_key_;
  }
  std::string pub;
  from_hex(key, pub);
  from_hex(r.sig, sig);
  if (!p256_verify(pub, "lawnbreak firmware\n" + r.version + "\n" + std::to_string(r.size) + "\n" + r.sha256, sig))
    return fail("the release file isn't signed by Lawnbreak's release key");
  {
    std::lock_guard<std::mutex> g(mu_);
    latest_ = r;
    release_error_.clear();
    release_checked_ = clock_ ? clock_() : int64_t(time(nullptr));
  }
  err.clear();
  c_.touch();   // Home Assistant and the page see it
  return true;
}

bool Api::install_release(const std::string& who, std::string& err) {
  if (!updater_) { err = "this module is updated another way"; return false; }
  if (!download_) { err = "this module can't download updates"; return false; }
  bool idle = false;
  if (!update_busy_.compare_exchange_strong(idle, true)) { err = "already updating"; return false; }
  c_.touch();
  auto done = [&](bool ok) {
    if (!ok) {
      update_busy_ = false;
      c_.touch();
      log(who, "Tried to update the firmware: " + err);
    }
    return ok;
  };
  if (!check_release(err)) return done(false);
  Release r = latest_release();
  if (r.version == version_) { err = "already up to date"; return done(false); }
  std::string image;
  if (!download_(r.host, r.path, image, err)) { err = "couldn't download the update: " + err; return done(false); }
  if (image.size() != r.size || to_hex(sha256(image)) != r.sha256) { err = "the download doesn't match the release (damaged?)"; return done(false); }
  std::string version;
  if (!updater_(image, version, err)) return done(false);
  log(who, "Updated the firmware to " + version + " (restarting)");
  if (version_ == r.version) update_busy_ = false;   // the simulator "installs" without restarting
  c_.touch();
  return true;   // a module restarts in a moment; busy until then
}

void Api::start_release_checks() {
  std::thread([this] {
    std::this_thread::sleep_for(std::chrono::seconds(60));   // let Wi-Fi and the clock settle
    for (;;) {
      std::string err;
      check_release(err);
      std::this_thread::sleep_for(std::chrono::hours(6));
    }
  }).detach();
}

}  // namespace rb
