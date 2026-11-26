#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#else
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET socket_handle_t;
typedef int socket_len_t;
#define INVALID_SOCKET_HANDLE INVALID_SOCKET
#define close_socket closesocket
#endif

#ifndef _WIN32
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int socket_handle_t;
typedef socklen_t socket_len_t;
#define INVALID_SOCKET_HANDLE (-1)
#define close_socket close
#endif

#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
typedef HANDLE dmx_input_thread_t;
#else
#include <pthread.h>
typedef pthread_t dmx_input_thread_t;
#endif

#if defined(_WIN32) || defined(__APPLE__)
#include <libusb.h>
#else
#include <libusb-1.0/libusb.h>
#endif

#define ARTNET_PORT 6454
#define ARTNET_PACKET_MAX 1500
#define DMX_SIZE 512
#define USB_VENDOR 0x6244
#define USB_PRODUCT 0x0431
#define USB_ENDPOINT_OUT 0x02
#define USB_ENDPOINT_IN 0x82
#define USB_TIMEOUT_MS 1000
#define USB_INPUT_TIMEOUT_MS 250
#define FRAME_INTERVAL_NS 33333333L

static const uint8_t artnet_id[8] = {'A', 'r', 't', '-', 'N', 'e', 't', 0};
static volatile sig_atomic_t stopping = 0;
static volatile sig_atomic_t dmx_input_seen = 0;

typedef struct {
  uint8_t net;
  uint8_t subuni;
  uint8_t input_subuni;
  const char *bind_address;
  const char *artnet_target;
  bool dry_run;
  bool dmx_in;
  uint8_t input_endpoint;
  uint16_t vendor;
  uint16_t product;
} options_t;

static void on_signal(int signal_number) {
  (void)signal_number;
  stopping = 1;
}

static uint64_t monotonic_ns(void) {
#ifdef _WIN32
  LARGE_INTEGER frequency;
  LARGE_INTEGER counter;
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&counter);
  uint64_t ticks = (uint64_t)counter.QuadPart;
  uint64_t hz = (uint64_t)frequency.QuadPart;
  return (ticks / hz) * 1000000000ULL +
         ((ticks % hz) * 1000000000ULL) / hz;
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    perror("clock_gettime");
    exit(EXIT_FAILURE);
  }
  return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}

static void usage(const char *program) {
  fprintf(stderr,
      "Usage: %s [options]\n"
      "  --net N          Art-Net Net (0..127, default 0)\n"
      "  --subuni N       Art-Net Sub-Net/Universe byte (0..255, default 0)\n"
      "  --input-subuni N Art-Net Sub-Net/Universe for USB DMX IN (default 0)\n"
      "  --bind IPv4      Listen address (default 0.0.0.0)\n"
      "  --dmx-in         Forward USB DMX input as Art-Net\n"
      "  --target IPv4    Art-Net DMX-IN target (default 255.255.255.255)\n"
      "  --input-endpoint EP  USB IN endpoint, default 0x82\n"
      "  --usb-id VID:PID USB ID (default 6244:0431)\n"
      "  --dry-run        Receive ArtDMX without opening USB\n"
      "  --help           Show this help\n",
      program);
}

static bool parse_byte(const char *text, unsigned max, uint8_t *out) {
  char *end = NULL;
  errno = 0;
  unsigned long value = strtoul(text, &end, 0);
  if (errno || end == text || *end != '\0' || value > max) {
    return false;
  }
  *out = (uint8_t)value;
  return true;
}

static bool parse_usb_id(const char *text, uint16_t *vid, uint16_t *pid) {
  char *end = NULL;
  errno = 0;
  unsigned long v = strtoul(text, &end, 16);
  if (errno || end == text || *end != ':' || v > 0xffff) {
    return false;
  }
  const char *pid_text = end + 1;
  errno = 0;
  unsigned long p = strtoul(pid_text, &end, 16);
  if (errno || end == pid_text || *end != '\0' || p > 0xffff) {
    return false;
  }
  *vid = (uint16_t)v;
  *pid = (uint16_t)p;
  return true;
}

