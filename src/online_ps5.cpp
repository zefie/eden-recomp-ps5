// PS5: HTTPS through https.cpp, the profile and a short message.
#include "https.h"
#include "online_host.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include <rex/logging/log_category.h>

extern "C" {
int sceKernelSendNotificationRequest(int, void*, size_t, int);
int sceUserServiceGetInitialUser(int32_t*);
int sceUserServiceGetUserName(int32_t, char*, size_t);
}

namespace eden {

std::string UrlEncode(std::string_view text) {
  std::string out;
  for (unsigned char c : text) {
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
      out += static_cast<char>(c);
    } else {
      char hex[4];
      std::snprintf(hex, sizeof(hex), "%%%02X", c);
      out += hex;
    }
  }
  return out;
}

Response Http(const std::string& url, const std::string& key, const std::string& form) {
  Response response;
  std::string error;
  response.status = HttpsPost(url, key.empty() ? "" : "X-Eden-Key: " + key + "\r\n", form, response.text, error);
  if (!error.empty()) REXLOG_WARN("online: {}", error);
  return response;
}

std::string ProfileName() {
  int32_t user = -1;
  char name[64] = {};
  if (sceUserServiceGetInitialUser(&user) >= 0) sceUserServiceGetUserName(user, name, sizeof(name) - 1);
  std::string out;
  for (const char* p = name; *p && out.size() < 15; ++p) {
    const char c = *p;
    const bool plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (plain || (!out.empty() && (c == '_' || c == '-' || c == '.' || (c == ' ' && out.back() != ' ')))) out += c;
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out.size() < 2 ? "Player" : out;
}

std::string ProfileId() {
  int32_t user = 0;
  sceUserServiceGetInitialUser(&user);
  char id[16];
  std::snprintf(id, sizeof(id), "%08x", static_cast<uint32_t>(user));
  return id;
}

void Tell(const std::string& message) {
  struct {
    char reserved[45];
    char message[3075];
  } request;
  std::memset(&request, 0, sizeof(request));
  std::snprintf(request.message, sizeof(request.message), "%s", message.c_str());
  sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

}  // namespace eden
