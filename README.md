# Caffeine Tray

一个极简的 Linux 系统托盘小工具，用来临时阻止屏幕保护/自动息屏。

左键单击托盘图标即可切换“咖啡因模式”：开启时通过 D-Bus 调用 `org.freedesktop.ScreenSaver.Inhibit`，关闭时自动解除。图标和提示文本会随状态变化；同时支持根据系统深浅色主题自动切换图标样式。

---

## 功能

- 🖱️ **左键单击**：切换屏幕保护抑制
- 🖱️ **右键单击**：发出自定义 D-Bus 信号 `com.caffeine.Tray.CaffeineToggled`
- 🖱️ **快速双击右键**：退出程序
- 🌓 **自动主题适配**：监听 `xdg-desktop-portal` 主题变化，自动切换深浅色图标
- 🔇 **真正静态链接**：使用 musl 构建 libdbus，生成的二进制无动态库依赖、无 glibc NSS 警告
- 📦 **体积小巧**：musl 静态链接后约 430 KB

---

## 项目结构

```
caffeine/
├── CMakeLists.txt
├── README.md
├── icon/                  # SVG 图标源文件 + 内嵌 .inc 像素数据
├── src/                   # 源代码
│   ├── caffeine.c         # 主程序、信号处理、点击交互
│   ├── common.h           # 公共常量与全局状态
│   ├── icon.c/h           # 内嵌图标数据与 SNI pixmap 编码
│   ├── screensaver.c/h    # 屏保抑制（org.freedesktop.ScreenSaver）
│   ├── sni.c/h            # StatusNotifierItem 协议实现
│   └── theme.c/h          # 深浅色主题检测与监听
└── 3rdparty/
    ├── dbus/              # musl 构建的静态 libdbus-1.a 与公开头文件
    └── dbus-src/          # dbus 源码（.gitignore 忽略，仅用于重新构建依赖）
```

---

## 构建

### 依赖

- CMake >= 3.17
- ninja（推荐）或 make
- `musl-gcc`（推荐，Fedora 上可 `sudo dnf install musl-gcc`）

`CMakeLists.txt` 会自动检测 `musl-gcc`。如果未安装，会回退到系统 gcc，但静态链接时可能出现 glibc NSS 警告。

### 编译

推荐使用 Ninja Multi-Config 生成器（支持 Debug / Release 切换，无需重新配置）：

```bash
cd /path/to/caffeine
mkdir build && cd build
cmake -G "Ninja Multi-Config" ..
cmake --build . --config Release
```

也支持单配置生成器（plain Ninja、Unix Makefiles）：

```bash
mkdir build && cd build
cmake ..          # 默认 Release
make              # 或 ninja
```

构建产物为 `build/caffeine`（单配置）或 `build/Release/caffeine`（多配置）。

Debug 构建（保留符号，不 strip）可用 `--config Debug`。

### 便利目标

```bash
cmake --build . --target dist  # 显示构建信息与二进制大小
```

### 验证

```bash
file build/caffeine   # 或 build/Release/caffeine
ldd build/caffeine    # 应显示“不是动态可执行文件”
```

---

## 运行

```bash
./build/caffeine
```

程序会在系统托盘注册一个 StatusNotifierItem。点击图标即可看到事件输出。

### 环境变量

| 变量                       | 说明         |
| ------------------------ | ---------- |
| `CAFFEINE_FORCE_DARK=1`  | 强制使用深色主题图标 |
| `CAFFEINE_FORCE_LIGHT=1` | 强制使用浅色主题图标 |

用于测试或绕过自动检测：

```bash
CAFFEINE_FORCE_DARK=1 ./build/caffeine
```

---

## 主题检测优先级

程序按以下顺序判断当前深浅色主题：

1. `CAFFEINE_FORCE_DARK` / `CAFFEINE_FORCE_LIGHT` 环境变量
2. `xdg-desktop-portal`：`org.freedesktop.appearance color-scheme`
   
   - `0` = 无偏好
   
   - `1` = 深色
   
   - `2` = 浅色
3. GTK 配置：`~/.config/gtk-3.0/settings.ini` 或 `gtk-4.0/settings.ini`
4. 默认浅色

运行时若收到 portal 的 `SettingChanged` 信号，图标会实时刷新。

---

## 重新构建 libdbus（可选）

`3rdparty/dbus/` 中已经包含用 musl 构建好的静态库。如需重新构建，可执行：

```bash
cd 3rdparty/dbus-src
curl -L https://gitlab.freedesktop.org/dbus/dbus/-/archive/dbus-1.16.2/dbus-dbus-1.16.2.tar.gz -o dbus.tar.gz
tar xzf dbus.tar.gz
cd dbus-dbus-1.16.2

CC=musl-gcc meson setup build-musl \
    -Ddefault_library=static -Dmessage_bus=false -Dtools=false \
    -Ddoxygen_docs=disabled -Dxml_docs=disabled \
    -Dmodular_tests=disabled -Dasserts=false -Dverbose_mode=false \
    -Dintrusive_tests=disabled -Dinstalled_tests=false \
    -Dx11_autolaunch=disabled -Dlaunchd=disabled -Dapparmor=disabled \
    -Dselinux=disabled -Dlibaudit=disabled -Dsystemd=disabled \
    --buildtype=release

ninja -C build-musl

mkdir -p ../../dbus/lib ../../dbus/include/dbus-1.0/dbus
cp build-musl/dbus/libdbus-1.a ../../dbus/lib/
cp dbus/dbus.h dbus/dbus-*.h ../../dbus/include/dbus-1.0/dbus/
cp build-musl/dbus/dbus-arch-deps.h ../../dbus/include/dbus-1.0/dbus/
```

---

## 为什么用 musl？

用 glibc 完全静态链接时，链接器会报如下警告：

```
Using 'getgrouplist' in statically linked applications requires at runtime
the shared libraries from the glibc version used for linking
```

这是因为 glibc 的 `getaddrinfo` / `getpwnam_r` / `getgrouplist` 等函数依赖运行时的 NSS（Name Service Switch）共享库，导致所谓“静态二进制”并不真正独立。musl 把这些功能都集成在 libc 中，配合 `-static` 可以得到真正无动态依赖、无警告的二进制，且体积更小。

---

## 许可证

本项目源码采用 [MIT](LICENSE) 许可证。

`3rdparty/dbus/` 中的文件来自 freedesktop.org 的 dbus 项目，遵循其原有许可证。
