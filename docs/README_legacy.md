# Electronic Hollywood V1.0 技术文档

本目录包含技术栈评审和开发环境要求，基于 `PRD_legacy_UE.md` 整理。

## 文档清单

| 文档 | 说明 | 整理日期 |
|---|---|---|
| [PRD_legacy_UE.md](PRD_legacy_UE.md) | 产品需求文档（基线；2026-11-18 修订：先本地离线、后上云，新增 EH-L01～L16） | 2026-11-17 |
| [Electronic_Hollywood_Tech_Stack.html](Electronic_Hollywood_Tech_Stack.html) | 技术栈与技术路线评审（12 章，HTML） | 2026-11-18 |
| [Electronic_Hollywood_Dev_Environment.html](Electronic_Hollywood_Dev_Environment.html) | 开发环境要求（16 章，HTML） | 2026-11-18 |
| [Electronic_Hollywood_Open_Source_License_Compliance.html](Electronic_Hollywood_Open_Source_License_Compliance.html) | 开源与许可证合规指南（13 章，HTML） | 2026-11-18 |
| [Electronic_Hollywood_Local_First_Plan.html](Electronic_Hollywood_Local_First_Plan.html) | 本地离线版实施方案：先本地、测试通过再上云（12 章，HTML） | 2026-11-18 |

## 查看方式

HTML 文档支持深色模式，可以直接在浏览器中打开：

**Windows（当前目录）：**
```bash
start Electronic_Hollywood_Tech_Stack.html
start Electronic_Hollywood_Dev_Environment.html
start Electronic_Hollywood_Open_Source_License_Compliance.html
start Electronic_Hollywood_Local_First_Plan.html
```

**macOS / Linux：**
```bash
open Electronic_Hollywood_Tech_Stack.html
xdg-open Electronic_Hollywood_Dev_Environment.html
xdg-open Electronic_Hollywood_Open_Source_License_Compliance.html
xdg-open Electronic_Hollywood_Local_First_Plan.html
```

**或者在 VS Code 中右键选择"Open with Live Server"。**

## 技术栈评审要点

1. **大方向正确。** UE5 + Next.js / NestJS / PostgreSQL 是主流组合，没有错误。
2. **4 个会卡住 V1.0 的高风险问题：**
   - 云端工作台默认 Editor 能力，但 Pixel Streaming 推的是打包程序，且 Editor 推流触及 EULA 限制。
   - 缺少"用户上传资产 → Cook → 运行时挂载"的流水线。
   - 镜头数据有两个事实来源（数据库和 Sequencer）。
   - 开源仓库和 Epic / Fab 内容许可有冲突。
3. **版本锁定：** UE 5.8.x、Next.js 16.x、Node.js 24 LTS、PostgreSQL 17/18、Redis/Valkey 8。
4. **对象存储：** 本地开发使用 SeaweedFS，不使用已停止维护的 MinIO 社区版。

详细修正方案、架构图和各层技术栈表见 HTML 文档。

## 开发环境要点

- Web 开发：Node.js 24 LTS + pnpm 10 + Docker，普通笔记本即可。
- UE5 开发（Windows）：VS 2022 + MSVC 14.44，16 核 CPU、64 GB 内存、16 GB 以上显存的 RTX 显卡。
- 云端推流节点 GPU 必须带 NVENC，且要用数据中心 GPU（L4、L40S、A10G）。GeForce RTX 驱动许可禁止数据中心部署，只能用于本地开发机。A100、H100 没有 NVENC，不可用。
- 首次启动：`pnpm install` → `docker compose up -d` → `pnpm db:migrate` → `pnpm dev`。

环境分类、硬件配置、版本锁定和自检清单见 HTML 文档。

## 开源与许可证合规要点

- **三层许可证分开管理：** 平台代码（建议 Apache-2.0）、第三方依赖（MIT、BSD、UE EULA 等）、用户资产（上传者自选）。
- **平台代码许可证必须在阶段 1 确定。** 有外部贡献者之后再改许可证会很困难。
- **UE 工程可以开源平台自研的插件和配置，** 但不能包含引擎二进制、引擎源码、Starter Content 和 Fab 商城资产。
- **UE 本身要付费：** 云端摄影棚属于向用户提供运行时程序，平台年收入超过 100 万美元后，很可能要按 5% 分成，需向 Epic 确认。
- **贡献者协议：** 只做社区开源用 DCO；计划做开源核心加付费企业版，需要用 CLA。
- **立项前必须确认的高风险项：** 测绘法规、Editor 云端推流授权、Fab 内容再分发、用户上传内容的侵权责任。

详细内容见 HTML 文档。

## 开发顺序（2026-11-18 决定）

- **先做本地离线版，本地验收通过后再上云。** 本地版在一台 Windows 工作站上断网跑通 PRD 第 21 章演示。
- Pixel Streaming、云端会话、GPU 资源池（PRD 阶段 10、验收 17.3）后移到上云阶段，上云再分为平台上云（C1）和云端摄影棚（C2）两步。
- 本地版按上云形态设计：文件只走 S3 API，长任务只走队列，UE 不直连数据库，地址全部来自配置。
- UE 技术验证（资产包挂载、MRQ 命令行渲染、Editor 断网启动）与阶段 1 并行，最先做。

## 文档状态

- **状态：** 供技术评审使用，版本号须在技术验证后锁定。
- **待确认事项：** Editor 云端推流授权、真实场景素材授权、Linux 渲染节点画质、VS 2026 兼容性等，均在 HTML 文档中列出。
- **EULA 和许可结论为技术判断，不是法律意见。** 最终以 Epic 的书面答复和法律顾问意见为准。

## 下一步

1. 立项时：向 Epic 发出授权咨询（不必等到上云前）；咨询律师确认测绘法规、用户协议、商标检索。
2. 阶段 1（EH-001～EH-010、EH-L01）：确定平台代码许可证、创建 LICENSE / NOTICE / CONTRIBUTING.md、配置 DCO、初始化仓库，从第一天起保证断网可启动。
3. 与阶段 1 并行：阶段 1′ UE 技术验证（EH-L02～L04，EH-044 提前）。
4. 阶段 3′：资产入库流水线（本地版不做 Cook）。
5. 阶段 8：镜头文档与 Level Sequence 双向转换（EH-L11）。
6. 本地验收通过、满足上云前置条件后，进入 C1 平台上云。

PRD 已于 2026-11-18 按上述顺序修订（开发阶段、里程碑、验收演示均已更新），修订内容见本地方案文档第 12 章。

---

*技术栈文档和开发环境文档基于 PRD V1.0 和截至 2026-11-18 的公开资料整理。*
