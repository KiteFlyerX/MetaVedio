# 资产包规范

场景、角色、道具和动画分别打包，项目引用锁定到具体版本。完整字段以 PRD 第 13 章为准。

阶段 1 只在 `@eh/asset-spec` 中声明 Manifest 的 schema 版本：

```text
1.0
```

JSON Schema 校验、文件哈希和依赖检查是阶段 3 的 EH-021 到 EH-026，这一阶段没有实现，也不能把未校验的包当成合法资产。

最低字段仍然是 PRD 13.4 的 `schemaVersion`、`assetId`、`assetType`、`name`、`assetVersion`、`authorId`、`license`、`engine`、`units`、`coordinateSystem`、`entryPoint`、`dependencies` 和 `files`。引擎版本的校验目标是 `UE_ENGINE_VERSION`，当前示例值为 5.8.4。
