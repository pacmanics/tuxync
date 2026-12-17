#include <cstdio>
#include <initializer_list>
#include <libeis.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <unistd.h>

int main(int argc, char **argv) {
    auto ctx = eis_new(nullptr);
    if ((argc != 2 && argc != 3) || !ctx || eis_setup_backend_socket(ctx, argv[1]))
        return 1;
    pollfd fds[] = {{eis_get_fd(ctx), POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};
    eis_device *device = nullptr;
    bool injection = argc == 3;
    auto caps = {injection ? EIS_DEVICE_CAP_POINTER_ABSOLUTE : EIS_DEVICE_CAP_POINTER,
                 EIS_DEVICE_CAP_BUTTON, EIS_DEVICE_CAP_SCROLL, EIS_DEVICE_CAP_KEYBOARD};
    while (poll(fds, 2, 15000) > 0) {
        eis_dispatch(ctx);
        while (auto event = eis_get_event(ctx)) {
            auto type = eis_event_get_type(event);
            if (type == EIS_EVENT_CLIENT_CONNECT) {
                auto client = eis_event_get_client(event);
                eis_client_connect(client);
                auto seat = eis_client_new_seat(client, "Test");
                for (auto cap : caps)
                    eis_seat_configure_capability(seat, cap);
                eis_seat_add(seat);
                eis_seat_unref(seat);
            } else if (type == EIS_EVENT_SEAT_BIND && !device) {
                device = eis_seat_new_device(eis_event_get_seat(event));
                eis_device_configure_name(device, "Test input");
                for (auto cap : caps)
                    eis_device_configure_capability(device, cap);
                if (injection) {
                    auto region = eis_device_new_region(device);
                    eis_region_set_offset(region, 0, 0);
                    eis_region_set_size(region, 800, 600);
                    eis_region_add(region);
                    eis_region_unref(region);
                }
                eis_device_add(device);
                eis_device_resume(device);
                puts("ready");
                fflush(stdout);
            } else if (type == EIS_EVENT_CLIENT_DISCONNECT)
                return 0;
            else if (type == EIS_EVENT_KEYBOARD_KEY)
                printf("key %u %d\n", eis_event_keyboard_get_key(event),
                       eis_event_keyboard_get_key_is_press(event));
            else if (type == EIS_EVENT_POINTER_MOTION_ABSOLUTE)
                printf("move %d %d\n", int(eis_event_pointer_get_absolute_x(event)),
                       int(eis_event_pointer_get_absolute_y(event)));
            else if (type == EIS_EVENT_BUTTON_BUTTON)
                printf("button %u %d\n", eis_event_button_get_button(event),
                       eis_event_button_get_is_press(event));
            else if (type == EIS_EVENT_SCROLL_DISCRETE)
                printf("wheel %d %d\n", eis_event_scroll_get_discrete_dx(event),
                       eis_event_scroll_get_discrete_dy(event));
            fflush(stdout);
            eis_event_unref(event);
        }
        if (fds[1].revents) {
            char op;
            if (!device || read(STDIN_FILENO, &op, 1) != 1)
                return 1;
            switch (op) {
            case '1':
            case '2':
            case '3':
                eis_device_start_emulating(device, op - '0');
                break;
            case 's':
                eis_device_stop_emulating(device);
                continue;
            case 'm':
                eis_device_pointer_motion(device, 60, 10);
                break;
            case 'r':
                eis_device_pointer_motion(device, -130, 0);
                break;
            case 'b':
                eis_device_button_button(device, BTN_LEFT, true);
                break;
            case 'k':
                eis_device_keyboard_key(device, KEY_LEFTCTRL, true);
                break;
            case 'f':
                eis_device_keyboard_key(device, KEY_F12, true);
                break;
            default:
                return 1;
            }
            eis_device_frame(device, eis_now(ctx));
        }
    }
    return 1;
}