static const char *read_option_value(int argc, char **argv, int *index,
                                     const char *name) {
  size_t name_length = strlen(name);
  if (strncmp(argv[*index], name, name_length) == 0 &&
      argv[*index][name_length] == '=') {
    return argv[*index] + name_length + 1;
  }
  if (strcmp(argv[*index], name) == 0 && *index + 1 < argc) {
    (*index)++;
    return argv[*index];
  }
  return NULL;
}

static bool parse_options(int argc, char **argv, options_t *opts) {
  *opts = (options_t){
      .net = 0,
      .subuni = 0,
      .input_subuni = 0,
      .bind_address = "0.0.0.0",
      .artnet_target = "255.255.255.255",
      .dry_run = false,
      .dmx_in = false,
      .input_endpoint = USB_ENDPOINT_IN,
      .vendor = USB_VENDOR,
      .product = USB_PRODUCT};

  for (int i = 1; i < argc; i++) {
    const char *value;
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      usage(argv[0]);
      exit(EXIT_SUCCESS);
    } else if (strcmp(argv[i], "--dry-run") == 0) {
      opts->dry_run = true;
    } else if (strcmp(argv[i], "--dmx-in") == 0) {
      opts->dmx_in = true;
    } else if ((value = read_option_value(argc, argv, &i, "--net")) != NULL) {
      if (!parse_byte(value, 127, &opts->net)) {
        fprintf(stderr, "Invalid Art-Net Net: %s\n", value);
        return false;
      }
    } else if ((value = read_option_value(argc, argv, &i, "--subuni")) != NULL) {
      if (!parse_byte(value, 255, &opts->subuni)) {
        fprintf(stderr, "Invalid Art-Net Sub-Net/Universe: %s\n", value);
        return false;
      }
    } else if ((value = read_option_value(argc, argv, &i,
                                          "--input-subuni")) != NULL) {
      if (!parse_byte(value, 255, &opts->input_subuni)) {
        fprintf(stderr, "Invalid Art-Net input Sub-Net/Universe: %s\n", value);
        return false;
      }
    } else if ((value = read_option_value(argc, argv, &i, "--bind")) != NULL) {
      opts->bind_address = value;
    } else if ((value = read_option_value(argc, argv, &i, "--target")) != NULL) {
      opts->artnet_target = value;
    } else if ((value = read_option_value(argc, argv, &i,
                                          "--input-endpoint")) != NULL) {
      if (!parse_byte(value, 255, &opts->input_endpoint) ||
          (opts->input_endpoint & LIBUSB_ENDPOINT_IN) == 0 ||
          (opts->input_endpoint & 0x0f) == 0) {
        fprintf(stderr, "Invalid USB IN endpoint: %s\n", value);
        return false;
      }
    } else if ((value = read_option_value(argc, argv, &i, "--usb-id")) != NULL) {
      if (!parse_usb_id(value, &opts->vendor, &opts->product)) {
        fprintf(stderr, "Invalid USB ID (expected VID:PID): %s\n", value);
        return false;
      }
    } else {
      fprintf(stderr, "Unknown option or missing option value: %s\n", argv[i]);
      return false;
    }
  }
  return true;
}

static bool network_startup(void) {
#ifdef _WIN32
  WSADATA data;
  int rc = WSAStartup(MAKEWORD(2, 2), &data);
  if (rc != 0) {
    fprintf(stderr, "Winsock startup failed: %d\n", rc);
    return false;
  }
#endif
  return true;
}

static void network_shutdown(void) {
#ifdef _WIN32
  WSACleanup();
#endif
}

static void report_socket_error(const char *operation) {
#ifdef _WIN32
  fprintf(stderr, "%s failed (Winsock error %d)\n",
          operation, WSAGetLastError());
#else
  perror(operation);
#endif
}

