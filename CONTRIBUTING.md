# 参与贡献

平台代码使用 Apache License 2.0。提交贡献即表示你同意下面的开发者来源证书（Developer Certificate of Origin, DCO 1.1）。

每次提交请加上签名：

```bash
git commit -s
```

这会在提交说明末尾加入：

```text
Signed-off-by: Your Name <you@example.com>
```

## Developer Certificate of Origin 1.1

```text
Developer Certificate of Origin
Version 1.1

Copyright (C) 2004, 2006 The Linux Foundation and its contributors.
1 Letterman Drive
Suite D4700
San Francisco, CA, 94129

Everyone is permitted to copy and distribute verbatim copies of this
license document, but changing it is not allowed.

Developer's Certificate of Origin 1.1

By making a contribution to this project, I certify that:

(a) The contribution was created in whole or in part by me and I
    have the right to submit it under the open source license
    indicated in the file; or

(b) The contribution is based upon previous work that, to the best
    of my knowledge, is covered under an appropriate open source
    license and I have the right under that license to submit that
    work with modifications, whether created in whole or in part
    by me, under the same open source license (unless I am
    permitted to submit under a different license), as indicated
    in the file; or

(c) The contribution was provided directly to me by some other
    person who certified (a), (b) or (c) and I have not modified
    it.

(d) I understand and agree that this project and the contribution
    are public and that a record of the contribution (including all
    personal information I submit with it, including my sign-off) is
    maintained indefinitely and may be redistributed consistent with
    this project or the open source license(s) involved.
```

## 原生版开发约定

- 按 [PRD](docs/Electronic_Hollywood_V1.0_PRD.md) 的依赖边界和 16 GB 基准机验收。离线运行 `build.cmd test`，不得引入额外运行库。
- 变更工程格式时更新版本和兼容测试。变更渲染或导出时用固定镜头验证帧序、画面和内存占用。
- 运行时新增系统接口须说明用途，同时更新导入审计清单。

## 旧 Web 原型开发约定

- 按 `docs/DEVELOPMENT_PLAN.md` 的阶段实现，不把后续阶段的功能提前做成空壳。
- 服务地址、数据库和对象存储都从环境变量读取。
- 大文件走 S3 API。不要把 3D 资产提交进 Git。
- 页面和接口不能在运行时依赖外网字体、CDN 脚本或外部许可证页面。
