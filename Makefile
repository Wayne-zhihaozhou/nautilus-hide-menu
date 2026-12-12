# nautilus-hide-menu —— Nautilus(GTK4)右键菜单裁剪扩展
#
# 目标：编译出 libhide-menu.so，放入 nautilus 扩展目录，由 nautilus 进程内经
# GModule 加载。无需 Python / PyGObject。

PKG_NAUTILUS := libnautilus-extension-4
PKG_GTK      := gtk4

CC     ?= gcc
CFLAGS := -Wall -Wextra -O2 -fPIC \
          $(shell pkg-config --cflags $(PKG_NAUTILUS) $(PKG_GTK))
LIBS   := $(shell pkg-config --libs $(PKG_NAUTILUS) $(PKG_GTK))

TARGET := libhide-menu.so
SRC    := src/hide-menu.c

# 系统级扩展目录（nautilus 会扫描此目录）
EXT_DIR ?= /usr/lib/x86_64-linux-gnu/nautilus/extensions-4

.PHONY: all install uninstall clean check-deps restart

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) -shared $(CFLAGS) $< -o $@ $(LIBS)
	@echo "==> built $(TARGET)"

# 安装前确认依赖齐全
check-deps:
	@pkg-config --exists $(PKG_NAUTILUS) || \
	  { echo "缺少 $(PKG_NAUTILUS): sudo apt install libnautilus-extension-dev"; exit 1; }
	@pkg-config --exists $(PKG_GTK) || \
	  { echo "缺少 $(PKG_GTK): sudo apt install libgtk-4-dev"; exit 1; }

install: check-deps $(TARGET)
	install -m 644 $(TARGET) $(EXT_DIR)/$(TARGET)
	@echo "==> installed to $(EXT_DIR)/$(TARGET)"
	@echo "    重启 nautilus: make restart"

uninstall:
	rm -f $(EXT_DIR)/$(TARGET)
	@echo "==> removed $(EXT_DIR)/$(TARGET)"

clean:
	rm -f $(TARGET)

# 重启 nautilus。用 -x 精确匹配进程名，避免误杀其他含 "nautilus" 字样的进程。
restart:
	-nautilus -q
	@sleep 1
	@pgrep -x nautilus | xargs -r kill 2>/dev/null || true
	@sleep 1
	@nohup nautilus --new-window $(HOME) >/tmp/nautilus-restart.log 2>&1 & \
	 sleep 4; echo "==> nautilus restarted (pid: $$(pgrep -x nautilus | tr '\n' ' '))"

# 确认扩展已加载进 nautilus 进程
verify:
	@pid=$$(pgrep -x nautilus | head -1); \
	if [ -z "$$pid" ]; then echo "nautilus 未运行"; exit 1; fi; \
	echo "nautilus pid: $$pid"; \
	if grep -q libhide-menu /proc/$$pid/maps; then \
	  echo "OK: libhide-menu.so 已加载"; \
	else \
	  echo "未加载: 检查 $(EXT_DIR)/$(TARGET) 是否存在、是否被 nautilus 扫描到"; exit 1; \
	fi
