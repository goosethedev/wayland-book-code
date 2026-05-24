#define _POSIX_C_SOURCE 200112L
#include "xdg-shell-client-protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client-protocol.h>

static void randname(char *buf) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  long r = ts.tv_nsec;
  for (int i = 0; i < 6; ++i) {
    buf[i] = 'A' + (r & 15) + (r & 16) * 2;
    r >>= 5;
  }
}

static int create_shm_file(void) {
  int retries = 100;
  do {
    char name[] = "/wl_shm-XXXXXX";
    randname(name + sizeof(name) - 7);
    --retries;
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) {
      shm_unlink(name);
      return fd;
    }
  } while (retries > 0 && errno == EEXIST);
  return -1;
}

int allocate_shm_file(size_t size) {
  int fd = create_shm_file();
  if (fd < 0)
    return -1;
  int ret;
  do {
    ret = ftruncate(fd, size);
  } while (ret < 0 && errno == EINTR);
  if (ret < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

struct app_state {
  // Globals
  struct wl_display *display;
  struct wl_registry *registry;
  struct wl_compositor *compositor;
  struct wl_shm *shm;
  struct xdg_wm_base *xdg_base;
  struct wl_seat *seat;
  // Objects
  struct wl_surface *wl_surface;
  struct xdg_surface *xdg_surface;
  struct xdg_toplevel *xdg_toplevel;
  struct wl_keyboard *wl_keyboard;
  struct wl_pointer *wl_pointer;
  struct wl_touch *wl_touch;
  // State
  float offset;
  uint32_t last_frame;
  int width, height;
};

static void wl_buffer_release(void *data, struct wl_buffer *buffer) {
  wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener wl_buffer_listener = {
    .release = wl_buffer_release,
};

static struct wl_buffer *draw_frame(struct app_state *state) {
  // Create a shm pool
  const int width = 800, height = 600;
  const int stride = width * 4;       // 4 bytes per pixel
  const int size = height * stride;   // size of the buffer
  const int shm_pool_size = size * 2; // double-buffering

  // Get a file descriptor
  int fd = allocate_shm_file(shm_pool_size);
  if (fd == -1)
    return NULL;
  uint32_t *data =
      mmap(NULL, shm_pool_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (data == MAP_FAILED) {
    close(fd);
    return NULL;
  }

  // Create a buffer from a temporal pool
  struct wl_shm_pool *pool = wl_shm_create_pool(state->shm, fd, shm_pool_size);
  struct wl_buffer *buffer = wl_shm_pool_create_buffer(
      pool, 0, width, height, stride, WL_SHM_FORMAT_XRGB8888);
  wl_shm_pool_destroy(pool);
  close(fd);

  // Create a checkboard pattern in the buffer
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if ((x + y / 8 * 8) % 16 < 8) {
        data[y * width + x] = 0xFF666666;
      } else {
        data[y * width + x] = 0xFFEEEEEE;
      }
    }
  }

  munmap(data, size);
  wl_buffer_add_listener(buffer, &wl_buffer_listener, NULL);
  return buffer;
}

static void xdg_surface_configure(void *data, struct xdg_surface *xdg_surface,
                                  uint32_t serial) {
  struct app_state *state = data;
  xdg_surface_ack_configure(xdg_surface, serial);

  // Get a buffer from shm
  struct wl_buffer *buffer = draw_frame(state);

  // Attach the buffer into the surface and trigger redraw
  wl_surface_attach(state->wl_surface, buffer, 0, 0);
  wl_surface_commit(state->wl_surface);
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_configure,
};

static void xdg_wm_base_ping(void *data, struct xdg_wm_base *xdg_wm_base,
                             uint32_t serial) {
  xdg_wm_base_pong(xdg_wm_base, serial);
}

static const struct xdg_wm_base_listener xdg_wm_base_listener = {
    .ping = xdg_wm_base_ping,
};

static void wl_seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities) {
    struct app_state *state = data;
    // TODO
}

static void wl_seat_name(void *data, struct wl_seat *seat, const char *name) {
    fprintf(stderr, "seat name: %s\n", name);
}

static const struct wl_seat_listener wl_seat_listener = {
    .capabilities = wl_seat_capabilities,
    .name = wl_seat_name,
};

static void registry_handle_global(void *data, struct wl_registry *reg,
                                   uint32_t name, const char *interface,
                                   uint32_t version) {
  struct app_state *state = data;
  if (strcmp(interface, wl_compositor_interface.name) == 0) {
    state->compositor =
        wl_registry_bind(reg, name, &wl_compositor_interface, version);
  } else if (strcmp(interface, wl_shm_interface.name) == 0) {
    state->shm = wl_registry_bind(reg, name, &wl_shm_interface, version);
  } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
    state->xdg_base = wl_registry_bind(reg, name, &xdg_wm_base_interface, 1);
    xdg_wm_base_add_listener(state->xdg_base, &xdg_wm_base_listener, state);
  } else if (strcmp(interface, wl_seat_interface.name) == 0) {
    state->seat = wl_registry_bind(reg, name, &wl_seat_interface, version);
    wl_seat_add_listener(state->seat, &wl_seat_listener, state);
  }
}

static void registry_handle_global_remove(void *data, struct wl_registry *reg,
                                          uint32_t name) {
  // TODO
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_handle_global,
    .global_remove = registry_handle_global_remove};
int main(int argc, char *argv[]) {
  // Setup app state
  struct app_state state = {0};

  // Connect to the Wayland server UNIX socket with default settings
  state.display = wl_display_connect(NULL);

  // Request registry and print globals with handler
  state.registry = wl_display_get_registry(state.display);
  wl_registry_add_listener(state.registry, &registry_listener, &state);
  wl_display_roundtrip(state.display);

  // Create a xdg_toplevel to be displayed
  state.wl_surface = wl_compositor_create_surface(state.compositor);
  state.xdg_surface =
      xdg_wm_base_get_xdg_surface(state.xdg_base, state.wl_surface);
  xdg_surface_add_listener(state.xdg_surface, &xdg_surface_listener, &state);
  state.xdg_toplevel = xdg_surface_get_toplevel(state.xdg_surface);
  wl_surface_commit(state.wl_surface);

  while (wl_display_dispatch(state.display)) {
  }

  return 0;
}
