#!/usr/bin/env bash
# Optional: give the current user real-time scheduling permissions for steadier low latency (no longer limited to rtkit's priority 20).
# Needs sudo; log out and back in afterwards. The app works fine without running this script.
#   Arch Linux (and Manjaro, EndeavourOS, Omarchy): installs the realtime-privileges package and joins its "realtime" group
#   Other distributions: joins the "audio" group and writes the limits file itself
set -euo pipefail
USER_NAME="${SUDO_USER:-$USER}"

if command -v pacman > /dev/null 2>&1; then
    # Arch's own way: the package ships /etc/security/limits.d/99-realtime-privileges.conf (rtprio 98, memlock unlimited)
    GROUP=realtime
    echo ">> Arch Linux: installing realtime-privileges and adding ${USER_NAME} to the realtime group"
    sudo pacman -S --needed --noconfirm realtime-privileges
    sudo usermod -aG realtime "${USER_NAME}"
    # A limits file left by an earlier run of this script (audio group) is harmless, but no longer needed
    if [ -f /etc/security/limits.d/95-guitarstudio-audio.conf ]; then
        sudo rm -f /etc/security/limits.d/95-guitarstudio-audio.conf
        echo "   (removed the old audio-group limits file)"
    fi
else
    GROUP=audio
    echo ">> Adding user ${USER_NAME} to the audio group and allowing real-time priority 95 / locked memory"
    sudo groupadd -f audio
    sudo usermod -aG audio "${USER_NAME}"
    sudo tee /etc/security/limits.d/95-guitarstudio-audio.conf > /dev/null << 'LIMITS'
# Guitar Studio: allow the audio group to use real-time scheduling (low-latency audio)
@audio   -  rtprio     95
@audio   -  memlock    unlimited
LIMITS
fi

echo ">> Allowing the ${GROUP} group to request low CPU wake-up latency (/dev/cpu_dma_latency) to reduce occasional dropouts"
sudo tee /etc/udev/rules.d/95-guitarstudio-cpu-dma-latency.rules > /dev/null << UDEV
KERNEL=="cpu_dma_latency", GROUP="${GROUP}", MODE="0660"
UDEV
sudo udevadm control --reload-rules && sudo udevadm trigger --name-match=cpu_dma_latency || true
echo ">> Done. Please log out and log back in (check with: groups | grep ${GROUP})."
echo
echo "Optional (less latency jitter): add these kernel boot parameters"
echo "    preempt=full threadirqs"
if [ -d /boot/loader/entries ]; then
    echo "systemd-boot: append them to the 'options' line in /boot/loader/entries/*.conf, then reboot."
elif command -v grub-mkconfig > /dev/null 2>&1; then
    echo "GRUB: add them to GRUB_CMDLINE_LINUX_DEFAULT in /etc/default/grub, run"
    echo "    sudo grub-mkconfig -o /boot/grub/grub.cfg"
    echo "and reboot."
else
    echo "GRUB: add them to GRUB_CMDLINE_LINUX_DEFAULT in /etc/default/grub, run sudo update-grub and reboot."
fi
