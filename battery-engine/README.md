# BatteryEngine 引擎源码（PR #34 配套）

这是冰蓝 PR #34「外设电量模块」所依赖的读数引擎 `BatteryEngine.dll` 的完整源码，
应作者要求整理于此，供审阅与决策。**它不在 PR #34 的变更范围内**，单独放在本分支。

## 构成

| 目录 | 内容 | 来源 |
|---|---|---|
| `engine/` | 适配层（本次融合新增）：`bh_engine.cpp` 把读数能力封装成 4 个 C ABI 导出函数；`bhcli.cpp` 是命令行对数工具；`build-engine.sh` 是构建脚本；`include/` 是两个随附的蓝牙头文件（mingw-w64 公共领域头文件） | 本次提交者编写 |
| `batteryhub-src/` | 读数实现本体：`src/` 核心（hid/devices/status_json/labels/brands/i18n/report/battery_history）+ `src/drivers/` 全部设备驱动 + `src/windows/CMakeLists.txt`（官方 Windows 构建参考，未参与本引擎构建） | 开源项目 BatteryHub |

## 来源与许可证

- BatteryHub：krisgfx9/Wireless-Device-Battery-Monitor，**GPL-3.0**（许可证原文见
  `batteryhub-src/LICENSE`）。原作者仓库目前因账号问题下线，本份源码取自其分叉
  zainnoori/Wireless-Device-Battery-Monitor，内容与原仓一致。
- `batteryhub-src/` 整体为 GPL-3.0；`engine/` 适配层链接它，同样按 GPL-3.0 理解。
- 冰蓝 PR #34 的代码只通过 P/Invoke 调用下方接口，不包含本目录任何代码。

## 接口（C ABI）

- `BhPollJson()` — 全量轮询，返回全部设备 JSON（名称/种类/电量/电压/充电/休眠等）
- `BhExtrasJson()` — 历史与估算（预计剩余时间等）
- `BhDumpHid()` — HID 设备诊断转储
- `BhShutdown()` — 释放

## 构建

Linux 主机交叉编译（MinGW-w64），与 BatteryHub 官方 Windows 构建同工具链：

```bash
# 目录结构需保持 batteryhub-src 与 engine 的相对关系，
# 或直接取 BatteryHub 仓库本体、把 engine/ 放进其根目录
engine/build-engine.sh   # 产物：engine/out/BatteryEngine.dll 与 bhcli.exe
```

脚本编译的单元以脚本内清单为准（核心 8 个 + `src/drivers/*.cpp` 全部驱动）。
编出的 DLL 为静态链接、无外部运行时依赖，放冰蓝程序目录即可被 PR #34 的模块加载；
缺失时模块安静降级。

## 覆盖与实测

- 驱动为 BatteryHub 社区多年积累（罗技 HID++、蓝牙标准电量服务、HFP 系统属性、
  各品牌私有协议等）；新设备仍需逐个新增驱动，这是该方案的固有维护成本。
- 提交者真机实测：Windows 11，罗技鼠标（HID++）、华为眼镜（HFP 属性）读数正常；
  其余驱动未逐一实测。