static socket_handle_t open_artnet_socket(const char *address) {
  socket_handle_t fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd == INVALID_SOCKET_HANDLE) {
    report_socket_error("socket");
    return INVALID_SOCKET_HANDLE;
  }

  int enabled = 1;
  (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                   (const char *)&enabled, sizeof(enabled));
  (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST,
                   (const char *)&enabled, sizeof(enabled));

  struct sockaddr_in local = {
      .sin_family = AF_INET,
      .sin_port = htons(ARTNET_PORT)};
  if (inet_pton(AF_INET, address, &local.sin_addr) != 1) {
    fprintf(stderr, "Invalid IPv4 bind address: %s\n", address);
    close_socket(fd);
    return INVALID_SOCKET_HANDLE;
  }
  if (bind(fd, (struct sockaddr *)&local, (socket_len_t)sizeof(local)) < 0) {
    report_socket_error(
        "bind UDP/6454 (is another Art-Net service already using it?)");
    close_socket(fd);
    return INVALID_SOCKET_HANDLE;
  }
  return fd;
}

static int control(libusb_device_handle *handle, uint8_t request_type,
                   uint8_t request, uint16_t value, uint16_t index,
                   unsigned char *data, uint16_t length) {
  int rc = libusb_control_transfer(handle, request_type, request, value, index,
                                   data, length, USB_TIMEOUT_MS);
  if (rc == LIBUSB_ERROR_PIPE) {
    /* Some SIUDI firmware stalls optional/status requests in live mode. */
    return 0;
  }
  if (rc < 0) {
    fprintf(stderr,
            "SIUDI USB control request type=0x%02x request=%u "
            "value=0x%04x index=0x%04x failed: %s\n",
            request_type, request, value, index, libusb_strerror(rc));
    return -1;
  }
  return rc;
}

/*
 * SIUDI8-family live-output initialization sequence. This sequence is based
 * on the public artnet-siudi implementation and still needs confirmation on
 * each firmware.
 */
static bool initialize_siudi(libusb_device_handle *handle) {
  unsigned char buf[128] = {0};
  static const unsigned char init_block[128] = {
      0xd4,0xf5,0x15,0x82,0x12,0x37,0x99,0x4f,0x10,0xbf,0x34,0xdd,0x9b,0x00,0x0a,0x74,
      0x2a,0xe5,0xbe,0x7c,0xe1,0xac,0x72,0xe4,0x8a,0xe7,0xd0,0x75,0x9b,0x79,0xec,0xb0,
      0x61,0xb5,0x07,0xdf,0x27,0x11,0x90,0xef,0xdc,0x9b,0x0c,0x36,0x8f,0xb8,0x0b,0xc0,
      0x82,0x34,0x66,0x6c,0xc5,0x9b,0x88,0xd7,0x78,0x23,0x2a,0x74,0x9f,0x3b,0xbe,0xb7,
      0x4b,0x44,0x7c,0x9d,0xe1,0x70,0xf8,0xec,0x4a,0x13,0x74,0x1d,0xfe,0x03,0xce,0x91,
      0xb3,0x74,0xff,0xf2,0x0f,0x34,0x2e,0xb2,0x40,0xb1,0x67,0x26,0xa8,0x52,0x79,0x3b,
      0xf4,0x79,0x37,0xb8,0xbf,0xf7,0x79,0x48,0x61,0xaf,0xa9,0xf5,0x52,0x2a,0xbb,0x39,
      0x98,0xd8,0xd8,0x78,0x49,0xde,0x80,0x63,0x75,0x44,0xd0,0xd3,0xbd,0x5d,0x61,0x86};

  if (control(handle, 0x40, 48, 0xffff, 0, buf, 0) < 0 ||
      control(handle, 0x40, 17, 0x0001, 0, buf, 0) < 0 ||
      control(handle, 0xc0, 33, 0, 1, buf, 1) < 0 ||
      control(handle, 0x40, 33, 0, 1, buf, 1) < 0) {
    return false;
  }

  if (control(handle, 0xc0, 33, 0, 1, buf, 1) < 0 ||
      control(handle, 0xc0, 33, 0, 0, buf, 64) < 0 ||
      control(handle, 0xc0, 33, 1, 0, buf, 64) < 0 ||
      control(handle, 0x40, 33, 0, 0, (unsigned char *)init_block, 128) < 0 ||
      control(handle, 0xc0, 33, 0, 1, buf, 1) < 0 ||
      control(handle, 0x40, 6, 2, 0, buf, 0) < 0 ||
      control(handle, 0xc0, 2, 0, 0, buf, 64) < 0) {
    return false;
  }
  return true;
}

