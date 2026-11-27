#include "systemd_watchdog.hpp"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <string>

namespace {
void notify(const char* message) noexcept {
  const char* socketPath = std::getenv("NOTIFY_SOCKET");
  if (!socketPath || !*socketPath) return;

  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  const std::size_t pathLength = std::strlen(socketPath);
  if (pathLength >= sizeof(address.sun_path)) return;

  if (socketPath[0] == '@') {
    address.sun_path[0] = '\0';
    std::memcpy(address.sun_path + 1, socketPath + 1, pathLength - 1);
  } else {
    std::memcpy(address.sun_path, socketPath, pathLength + 1);
  }

  const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd == -1) return;
  sendto(fd, message, std::strlen(message), MSG_NOSIGNAL,
         reinterpret_cast<const sockaddr*>(&address), sizeof(address));
  close(fd);
}
}  // namespace

namespace SystemdWatchdog {
void ready() noexcept { notify("READY=1"); }
void heartbeat() noexcept { notify("WATCHDOG=1"); }
}  // namespace SystemdWatchdog

