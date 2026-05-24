#include <stdint.h>
#include <stdio.h>
#include <wayland-server-core.h>
#include <wayland-server.h>

static void wl_output_handle_resource_destroy(struct wl_resource *resource) {
    struct my_output *client_output = wl_resource_get_user_data(resource);
    // Clean up resource...
    // remove_to_list(client_output->state->client_outputs, client_output);
}

static void wl_output_handle_bind(struct wl_client *client, void *data,
                                  uint32_t version, uint32_t id) {
    struct my_state *state = data;
    // TODO
}

int main(int argc, char *argv[]) {
    // Create a Wayland display object
    struct wl_display *display = wl_display_create();
    if (!display) {
        fprintf(stderr, "Unable to create Wayland display.\n");
        return 1;
    }

    // Setup the compositor state
    // struct my_state state = {};

    // Attach it to a UNIX socket
    const char *socket = wl_display_add_socket_auto(display);
    if (!socket) {
        fprintf(stderr, "Unable to add socketo Wayland display.\n");
        return 1;
    }

    fprintf(stderr, "Running Wayland display on socket %s\n", socket);

    // Run the display event loop
    wl_display_run(display);

    // After terminate, destroy the object
    wl_display_destroy(display);
    return 0;
}