static libusb_device_handle *open_siudi(libusb_context *ctx,
                                         const options_t *opts) {
  libusb_device **devices = NULL;
  int count = (int)libusb_get_device_list(ctx, &devices);
  if (count < 0) {
    fprintf(stderr, "Could not enumerate USB devices: %s\n",
            libusb_strerror(count));
    return NULL;
  }

  bool found = false;
  libusb_device_handle *handle = NULL;
  for (int i = 0; i < count; i++) {
    struct libusb_device_descriptor descriptor;
    if (libusb_get_device_descriptor(devices[i], &descriptor) != 0 ||
        descriptor.idVendor != opts->vendor ||
        descriptor.idProduct != opts->product) {
      continue;
    }
    found = true;
    int open_rc = libusb_open(devices[i], &handle);
    if (open_rc != 0) {
      fprintf(stderr, "Found USB device %04x:%04x, but opening it failed: %s\n",
              opts->vendor, opts->product, libusb_strerror(open_rc));
      handle = NULL;
    }
    break;
  }
  libusb_free_device_list(devices, 1);
  if (!found) {
    fprintf(stderr, "USB device %04x:%04x was not found. Check that it is "
                    "connected and not in firmware-update mode.\n",
            opts->vendor, opts->product);
    return NULL;
  }
  if (!handle) {
#ifndef _WIN32
    fprintf(stderr, "On Linux, install the supplied udev rule, reload udev, "
                    "then unplug and reconnect the interface.\n");
#else
    fprintf(stderr, "On Windows, check that a libusb-compatible WinUSB driver "
                    "is installed for this device.\n");
#endif
    return NULL;
  }

  int active = libusb_kernel_driver_active(handle, 0);
  if (active == 1) {
    int rc = libusb_detach_kernel_driver(handle, 0);
    if (rc != 0) {
      fprintf(stderr, "Could not detach kernel driver: %s\n",
              libusb_strerror(rc));
      libusb_close(handle);
      return NULL;
    }
  }
  int rc = libusb_claim_interface(handle, 0);
  if (rc != 0) {
    fprintf(stderr, "Could not claim SIUDI USB interface: %s\n",
            libusb_strerror(rc));
    libusb_close(handle);
    return NULL;
  }
  if (!initialize_siudi(handle)) {
    fprintf(stderr, "SIUDI initialization failed; this firmware may use a "
                    "different protocol.\n");
    libusb_release_interface(handle, 0);
    libusb_close(handle);
    return NULL;
  }
  return handle;
}

static bool send_usb_dmx(libusb_device_handle *handle,
                         const uint8_t dmx[DMX_SIZE]) {
  unsigned char status_byte = 0;
  (void)control(handle, 0xc0, 33, 0, 1, &status_byte, 1);
  int transferred = 0;
  int rc = libusb_bulk_transfer(handle, USB_ENDPOINT_OUT,
                                (unsigned char *)dmx, DMX_SIZE, &transferred,
                                USB_TIMEOUT_MS);
  if (rc != 0 || transferred != DMX_SIZE) {
    fprintf(stderr, "SIUDI DMX transfer failed (%d/%d bytes): %s\n",
            transferred, DMX_SIZE,
            rc == 0 ? "short transfer" : libusb_strerror(rc));
    return false;
  }
  return true;
}

