# Refrain

<p align="center">
  <img src="docs/assets/refrain-banner.png" alt="リフレイン — Refrain" width="800">
</p>

<p align="center">
  <a href="README.md">English</a> · <strong>简体中文</strong>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-2f6f44?style=for-the-badge&logo=opensourceinitiative&logoColor=white" alt="许可证：MIT"></a>
  <a href="docs/building.md"><img src="https://img.shields.io/badge/C%2B%2B-26-00599c?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++26"></a>
  <img src="https://img.shields.io/badge/Minecraft-26.3-3c8527?style=for-the-badge" alt="Minecraft 26.3">
  <img src="https://img.shields.io/badge/Protocol-777-3c8527?style=for-the-badge" alt="协议 777">
  <img src="https://img.shields.io/badge/DataVersion-5023-3c8527?style=for-the-badge" alt="DataVersion 5023">
</p>

<p align="center">
  <a href="https://github.com/OtonashiHorobu/refrain/actions/workflows/linux-build.yml"><img src="https://github.com/OtonashiHorobu/refrain/actions/workflows/linux-build.yml/badge.svg?branch=main" alt="linux-build"></a>
  <a href="https://github.com/OtonashiHorobu/refrain/actions/workflows/msvc-build.yml"><img src="https://github.com/OtonashiHorobu/refrain/actions/workflows/msvc-build.yml/badge.svg?branch=main" alt="msvc-build"></a>
  <a href="https://github.com/OtonashiHorobu/refrain/actions/workflows/mingw-build.yml"><img src="https://github.com/OtonashiHorobu/refrain/actions/workflows/mingw-build.yml/badge.svg?branch=main" alt="mingw-build"></a>
  <a href="https://github.com/OtonashiHorobu/refrain/actions/workflows/codeql.yml"><img src="https://github.com/OtonashiHorobu/refrain/actions/workflows/codeql.yml/badge.svg?branch=main" alt="CodeQL"></a>
</p>

<p align="center">
  <a href="#状态">项目状态</a> · <a href="#快速开始">快速开始</a> · <a href="#功能特性">功能特性</a> · <a href="#环境要求">环境要求</a> · <a href="#文档">文档</a> · <a href="#许可证">许可证</a>
</p>

Refrain 是 Minecraft Java 版 26.3（协议 777，DataVersion 5023）的服务器实现，使用 C++26 编写。它是一个无图形界面的专用服务器：加载、生成并存储世界，运行确定性的 20 Hz 模拟，并实现原版协议，因此未修改的 26.3 客户端可以加入。

Refrain 与 Mojang 或 Microsoft 没有关联，也未获得其认可或批准。它不包含 Mojang 的代码或资产。`content/vanilla/` 下的游戏派生表带有单独的[声明](content/vanilla/NOTICE.md)。Minecraft 是 Mojang Synergies AB 的商标。

非 Minecraft 官方产品。未经 Mojang 或 Microsoft 批准或关联。

## 状态

Refrain 处于预发布阶段。服务器可以运行以下功能，但玩法覆盖仍不完整，首次正式发布前不作兼容性承诺。

当前已实现：

