#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client-protocol.h>
#include <xkbcommon/xkbcommon.h>

#include "state.h"
#include "utils.h"
#include "xdg-shell-client-protocol.h"

static void wl_buffer_release(void *data, struct wl_buffer *buffer) {
    wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener wl_buffer_listener = {
    .release = wl_buffer_release,
};

static struct wl_buffer *draw_frame(struct app_state *state) {
    // Create a shm pool
    const int width = state->width, height = state->height;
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
    struct wl_shm_pool *pool =
        wl_shm_create_pool(state->shm, fd, shm_pool_size);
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

static void xdg_toplevel_configure(void *data, struct xdg_toplevel *toplevel,
                                   int32_t width, int32_t height,
                                   struct wl_array *states) {
    struct app_state *state = data;
    if (width == 0 && height == 0)
        return; // compositor is deferring us
    state->width = width;
    state->height = height;
}

static void xdg_toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    struct app_state *state = data;
    state->closed = true;
}

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_configure,
    .close = xdg_toplevel_close,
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
        state->xdg_base =
            wl_registry_bind(reg, name, &xdg_wm_base_interface, 1);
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

    // Setup XKB context for keyboard state
    state.xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    // Create a xdg_surface
    state.wl_surface = wl_compositor_create_surface(state.compositor);
    state.xdg_surface =
        xdg_wm_base_get_xdg_surface(state.xdg_base, state.wl_surface);
    xdg_surface_add_listener(state.xdg_surface, &xdg_surface_listener, &state);

    // Set the surface as a toplevel
    state.xdg_toplevel = xdg_surface_get_toplevel(state.xdg_surface);
    xdg_toplevel_add_listener(state.xdg_toplevel, &xdg_toplevel_listener, &state);
    wl_surface_commit(state.wl_surface);

    while (wl_display_dispatch(state.display)) {
    }

    return 0;
}
