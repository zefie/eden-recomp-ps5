// One HTTPS POST at a time per call, over mbedTLS. Works in an installed PS5 title, which may not load
// the system's own HTTPS library. Several threads may call it.
#pragma once
#include <cstdint>
#include <string>

namespace eden {

/** Sends a form and returns the HTTP status with the whole body in `body`. 0 when no whole answer came,
 *  and `error` then says why. Certificates are checked against cacert.pem. No redirect is followed. */
int HttpsPost(const std::string& url, const std::string& headers, const std::string& form, std::string& body,
              std::string& error);

/** An IPv4 address in network byte order. */
bool ResolveHost(const std::string& host, uint32_t& address);

}  // namespace eden
