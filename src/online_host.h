// What the leaderboards need from the system: HTTPS, the profile and a short message.
#pragma once
#include <string>
#include <string_view>

namespace eden {

struct Response {
  int status = 0;  // 0: no answer
  std::string text;
};

/** Sends a form with POST. Takes at most about 8 seconds, checks certificates and follows no redirect. */
Response Http(const std::string& url, const std::string& key, const std::string& form);
std::string UrlEncode(std::string_view text);
/** The console profile's name as the server takes it: 2 to 15 plain characters. */
std::string ProfileName();
/** The console profile's id, for file names. */
std::string ProfileId();
void Tell(const std::string& message);

}  // namespace eden
