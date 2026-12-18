/* SPDX-License-Identifier: GPL-2.0-or-later
 * CI-only process isolation: never touch a real MIDI hook or JACK server. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <net/if.h>
#include <unistd.h>
#include <stdio.h>

/* CI-only carrier/name fixture. Uses the real CI address, not a physical USB
 * path. This tests live SDK rescanning and daemon continuity, not USB routing. */
struct owned_ifaddr {
  struct ifaddrs node;
  struct sockaddr_storage address;
  char name[IFNAMSIZ];
};
int getifaddrs(struct ifaddrs** result) {
  int (*original)(struct ifaddrs**) = dlsym(RTLD_NEXT, "getifaddrs");
  void (*original_free)(struct ifaddrs*) = dlsym(RTLD_NEXT, "freeifaddrs");
  const char* marker = getenv("S4_TEST_USB_MARKER");
  if (!marker) return original(result);
  struct ifaddrs* list = NULL;
  int code = original(&list); if (code) return code;
  struct ifaddrs* head = NULL; struct ifaddrs** tail = &head;
  char preferred[IFNAMSIZ] = {0};
  for (struct ifaddrs* item = list; item; item = item->ifa_next) {
    if (item->ifa_addr && item->ifa_addr->sa_family == AF_INET && !(item->ifa_flags & IFF_LOOPBACK) &&
        (item->ifa_flags & IFF_UP) && (item->ifa_flags & IFF_RUNNING)) {
      snprintf(preferred, sizeof(preferred), "%s", item->ifa_name); break;
    }
  }
  for (struct ifaddrs* item = list; item; item = item->ifa_next) {
    if (!item->ifa_addr || (item->ifa_addr->sa_family != AF_INET && item->ifa_addr->sa_family != AF_INET6)) continue;
    struct owned_ifaddr* owned = calloc(1, sizeof(*owned));
    if (!owned) { original_free(list); while (head) { struct ifaddrs* next = head->ifa_next; free(head); head = next; } *result = NULL; return -1; }
    memcpy(&owned->address, item->ifa_addr, item->ifa_addr->sa_family == AF_INET ? sizeof(struct sockaddr_in) : sizeof(struct sockaddr_in6));
    owned->node.ifa_addr = (struct sockaddr*)&owned->address;
    owned->node.ifa_flags = item->ifa_flags;
    const char* name = access(marker, F_OK) == 0 && !strcmp(item->ifa_name, preferred) ? "usb0" : item->ifa_name;
    snprintf(owned->name, sizeof(owned->name), "%s", name); owned->node.ifa_name = owned->name;
    *tail = &owned->node; tail = &owned->node.ifa_next;
  }
  original_free(list); *result = head; return 0;
}
void freeifaddrs(struct ifaddrs* list) {
  if (getenv("S4_TEST_USB_MARKER")) {
    while (list) { struct ifaddrs* next = list->ifa_next; free(list); list = next; }
    return;
  }
  void (*original)(struct ifaddrs*) = dlsym(RTLD_NEXT, "freeifaddrs"); original(list);
}

void* dlopen(const char* name, int flags) {
  void* (*original)(const char*, int) = dlsym(RTLD_NEXT, "dlopen");
  if (name && strcmp(name, "libjack.so.0") == 0) return NULL;
  return original(name, flags);
}

ssize_t sendto(int fd, const void* data, size_t count, int flags, const struct sockaddr* address, socklen_t size) {
  ssize_t (*original)(int, const void*, size_t, int, const struct sockaddr*, socklen_t) = dlsym(RTLD_NEXT, "sendto");
  static const char normal[] = "\0s4-midi-inject";
  const char* name = getenv("S4_TEST_SOCKET");
  if (address && address->sa_family == AF_UNIX &&
      size == offsetof(struct sockaddr_un, sun_path) + sizeof(normal) - 1 &&
      memcmp(((const struct sockaddr_un*)address)->sun_path, normal, sizeof(normal) - 1) == 0) {
    /* Refuse the real hook even if the test forgot its unique endpoint. */
    if (!name || strncmp(name, "s4-link-test-", 13) || strlen(name) > 100) abort();
    struct sockaddr_un target = {0}; target.sun_family = AF_UNIX;
    memcpy(target.sun_path + 1, name, strlen(name));
    return original(fd, data, count, flags, (const struct sockaddr*)&target,
                    offsetof(struct sockaddr_un, sun_path) + 1 + strlen(name));
  }
  return original(fd, data, count, flags, address, size);
}
