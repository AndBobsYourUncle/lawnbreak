#include "ota.hpp"

#include <cstring>
#include <thread>

#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_system.h"

namespace lbota {

std::string version() { return esp_app_get_description()->version; }

bool apply(const std::string& image, std::string& version, std::string& err) {
  const esp_partition_t* slot = esp_ota_get_next_update_partition(nullptr);
  if (!slot) { err = "no slot to update into"; return false; }
  // before writing anything: is it firmware for this module, built for this chip?
  esp_app_desc_t desc{};
  size_t off = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
  if (image.size() < off + sizeof desc) { err = "that's not a firmware image"; return false; }
  memcpy(&desc, image.data() + off, sizeof desc);
  if (desc.magic_word != ESP_APP_DESC_MAGIC_WORD || strncmp(desc.project_name, "lawnbreak", sizeof desc.project_name) != 0) {
    err = "that's not Lawnbreak module firmware";
    return false;
  }
  esp_ota_handle_t h;
  if (esp_ota_begin(slot, image.size(), &h) != ESP_OK) { err = "couldn't start writing the update"; return false; }
  for (size_t i = 0; i < image.size(); i += 4096) {
    size_t n = std::min<size_t>(4096, image.size() - i);
    if (esp_ota_write(h, image.data() + i, n) != ESP_OK) { esp_ota_abort(h); err = "couldn't write the update"; return false; }
  }
  // esp_ota_end checks the image as a whole (layout, checksum, the SHA-256 the build appends) and the chip it's for
  if (esp_ota_end(h) != ESP_OK) { err = "the update didn't check out (damaged, or for another chip)"; return false; }
  if (esp_ota_set_boot_partition(slot) != ESP_OK) { err = "couldn't switch to the update"; return false; }
  version = desc.version;
  std::thread([] {   // let the reply go out first
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    esp_restart();
  }).detach();
  return true;
}

void confirm() {
  esp_ota_img_states_t st;
  const esp_partition_t* run = esp_ota_get_running_partition();
  if (esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    printf("ota: this firmware ran cleanly for a minute: kept\n");
  }
}

}  // namespace lbota
