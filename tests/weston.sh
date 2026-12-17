#!/bin/sh
exec weston --backend=headless-backend.so --socket=wayland-test --width=800 --height=600 --idle-time=0 --no-config
