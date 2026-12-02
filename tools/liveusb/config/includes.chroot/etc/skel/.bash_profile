# On the first console: start Guitar Studio full screen; when it is closed, power off
if [ "$(tty)" = /dev/tty1 ] && [ -z "${WAYLAND_DISPLAY:-}" ]; then
    export SDL_VIDEODRIVER=wayland,x11
    cage -s -- /usr/bin/guitarstudio
    sudo systemctl poweroff
fi
