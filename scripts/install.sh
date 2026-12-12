#!/usr/bin/env bash
# 编译并安装 libhide-menu.so 到 nautilus 扩展目录，然后重启 nautilus。
set -euo pipefail
cd "$(dirname "$0")/.."

echo "[1/4] 检查依赖"
pkg-config --exists libnautilus-extension-4 || {
  echo "缺少 libnautilus-extension-4，请先: sudo apt install libnautilus-extension-dev"; exit 1; }
pkg-config --exists gtk4 || {
  echo "缺少 gtk4，请先: sudo apt install libgtk-4-dev"; exit 1; }

echo "[2/4] 编译"
make -s

echo "[3/4] 安装到 /usr/lib/x86_64-linux-gnu/nautilus/extensions-4/"
sudo install -m 644 libhide-menu.so /usr/lib/x86_64-linux-gnu/nautilus/extensions-4/libhide-menu.so

echo "[4/4] 重启 nautilus"
nautilus -q || true
sleep 1
pgrep -x nautilus | xargs -r kill 2>/dev/null || true
sleep 1
nohup nautilus --new-window "$HOME" >/tmp/nautilus-restart.log 2>&1 &
sleep 4
pid=$(pgrep -x nautilus | head -1)
if [ -n "$pid" ] && grep -q libhide-menu /proc/"$pid"/maps; then
  echo "安装完成，扩展已加载 (nautilus pid=$pid)"
else
  echo "警告: 未能确认扩展加载，请查看 /tmp/nautilus-restart.log"; exit 1
fi
