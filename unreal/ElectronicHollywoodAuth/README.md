# Electronic Hollywood Auth

将此目录复制到 UE 5.8 C++ 项目的 `Plugins/ElectronicHollywoodAuth`，编译项目并启用插件。运行 PIE 后，在 Blueprint 中通过 `Get Game Instance Subsystem` 获取 `EhAccountSubsystem`。

1. 在 Web 的账户页创建一条私有资产草稿并生成 UE 令牌。
2. 在 Blueprint 绑定 `OnDraftsLoaded`、`OnError` 和 `OnLoginRequired`。将用户运行时输入的令牌传给 `Sign In`。默认 API 端口为 4000，插件只连接本机。
3. 在 `OnDraftsLoaded` 中显示返回的草稿。用 `Refresh Private Asset Drafts` 重新加载。
4. 在 Web 撤销当前令牌后刷新列表，确认插件清空列表并提示重新登录。退出后刷新应立即触发 `OnLoginRequired`。用另一个账户的令牌登录，确认只出现该账户的草稿。

把令牌作为运行时输入，避免写入 Blueprint 默认值或项目配置。当前插件通过 Game Instance Subsystem 提供 Blueprint 接口，由宿主项目连接界面。服务端已验证有效、过期、撤销和跨账户访问，UE 5.8 编译和 PIE 验收仍待执行。
