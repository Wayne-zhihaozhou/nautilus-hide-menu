#!/usr/bin/env bash
# 移除扩展并重启 nautilus（恢复原始右键菜单）。
set -euo pipefail
EXT=/usr/lib/x86_64-linux-gnu/nautilus/extensions-4/libhide-menu.so

echo "[1/2] 移除 $EXT"
sudo rm -f "$EXT"

echo "[2/2] 重启 nautilus"
nautilus -q || true
sleep 1
pgrep -x nautilus | xargs -r kill 2>/dev/null || true
sleep 1
nohup nautilus --new-window "$HOME" >/tmp/nautilus-restart.log 2>&1 &
sleep 3
echo "已卸载，右键菜单恢复原状。"