typedef struct {
  libusb_device_handle *usb_handle;
  socket_handle_t artnet_socket;
  struct sockaddr_in destination;
  uint8_t net;
  uint8_t subuni;
  uint8_t endpoint;
} dmx_input_context_t;

static bool send_input_artdmx(dmx_input_context_t *context,
                              const uint8_t dmx[DMX_SIZE],
                              uint8_t *sequence) {
  uint8_t packet[18 + DMX_SIZE] = {0};
  memcpy(packet, artnet_id, sizeof(artnet_id));
  packet[8] = 0x00;
  packet[9] = 0x50;             /* ArtDmx, little-endian opcode */
  packet[10] = 0;
  packet[11] = 14;              /* Art-Net protocol version */
  *sequence = (uint8_t)(*sequence + 1);
  if (*sequence == 0) *sequence = 1;
  packet[12] = *sequence;
  packet[13] = 0;               /* Physical input port */
  packet[14] = context->subuni;
  packet[15] = context->net & 0x7f;
  packet[16] = 2;               /* 512 slots, big-endian */
  packet[17] = 0;
  memcpy(packet + 18, dmx, DMX_SIZE);

  int sent = sendto(context->artnet_socket, (const char *)packet,
                    (int)sizeof(packet), 0,
                    (const struct sockaddr *)&context->destination,
                    (socket_len_t)sizeof(context->destination));
  if (sent != (int)sizeof(packet)) {
    report_socket_error("send USB DMX input as ArtDMX");
    return false;
  }
  return true;
}