- **原版客户端可加入。** 服务器支持协议 777（Minecraft Java 版 26.3）的在线与离线模式。状态查询、登录、配置、游戏阶段、区块流送、玩家列表、游戏内命令以及物品栏和容器交互均可与未修改客户端配合工作。
- **经参考验证的世界生成。** 主世界、下界和末地会生成生物群系、地形、雕刻器、地物和结构。生成结果会与目标版本的参考世界比对，已知差距记录在[验证状态](docs/worldgen.md#verification-status)中。
- **原生世界存储与 Anvil 互操作。** RWF v1 原生存储世界，并无损导入/导出该格式覆盖字段的原版 Anvil 世界，包括 zstd 与 LZ4 压缩区域。
- **确定性的无头运行时。** 20 Hz tick 循环、纯文本控制台、脚本化重放、状态哈希、自动保存、区域恢复和卡顿 watchdog。相同世界与相同命令序列会在相同 tick 产生相同哈希。
- **Mod 与 gamepack 组合。** 清单、版本与依赖解析、按服务选择一个 provider、原生 mod 入口 ABI、签名包和内容寻址的内容存储。
- **Schema、契约与工具链。** RSC 与 RIDL schema 编译器生成带版本号的 C/C++ 契约头、反射元数据和 host 契约的 Rust 绑定。`refrain-tools` 涵盖世界转换、gamepack 与 mod 校验、内容打包、协议机器人、数据包捕获、schema 生成与诊断。

当前尚未实现：

- 图形客户端；Refrain 仅提供服务器；
- 26.3（协议 777）之外的协议或游戏版本；
- 完整的原版玩法：许多机制、命令与实体行为仍缺失；
- 超出有界回调范围的外部 WebAssembly mod：已安装的包若声明 wasm loader，会通过验证、实例化、使用授予的 host imports，并在单次调用预算内响应 host 分派的回调；但 guest 还不能注册内容、监听器或 provider。原生 mod 已可完整加载。

## 快速开始

解压对应平台的发布归档，并从归档目录启动服务器：

```bash
./run-server.sh
```

第一次启动会在工作目录旁写入 `eula.toml`（`eula = false`），打印 EULA 提示后退出，不创建世界也不打开端口。阅读
[Minecraft 最终用户许可协议](https://www.minecraft.net/en-us/eula)，
接受并启动：

```bash
./run-server.sh --accept-eula
```

接受后，服务器从 Mojang 的版本清单获取 Minecraft Java 版 26.3 官方 server 归档，验证已发布的 SHA-1，将数据包和结构模板解压到 `./data`，创建 `./world` 和 `./config`，生成出生点区域，并监听 `0.0.0.0:25565`。归档中的任何内容都不会提交或再分发；只有解压后的数据留在本机，后续启动无需网络即可复用。`--no-data-download` 禁止联网获取，适用于已有本地 `./data` 的离线主机。

使用未修改的 Minecraft Java 版 26.3 客户端连接 `localhost:25565`。默认配置启用 online mode 并验证玩家会话；本地测试可在 `config/network.toml` 中设置 `online_mode = false`，首次启动会按默认值写出该文件。

从源码检出构建项目、依赖和测试套件：

```bash
git clone https://github.com/OtonashiHorobu/refrain.git
cd refrain
scripts/bootstrap.sh
```

脚本检查工具链，通过 Conan 解析全部依赖，配置 `conan-release` preset，构建并运行测试。然后以相同方式启动服务器；它会在二进制旁或其上方目录找到内置组合与受版本跟踪的游戏数据：

```bash
build/Release/bin/refrain-server
```

修改后重新运行测试：`./build/Release/bin/refrain-tests`。`scripts/ci.sh --offline` 运行完整本地门禁：vendor 检查、schema drift 检查、C ABI 编译检查、单元测试、CLI 契约、runtime、first-run、diagnostics、extraction 与 crash-reporter 冒烟测试和格式检查。

检出也可以不联网准备游戏数据，例如使用自己拥有的 `server.jar`：

```bash
scripts/fetch-content.sh /path/to/server.jar
build/Release/bin/refrain-server --data-dir content/vanilla/26.3 --no-data-download
```

将已有原版世界导入 RWF 并在其上启动服务器：

```bash
build/Release/bin/refrain-tools world import \
    --from /path/to/vanilla-world --to /path/to/rwf-world
build/Release/bin/refrain-server --world /path/to/rwf-world
```

查看[运行服务器](docs/running.md)了解首次启动流程、默认值、配置文件、控制台命令和转换工具。

## 功能特性

- **协议。** 通过 TCP 实现握手、状态、登录、配置和游戏阶段，支持压缩、在线与离线 profile、服务器列表状态、玩家列表功能、按视距的区块流送以及速率与积压预算。
- **世界生成。** 由数据包驱动的主世界、下界与末地地形、生物群系选择、地表规则、雕刻器、地物、结构和模板片段。不随附任何游戏资产；服务器在首次接受的启动中从目标游戏版本本地解包数据。
- **世界格式。** RWF v1 区域文件使用 A/B 索引提交和 CRC32C 校验，支持无损 Anvil 导入/导出、`world fsck`、压缩和离线 palette 重建。
- **运行时。** 基于小型线程集的固定 20 Hz tick 循环、stdin 控制台、按 tick 索引的重放格式、确定性状态哈希、自动保存和 watchdog。
- **Mod。** 带 SemVer 依赖范围的 mod 清单、每个服务一个 provider 的 gamepack 组合、原生 C 入口、ML-DSA-65 包签名和 BLAKE3 内容寻址存储。
- **契约。** 以 RIDL 声明的服务和带版本号的 C ABI/C++ 包装；以 RSC 声明的数据和数据包布局。生成的头文件在 CI 中检查漂移。
- **工具链。** `refrain-tools` 转换世界、校验 gamepack 与 mod、打包与校验包、运行协议机器人和负载客户端、记录与比较数据包捕获、生成 schema 并本地提取游戏数据。
- **测试。** Boost.UT 测试套件、合成 fixture、golden 文件、覆盖所有 serverbound 解码器的 fuzz 冒烟测试、参考世界生成 oracle 和 `scripts/soak.sh` 负载基线。

## 环境要求

Linux x86_64 是受支持的开发平台。Windows x86_64 构建会在 CI（MinGW 和 MSVC）中编译并测试，并生成 Windows 归档，但不是主要开发环境。不支持 macOS。服务器是无头的，不需要 GPU、显示设备或音频设备。

| 组件 | 要求 |
|---|---|
| Linux | x86_64，内核 6.x 或更新 |
| 编译器 | GCC 16 或更新（C++26） |
| CMake | 4.2 或更新 |
| Conan | 2.31 或更新 |
| Ninja | 任意较新版本 |
| Python | 3.11 或更新（工具链与 Conan） |

所有第三方库均通过 Conan 从
[`conan/locks/vendor.lock`](conan/locks/vendor.lock) 解析。CMake 不下载任何内容。构建顺序、构建选项、加固与发布归档见[构建](docs/building.md)。

## 仓库结构

| 路径 | 内容 |
|---|---|
| `include/refrain/` | 公共头文件，按模块分组 |
| `src/` | 模块实现与 CLI 入口 |
| `sdk/idl/` | RIDL 服务契约源文件 |
| `sdk/generated/` | 生成的 C ABI 头、C++ 包装和 Rust host 绑定 |
| `schema/` | RSC 数据与数据包 schema |
| `mods/` | 内置第一方 mod 及其清单 |
| `gamepack/` | 默认组合与冒烟测试预设 |
| `content/vanilla/` | 带有单独声明的游戏派生表；数据包本地生成 |
| `demo/` | 未打包的示例 mod |
| `test/` | Boost.UT 测试套件、fixture 与 golden 文件 |
| `bench/` | Google Benchmark 基准套件 |
| `tools/` | Schema 编译器、内容与世界生成工具、仓库检查 |
| `scripts/` | bootstrap、CI、内容获取、soak 与发布脚本 |
| `cmake/`, `conan/` | 构建模块、仓库内 recipe 与依赖锁 |
| `.github/` | CI 工作流与 issue、pull request 模板 |
| `docs/` | 用户、开发者和参考文档 |

## 文档

[文档索引](docs/README.md)按用途、开发和参考组织所有指南。从这里开始；常用入口：

- [运行服务器](docs/running.md) — 命令行、TOML 配置、控制台命令、客户端加入行为与世界转换。
- [构建](docs/building.md) — 前置要求、bootstrap、构建选项、加固与发布归档。
- [世界生成数据](docs/worldgen.md) — 生成数据包与结构模板，以及参考验证测试覆盖的内容。
- [架构](docs/architecture.md) — 分层、契约、组合、网络、存储与 tick 循环。

## 社区与贡献

开发在 GitHub 上进行。阅读 [CONTRIBUTING.md](CONTRIBUTING.md) 了解工作流、编码规则和提交约定；每个提交都带有 `Signed-off-by` 尾注。通过 issue 模板报告 bug 和提出功能。参与受[行为准则](CODE_OF_CONDUCT.md)约束。

安全问题请通过 [SECURITY.md](SECURITY.md) 中的私密渠道报告，绝不要在公开 issue 中报告。文档或命令行工具的无障碍障碍记录在 [ACCESSIBILITY.md](ACCESSIBILITY.md) 中，包括如何报告。

## 许可证

Refrain 以 MIT 许可证分发。许可证文本见 [LICENSE](LICENSE)，第三方组件以及 `content/vanilla/` 下游戏派生数据所适用的条款见 [NOTICE.md](NOTICE.md)。
