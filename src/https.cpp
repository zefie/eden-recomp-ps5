#include "https.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifdef __linux__
#include <netdb.h>
#include <sys/random.h>
#else
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#ifndef __linux__
extern "C" {
int sceNetPoolCreate(const char* name, int size, int flags);
int sceNetPoolDestroy(int pool);
int sceNetResolverCreate(const char* name, int pool, int flags);
int sceNetResolverStartNtoa(int resolver, const char* host, in_addr* address, int timeout_us, int retries, int flags);
int sceNetResolverDestroy(int resolver);
}
#endif

// Mozilla's root certificates, with a closing zero as mbedTLS wants for PEM
__asm__(".section .rodata\n.global eden_cacert\n.global eden_cacert_end\n.hidden eden_cacert\n.hidden eden_cacert_end\n"
        "eden_cacert:\n.incbin \"" EDEN_CACERT "\"\n.byte 0\neden_cacert_end:\n.previous\n");
extern "C" const unsigned char eden_cacert[], eden_cacert_end[];

extern "C" int mbedtls_hardware_poll(void*, unsigned char* output, size_t length, size_t* written) {
  *written = 0;
#ifdef __linux__
  if (getrandom(output, length, 0) != static_cast<ssize_t>(length)) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
#else
  for (size_t done = 0; done < length;) {  // the kernel's generator, 256 bytes a call
    int name[2] = {CTL_KERN, KERN_ARND};
    size_t got = length - done < 256 ? length - done : 256;
    if (sysctl(name, 2, output + done, &got, nullptr, 0) != 0 || got == 0) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    done += got;
  }
#endif
  *written = length;
  return 0;
}

namespace eden {

namespace {

using Time = std::chrono::steady_clock;

struct Crypto {
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context random;
  mbedtls_x509_crt roots;
  std::string error;

  Crypto() {
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&random);
    mbedtls_x509_crt_init(&roots);
    if (const int status = static_cast<int>(psa_crypto_init())) {
      error = "psa_crypto_init " + std::to_string(status);
    } else if (const int seed = mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy,
                                                      reinterpret_cast<const unsigned char*>("eden"), 4)) {
      error = "random seed " + std::to_string(seed);
    } else if (mbedtls_x509_crt_parse(&roots, eden_cacert, static_cast<size_t>(eden_cacert_end - eden_cacert)) < 0 ||
               roots.version == 0) {
      error = "no root certificates";
    }
  }
};

bool Resolve(const std::string& host, in_addr& address) {
#ifdef __linux__
  addrinfo hints = {}, *found = nullptr;
  hints.ai_family = AF_INET;
  if (getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0 || !found) return false;
  address = reinterpret_cast<sockaddr_in*>(found->ai_addr)->sin_addr;
  freeaddrinfo(found);
  return true;
#else
  static std::mutex mutex;
  std::lock_guard lock(mutex);
  const int pool = sceNetPoolCreate("eden-dns", 16 * 1024, 0);
  if (pool < 0) return false;
  bool found = false;
  const int resolver = sceNetResolverCreate("eden-dns", pool, 0);
  if (resolver >= 0) {
    found = sceNetResolverStartNtoa(resolver, host.c_str(), &address, 2'000'000, 1, 0) >= 0;
    sceNetResolverDestroy(resolver);
  }
  sceNetPoolDestroy(pool);
  return found;
#endif
}

}  // namespace

bool ResolveHost(const std::string& host, uint32_t& address) {
  in_addr found;
  if (!Resolve(host, found)) return false;
  address = found.s_addr;
  return true;
}

namespace {

class Connection {
 public:
  explicit Connection(Time::time_point deadline) : deadline_(deadline) {
    mbedtls_ssl_init(&ssl_);
    mbedtls_ssl_config_init(&config_);
  }
  ~Connection() {
    mbedtls_ssl_free(&ssl_);
    mbedtls_ssl_config_free(&config_);
    if (socket_ >= 0) close(socket_);
  }
  Connection(const Connection&) = delete;
  Connection& operator=(const Connection&) = delete;

  std::string Open(Crypto& crypto, const std::string& host, uint16_t port) {
    sockaddr_in to = {};
#ifndef __linux__
    to.sin_len = sizeof(to);
#endif
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    if (!Resolve(host, to.sin_addr)) return "no address for " + host;
    socket_ = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_ < 0) return "socket: errno " + std::to_string(errno);
#ifdef SO_NOSIGPIPE
    const int on = 1;
    setsockopt(socket_, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
    NoWaiting();
    if (connect(socket_, reinterpret_cast<sockaddr*>(&to), sizeof(to)) < 0) {
      if (errno != EINPROGRESS) return "connect: errno " + std::to_string(errno);
      if (!Wait(POLLOUT)) return "connect: no answer";
      int status = 0;
      socklen_t size = sizeof(status);
      if (getsockopt(socket_, SOL_SOCKET, SO_ERROR, &status, &size) < 0 || status) {
        return "connect: error " + std::to_string(status);
      }
    }
    int status = mbedtls_ssl_config_defaults(&config_, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                             MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&config_, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&config_, &crypto.roots, nullptr);
    mbedtls_ssl_conf_rng(&config_, mbedtls_ctr_drbg_random, &crypto.random);
    if (!status) status = mbedtls_ssl_setup(&ssl_, &config_);
    if (!status) status = mbedtls_ssl_set_hostname(&ssl_, host.c_str());
    if (status) return "TLS setup " + std::to_string(status);
    mbedtls_ssl_set_bio(&ssl_, this, Send, Receive, nullptr);
    while ((status = mbedtls_ssl_handshake(&ssl_)) != 0) {
      if (Again(status)) continue;
      char text[96];
      std::snprintf(text, sizeof(text), "TLS handshake -0x%04X, certificate check 0x%X", -status,
                    static_cast<unsigned>(mbedtls_ssl_get_verify_result(&ssl_)));
      return text;
    }
    return {};
  }

