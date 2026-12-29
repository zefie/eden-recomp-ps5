// Linux, for development: the curl program, and the name from EDEN_NAME.
#include "online_host.h"

#include <cstdio>
#include <cstdlib>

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
  // The form only has the characters of UrlEncode, digits, letters, = and &, so it is safe to quote.
  const std::string command = "curl -s --max-time 8 -w '\\n%{http_code}' -H 'X-Eden-Key: " + key + "' -d '" + form +
                              "' '" + url + "'";
  Response response;
  std::FILE* pipe = popen(command.c_str(), "r");
  if (!pipe) return response;
  char buffer[4096];
  for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0;) response.text.append(buffer, n);
  pclose(pipe);
  const size_t end = response.text.rfind('\n');
  if (end != std::string::npos) {
    response.status = std::atoi(response.text.c_str() + end + 1);
    response.text.resize(end);
  }
  return response;
}

std::string ProfileName() { return std::getenv("EDEN_NAME") ? std::getenv("EDEN_NAME") : "Player"; }
std::string ProfileId() { return "linux"; }
void Tell(const std::string& message) { std::fprintf(stderr, "[eden] %s\n", message.c_str()); }

}  // namespace eden
