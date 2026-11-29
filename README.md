# Barnix: установочный образ (64 бита)

`barnix64-setup.iso` — установщик Barnix x86_64 (BIOS и UEFI). Файл хранится через Git LFS.

Записать на флешку (замените /dev/sdX, проверьте `lsblk`):

    sudo dd if=barnix64-setup.iso of=/dev/sdX bs=4M status=progress conv=fsync

Подробности: docs/INSTALL.md в ветке x86_64.