  bool Write(const std::string& text) {
    for (size_t done = 0; done < text.size();) {
      const int n = mbedtls_ssl_write(&ssl_, reinterpret_cast<const unsigned char*>(text.data()) + done,
                                      text.size() - done);
      if (n > 0) done += static_cast<size_t>(n);
      else if (!Again(n)) return false;
    }
    return true;
  }

  /** Reads to the end. `clean` tells whether the server said that this was all. */
  bool ReadAll(std::string& text, bool& clean) {
    unsigned char buffer[4096];
    clean = false;
    while (text.size() < (1u << 20)) {
      const int n = mbedtls_ssl_read(&ssl_, buffer, sizeof(buffer));
      if (n > 0) {
        text.append(reinterpret_cast<char*>(buffer), static_cast<size_t>(n));
      } else if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
        clean = true;
        return true;
      } else if (n == 0 || n == MBEDTLS_ERR_SSL_CONN_EOF) {
        return true;
      } else if (!Again(n)) {
        return false;
      }
    }
    return false;
  }

 private:
  static bool Again(int status) {
    return status == MBEDTLS_ERR_SSL_WANT_READ || status == MBEDTLS_ERR_SSL_WANT_WRITE ||
           status == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET;
  }

  /** An installed PS5 title may not use fcntl on a socket. One that has to wait gives up after a while instead. */
  void NoWaiting() {
    if (fcntl(socket_, F_SETFL, O_NONBLOCK) == 0) return;
    int on = 1;
    if (ioctl(socket_, FIONBIO, &on) == 0) return;
#ifndef __linux__
    constexpr int kNoWaiting = 0x1200;  // SO_NBIO
    if (setsockopt(socket_, SOL_SOCKET, kNoWaiting, &on, sizeof(on)) == 0) return;
#endif
    const timeval limit = {8, 0};
    setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    setsockopt(socket_, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
  }

  bool Wait(short events) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - Time::now()).count();
    pollfd entry = {socket_, events, 0};
    return left > 0 && poll(&entry, 1, static_cast<int>(left)) > 0;
  }

  template <typename F>
  int Transfer(short events, F call) {
    for (;;) {
      const ssize_t n = call();
      if (n >= 0) return static_cast<int>(n);
      if (errno == EINTR) continue;
      if ((errno != EAGAIN && errno != EWOULDBLOCK) || !Wait(events)) return -0x004C;  // a network error
    }
  }
  static int Send(void* self, const unsigned char* data, size_t size) {
    auto* c = static_cast<Connection*>(self);
#ifdef MSG_NOSIGNAL
    constexpr int kFlags = MSG_NOSIGNAL;
#else
    constexpr int kFlags = 0;
#endif
    return c->Transfer(POLLOUT, [&] { return send(c->socket_, data, size, kFlags); });
  }
  static int Receive(void* self, unsigned char* data, size_t size) {
    auto* c = static_cast<Connection*>(self);
    return c->Transfer(POLLIN, [&] { return recv(c->socket_, data, size, 0); });
  }

  int socket_ = -1;
  Time::time_point deadline_;
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config config_;
};

}  // namespace

int HttpsPost(const std::string& url, const std::string& headers, const std::string& form, std::string& body,
              std::string& error) {
  static Crypto* crypto = new Crypto;  // never destroyed: threads may use it until the process ends
  body.clear();
  if (!crypto->error.empty()) {
    error = crypto->error;
    return 0;
  }
  const size_t slash = url.find('/', 8);
  if (!url.starts_with("https://") || slash == std::string::npos) {
    error = "not an https address";
    return 0;
  }
  std::string host = url.substr(8, slash - 8);
  uint16_t port = 443;
  if (const size_t colon = host.find(':'); colon != std::string::npos) {
    port = static_cast<uint16_t>(std::atoi(host.c_str() + colon + 1));
    host.resize(colon);
  }
  Connection connection(Time::now() + std::chrono::seconds(8));
  error = connection.Open(*crypto, host, port);
  if (!error.empty()) return 0;
  // HTTP/1.0: the answer comes in one piece and ends with the connection.
  const std::string request = "POST " + url.substr(slash) + " HTTP/1.0\r\nHost: " + host +
                              "\r\nUser-Agent: Eden/1.0\r\nConnection: close\r\n" + headers +
                              "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: " +
                              std::to_string(form.size()) + "\r\n\r\n" + form;
  std::string answer;
  bool clean = false;
  if (!connection.Write(request) || !connection.ReadAll(answer, clean)) {
    error = "the connection broke";
    return 0;
  }
  const size_t end = answer.find("\r\n\r\n");
  int status = 0;
  if (end == std::string::npos || std::sscanf(answer.c_str(), "HTTP/1.%*d %d", &status) != 1) {
    error = "not an HTTP answer";
    return 0;
  }
  body = answer.substr(end + 4);
  std::string head = answer.substr(0, end + 2);
  for (char& c : head) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
  const size_t length = head.find("\r\ncontent-length:");
  const bool whole = length != std::string::npos ? std::strtoull(head.c_str() + length + 17, nullptr, 10) == body.size()
                                                 : clean;
  if (!whole || head.find("\r\ntransfer-encoding:") != std::string::npos) {
    body.clear();
    error = "the answer is not whole";
    return 0;
  }
  return status;
}

}  // namespace eden