#ifdef _WIN32
static DWORD WINAPI dmx_input_worker(LPVOID user_data) {
#else
static void *dmx_input_worker(void *user_data) {
#endif
  dmx_input_context_t *context = (dmx_input_context_t *)user_data;
  uint8_t frame[DMX_SIZE];
  size_t frame_used = 0;
  uint8_t sequence = 0;
  bool announced = false;
  unsigned timeout_count = 0;

  while (!stopping) {
    int transferred = 0;
    int rc = libusb_bulk_transfer(
        context->usb_handle, context->endpoint,
        frame + frame_used, (int)(DMX_SIZE - frame_used), &transferred,
        USB_INPUT_TIMEOUT_MS);

    if (transferred > 0) {
      frame_used += (size_t)transferred;
      if (frame_used == DMX_SIZE) {
        dmx_input_seen = 1;
        if (!announced) {
          fprintf(stderr,
                  "Receiving USB DMX input on endpoint 0x%02x; forwarding "
                  "ArtDMX Net=%u SubUni=%u to %s\n",
                  context->endpoint, context->net, context->subuni,
                  inet_ntoa(context->destination.sin_addr));
          announced = true;
        }
        if (!send_input_artdmx(context, frame, &sequence)) {
#ifdef _WIN32
          return 1;
#else
          return NULL;
#endif
        }
        frame_used = 0;
      }
    }

    if (rc == LIBUSB_ERROR_TIMEOUT) {
      timeout_count++;
      if (!announced && timeout_count % 8 == 0) {
        fprintf(stderr,
                "Still waiting for a full USB DMX-IN frame on endpoint "
                "0x%02x (%zu bytes accumulated)\n",
                context->endpoint, frame_used);
      }
      continue;
    }
    if (rc == LIBUSB_ERROR_OVERFLOW) {
      fprintf(stderr,
              "USB DMX input overflow on endpoint 0x%02x; discarding "
              "incomplete frame\n",
              context->endpoint);
      frame_used = 0;
      continue;
    }
    if (rc < 0) {
      fprintf(stderr, "USB DMX input read on endpoint 0x%02x failed: %s\n",
              context->endpoint, libusb_strerror(rc));
#ifdef _WIN32
      return 1;
#else
      return NULL;
#endif
    }
  }

#ifdef _WIN32
  return 0;
#else
  return NULL;
#endif
}

static bool send_artpoll_reply(socket_handle_t socket_fd,
                               const struct sockaddr_in *peer,
                               const options_t *opts) {
  uint8_t reply[239] = {0};
  memcpy(reply, artnet_id, sizeof(artnet_id));
  reply[8] = 0x00; reply[9] = 0x21; /* ArtPollReply, little-endian opcode */

  /* Determine the local interface address used to reach this controller. */
  socket_handle_t route_fd = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in route = *peer;
  route.sin_port = htons(ARTNET_PORT);
  if (route_fd != INVALID_SOCKET_HANDLE &&
      connect(route_fd, (struct sockaddr *)&route,
              (socket_len_t)sizeof(route)) == 0) {
    struct sockaddr_in local;
    socket_len_t local_len = (socket_len_t)sizeof(local);
    if (getsockname(route_fd, (struct sockaddr *)&local, &local_len) == 0) {
      memcpy(reply + 10, &local.sin_addr.s_addr, 4);
    }
  }
  if (route_fd != INVALID_SOCKET_HANDLE) close_socket(route_fd);
  if (reply[10] == 0 && reply[11] == 0 && reply[12] == 0 && reply[13] == 0) {
    reply[10] = 127; reply[13] = 1;
  }

  reply[14] = 0x36; reply[15] = 0x19; /* UDP port 6454 */
  reply[16] = 0; reply[17] = 1;      /* Firmware revision 1.0 */
  reply[18] = opts->net & 0x7f;
  reply[19] = (opts->subuni >> 4) & 0x0f;
  reply[20] = 0; reply[21] = 0;      /* OEM */
  reply[22] = 0;                     /* UBEA */
  reply[23] = 0;                     /* Status 1 */
  reply[24] = 0; reply[25] = 0;      /* ESTA manufacturer code */
  snprintf((char *)reply + 26, 18, "SIUDI8C Art-Net");
  snprintf((char *)reply + 44, 64, "Nicolaudie SIUDI8C USB-ArtNet bridge");
  snprintf((char *)reply + 108, 64, "#0001 [OK] USB DMX / Art-Net");
  reply[172] = 0; reply[173] = 1;    /* One physical DMX port pair */
  reply[174] = opts->dmx_in ? 0xc0 : 0x80;
                                    /* DMX output; input when enabled */
  reply[178] = (opts->dmx_in && dmx_input_seen) ? 0x80 : 0;
                                    /* DMX input data is present */
  reply[182] = 0x80;                 /* Output data is transmitting */
  if (opts->dmx_in) {
    reply[186] = opts->input_subuni & 0x0f; /* Input Port-Address */
  }
  reply[190] = opts->subuni & 0x0f;
  reply[200] = 0;                    /* DMX node style */
  reply[212] = 0x04;                 /* DHCP capable */

  struct sockaddr_in destination = *peer;
  destination.sin_port = htons(ARTNET_PORT);
  int sent = sendto(socket_fd, (const char *)reply, (int)sizeof(reply), 0,
                    (const struct sockaddr *)&destination,
                    (socket_len_t)sizeof(destination));
  if (sent != (int)sizeof(reply)) {
    report_socket_error("send ArtPollReply");
    return false;
  }
  return true;
}

static bool handle_artdmx(const uint8_t *packet, size_t packet_len,
                          const options_t *opts, uint8_t dmx[DMX_SIZE]) {
  if (packet_len < 18 || memcmp(packet, artnet_id, sizeof(artnet_id)) != 0 ||
      packet[8] != 0x00 || packet[9] != 0x50) {
    return false;
  }
  const uint16_t protocol_version = (uint16_t)packet[10] << 8 | packet[11];
  if (protocol_version < 14) return false;

  uint8_t subuni = packet[14];
  uint8_t net = packet[15] & 0x7f;
  if (net != opts->net || subuni != opts->subuni) return false;

  size_t length = (size_t)packet[16] << 8 | packet[17];
  if (length < 2 || length > DMX_SIZE || (length & 1) != 0 ||
      length > packet_len - 18) {
    fprintf(stderr, "Ignoring malformed ArtDMX packet (declared length %zu)\n",
            length);
    return false;
  }
  memset(dmx, 0, DMX_SIZE);
  memcpy(dmx, packet + 18, length);
  return true;
}

int main(int argc, char **argv) {
  options_t opts;
  if (!parse_options(argc, argv, &opts)) {
    usage(argv[0]);
    return EXIT_FAILURE;
  }

  struct in_addr bind_addr;
  if (inet_pton(AF_INET, opts.bind_address, &bind_addr) != 1) {
    fprintf(stderr, "Invalid IPv4 bind address: %s\n", opts.bind_address);
    return EXIT_FAILURE;
  }

  struct sockaddr_in artnet_target = {
      .sin_family = AF_INET,
      .sin_port = htons(ARTNET_PORT)};
  if (inet_pton(AF_INET, opts.artnet_target, &artnet_target.sin_addr) != 1) {
    fprintf(stderr, "Invalid Art-Net target IPv4 address: %s\n",
            opts.artnet_target);
    return EXIT_FAILURE;
  }
  if (opts.dmx_in && (opts.input_subuni >> 4) != (opts.subuni >> 4)) {
    fprintf(stderr,
            "Art-Net input and USB-output SubUni must share the same "
            "Sub-Net (the same upper nibble of --subuni).\n");
    return EXIT_FAILURE;
  }

  if (!network_startup()) return EXIT_FAILURE;
  socket_handle_t socket_fd = open_artnet_socket(opts.bind_address);
  if (socket_fd == INVALID_SOCKET_HANDLE) {
    network_shutdown();
    return EXIT_FAILURE;
  }

  libusb_context *usb_ctx = NULL;
  libusb_device_handle *usb_handle = NULL;
  bool input_thread_started = false;
  dmx_input_thread_t input_thread;
  dmx_input_context_t input_context;
  if (!opts.dry_run) {
    int rc = libusb_init(&usb_ctx);
    if (rc != 0) {
      fprintf(stderr, "libusb initialization failed: %s\n", libusb_strerror(rc));
      close_socket(socket_fd);
      network_shutdown();
      return EXIT_FAILURE;
    }
    usb_handle = open_siudi(usb_ctx, &opts);
    if (!usb_handle) {
      libusb_exit(usb_ctx);
      close_socket(socket_fd);
      network_shutdown();
      return EXIT_FAILURE;
    }
    fprintf(stderr, "Opened SIUDI USB device %04x:%04x\n",
            opts.vendor, opts.product);
  } else {
    fprintf(stderr, "Dry-run mode: USB input/output disabled.\n");
  }

  fprintf(stderr,
      "Art-Net node listening on %s:6454, universe Net=%u SubUni=%u; "
      "send ArtDMX to this host (Ctrl-C to stop).\n",
      opts.bind_address, opts.net, opts.subuni);

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);

  if (opts.dmx_in && usb_handle) {
    input_context = (dmx_input_context_t){
        .usb_handle = usb_handle,
        .artnet_socket = socket_fd,
        .destination = artnet_target,
        .net = opts.net,
        .subuni = opts.input_subuni,
        .endpoint = opts.input_endpoint};
#ifdef _WIN32
    fprintf(stderr, "Starting USB DMX-IN reader on endpoint 0x%02x; "
                    "ArtDMX target %s\n",
            opts.input_endpoint, opts.artnet_target);
    input_thread = CreateThread(NULL, 0, dmx_input_worker, &input_context,
                                0, NULL);
    if (input_thread == NULL) {
      fprintf(stderr, "Could not start USB DMX input worker "
                      "(Windows error %u).\n",
              (unsigned)GetLastError());
      stopping = 1;
    } else {
      input_thread_started = true;
    }
#else
    fprintf(stderr, "Starting USB DMX-IN reader on endpoint 0x%02x; "
                    "ArtDMX target %s\n",
            opts.input_endpoint, opts.artnet_target);
    int thread_rc = pthread_create(&input_thread, NULL, dmx_input_worker,
                                   &input_context);
    if (thread_rc != 0) {
      fprintf(stderr, "Could not start USB DMX input worker: %s\n",
              strerror(thread_rc));
      stopping = 1;
    } else {
      input_thread_started = true;
    }
#endif
  } else if (opts.dmx_in) {
    fprintf(stderr,
            "DMX input requested, but no USB device is open "
            "(--dry-run disables USB input).\n");
  }

  uint8_t dmx[DMX_SIZE] = {0};
  bool have_dmx = false;
  bool announced_dmx = false;
  uint64_t next_send = 0;
  uint8_t packet[ARTNET_PACKET_MAX];

  while (!stopping) {
    int timeout_ms = 100;
    if (have_dmx && usb_handle) {
      uint64_t now = monotonic_ns();
      if (now >= next_send) timeout_ms = 0;
      else timeout_ms = (int)((next_send - now + 999999ULL) / 1000000ULL);
    }
    fd_set read_fds;
    FD_ZERO(&read_fds);
    FD_SET(socket_fd, &read_fds);
    struct timeval timeout = {
        .tv_sec = timeout_ms / 1000,
        .tv_usec = (timeout_ms % 1000) * 1000};
#ifdef _WIN32
    int ready = select(0, &read_fds, NULL, NULL, &timeout);
#else
    int ready = select(socket_fd + 1, &read_fds, NULL, NULL, &timeout);
#endif
    if (ready < 0) {
#ifdef _WIN32
      if (WSAGetLastError() == WSAEINTR) continue;
#else
      if (errno == EINTR) continue;
#endif
      report_socket_error("select");
      break;
    }

    if (ready > 0 && FD_ISSET(socket_fd, &read_fds)) {
      struct sockaddr_in peer;
      socket_len_t peer_len = (socket_len_t)sizeof(peer);
      int received = recvfrom(socket_fd, (char *)packet, sizeof(packet), 0,
                              (struct sockaddr *)&peer, &peer_len);
      if (received < 10) continue;
      if (memcmp(packet, artnet_id, sizeof(artnet_id)) != 0) continue;

      if (packet[8] == 0x00 && packet[9] == 0x20) {
        if (received >= 14) {
          (void)send_artpoll_reply(socket_fd, &peer, &opts);
          fprintf(stderr, "Replied to ArtPoll from %s\n",
                  inet_ntoa(peer.sin_addr));
        }
      } else if (handle_artdmx(packet, (size_t)received, &opts, dmx)) {
        if (!have_dmx) next_send = 0;
        have_dmx = true;
        if (!announced_dmx) {
          fprintf(stderr, "Receiving ArtDMX for Net=%u SubUni=%u\n",
                  opts.net, opts.subuni);
          announced_dmx = true;
        }
      }
    }

    if (have_dmx && usb_handle && monotonic_ns() >= next_send) {
      if (!send_usb_dmx(usb_handle, dmx)) break;
      next_send = monotonic_ns() + FRAME_INTERVAL_NS;
    }
  }

  stopping = 1;
  if (input_thread_started) {
#ifdef _WIN32
    WaitForSingleObject(input_thread, INFINITE);
    CloseHandle(input_thread);
#else
    pthread_join(input_thread, NULL);
#endif
  }

  if (usb_handle) {
    unsigned char zero = 0;
    (void)control(usb_handle, 0x40, 6, 3, 0, &zero, 0);
    (void)libusb_release_interface(usb_handle, 0);
    libusb_close(usb_handle);
  }
  if (usb_ctx) libusb_exit(usb_ctx);
  close_socket(socket_fd);
  network_shutdown();
  fprintf(stderr, "Stopped.\n");
  return EXIT_SUCCESS;
}
