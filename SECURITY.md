**English** | [简体中文](#安全策略与公开审计)

# Security Policy

`engine_core` is an open-source, offline C++20 runtime foundation library (GPL-3.0) providing memory/threading primitives, W^X hooking utilities, and the minimal (~12 KB) zero-CRT pure-Win32 `version.dll` proxy loader for the Clausewitz Performance Accelerator plugins.

- **Zero Network & Zero Telemetry**: Contains zero networking, shell-execution, or telemetry code; `version.dll` imports only `KERNEL32.dll` (zero `VirtualProtect`, zero `IsDebuggerPresent`, zero TLS directory) and activates only for its configured game executable.
- **Public Verification**: Built and tested automatically via GitHub Actions on every commit, and audited via GitHub CodeQL and `tools/audit_pe_imports.py` in downstream plugin repositories.
- **Reporting Security Issues**: Please open a [GitHub Security Advisory](https://github.com/nsYW/engine_core/security/advisories/new) or [GitHub Issue](https://github.com/nsYW/engine_core/issues).

---

# 安全策略与公开审计

`engine_core` 是面向 Clausewitz 性能加速插件系列的 100% 开源、纯离线 C++20 运行时底座库（GPL-3.0），提供内存池、线程池、W^X 钩子基础设施以及约 12 KB 极简零 CRT 纯 Win32 `version.dll` 引导器。

- **零联网、零遥测**：不包含任何联网、命令执行或遥测代码；`version.dll` 仅导入 `KERNEL32.dll`（零 `VirtualProtect`、零 `IsDebuggerPresent`、零 TLS 目录），且仅对目标游戏主程序激活。
- **公开审计与自动测试**：每次提交均由 GitHub Actions 自动构建测试，并在下游三大游戏仓库中接受 CodeQL 与 `tools/audit_pe_imports.py` 静态门禁全量审计。
- **报告安全问题**：欢迎通过 [GitHub Security Advisory](https://github.com/nsYW/engine_core/security/advisories/new) 或 [GitHub Issue](https://github.com/nsYW/engine_core/issues) 反馈。
