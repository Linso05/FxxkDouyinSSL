# FxxkDouyinSSL

Android LSPosed 模块，用于在**自有设备、自有应用与获得授权的测试环境**下研究 BoringSSL / Cronet / TTNet 的证书校验流程与本地 HTTPS 抓包调试。

> [!CAUTION]
> **使用、下载、克隆、编译、安装或分发本项目任何源码、二进制产物或衍生代码前，请务必完整阅读文末《免责声明与使用条款》。如您不同意其中任何一条，请立即停止使用并删除本项目全部内容。**

> **侵权删除提示**：如本项目名称、文案或代码内容不慎侵犯了任何个人或组织的合法权益，请通过 GitHub Issue 或站内私信联系维护者，核实后将第一时间予以删除或修改。

---

## 技术栈

- **Compile / Target SDK**: Android 16+ (`API 37.2`), `minSdk = 26`
- **UI**: 纯 Jetpack Compose + Material 3（支持 Android 12+ 动态取色）
- **Xposed 框架**: YukiHook `1.5.2`（BOM + KSP Compiler + Xposed82 Runtime）
- **Native Inline Hook**: ShadowHook `2.0.1`（Prefab + CMake + NDK 27）
- **包名 / 应用名**: `com.fxxkdouyinssl` / `FxxkDouyinSSL`

## 实现原理（仅供技术学习）

1. **不采用回调入口直接早退**  
   Cronet 注册的 `custom verify` 回调除返回状态码外，还会填充证书链对象、OCSP、SCT、`cert status`、`is_issued_by_known_root` 与异步校验状态。直接入口 `RET 0` 会导致状态未初始化，引发崩溃或连接异常断开。
2. **按 CTX / SSL 代理 custom verify 回调**  
   - 使用 ShadowHook 监听 `libttboringssl.so`、`libsscronet.so`、`libcronet.so`、`libssl.so` 加载。
   - Hook `SSL_CTX_set_custom_verify`、`SSL_set_custom_verify`，保存原始回调并替换为代理回调；同时跟踪 `SSL_new` / `SSL_free` 维护 `SSL* -> SSL_CTX*` 映射（注意 `SSL_CTX` 存在引用计数，不在 `SSL_CTX_free` 时误删回调映射）。
   - 握手时先执行原始回调以完成内部状态填充，仅将同步失败 `ssl_verify_invalid (1)` 覆写为 `ssl_verify_ok (0)`，保留 `ssl_verify_retry (2)`，并 Hook `SSL_get_verify_result` 返回 `0`。
3. **Java 层兜底默认关闭**  
   默认仅启用 Native 层 Hook；仅针对纯 Java 网络库可在模块界面手动开启 `X509ExtendedTrustManager` / OkHttp 兜底，避免影响部分 App 的 UI 主线程。

## 目录结构

```text
app/src/main/
├── AndroidManifest.xml
├── cpp/
│   ├── CMakeLists.txt
│   └── cronet_bypass.cpp
├── java/com/fxxkdouyinssl/
│   ├── PrefsKeys.kt
│   ├── hook/HookEntry.kt
│   └── ui/
│       ├── MainActivity.kt
│       └── theme/Theme.kt
└── res/values/strings.xml
```

## 构建

```bash
gradle assembleRelease
```

## 使用方式（仅限合规测试）

1. 使用自有测试设备并安装编译产物。
2. 在 LSPosed 管理器中启用模块并仅勾选您拥有合法测试授权的目标 App。
3. 强行停止目标 App 后重新启动。

---

# 免责声明与使用条款（DISCLAIMER & TERMS OF USE）

> 请在使用前逐条阅读。**任何形式的获取、访问、克隆、下载、编译、安装、运行、修改或二次分发行为，均视为您已完整阅读、理解并无条件接受本免责声明的全部内容。**

## 1. 项目性质与唯一用途
1.1 本项目为**纯技术学习、安全研究、逆向工程教学与自有测试环境流量排查**用途的开源代码示例。
1.2 本项目仅用于分析 Android 平台 BoringSSL / Cronet / TTNet 的证书校验结构，以及理解 Native 层 Inline Hook 与 Xposed 模块开发原理。
1.3 本项目**不提供**任何针对特定线上服务、特定账号或第三方应用的黑客工具、破解服务、抓包代做服务或成品分发渠道。
1.4 本项目作者及贡献者**从未授权、鼓励或支持**任何人将其用于任何违法、违规、侵权或未经授权的场景。

## 2. 严禁的非法与不当用途
您**绝对禁止**将本项目及其任何衍生代码、二进制文件用于以下用途（包括但不限于）：
- 对任何未经您合法授权或不属于您的应用、服务器、账号、设备、网络进行抓包、监听、拦截、解密或数据收集；
- 绕过他人系统安全保护、访问控制、反作弊机制、风控策略、付费墙、身份认证或数字版权管理（DRM）；
- 窃取、抓取、倒卖他人账号、密码、Cookie、Token、通信内容、个人信息、隐私数据或商业机密；
- 批量爬虫、数据抓取、黑灰产工具、诈骗、钓鱼、木马、外挂、薅羊毛、刷量或任何破坏网络秩序的行为；
- 修改、打包、伪装为恶意软件、病毒、后门或捆绑恶意插件进行传播；
- 侵犯任何个人或组织的著作权、商标权、专利权、商业秘密或其他合法权益；
- 其他违反所在国家或地区法律法规、监管规定及公共道德的行为。

## 3. 法律法规合规声明
3.1 使用者应严格遵守所在国家或地区的全部适用法律法规，包括但不限于《中华人民共和国网络安全法》《中华人民共和国数据安全法》《中华人民共和国个人信息保护法》《中华人民共和国著作权法》《中华人民共和国刑法》（含第二百八十五条、第二百八十六条等计算机犯罪相关条款）以及目标应用/平台所在地的法律法规。
3.2 使用者应严格遵守目标平台的用户协议、服务条款及开发者协议。
3.3 **因使用或滥用本项目产生的一切法律风险、行政责任、民事赔偿或刑事责任，由使用者本人独立、完全承担，作者与贡献者不承担任何连带或补充责任。**

## 4. 非官方关联与商标声明
4.1 本项目为独立开源学习项目，与**抖音、字节跳动（ByteDance）、TTNet、Chromium、Google、Android、LSPosed、YukiHook、ShadowHook、CenterHook、Reqable** 等任何公司、组织、开源项目或平台**均无任何官方关联、合作、赞助、授权或认可关系**。
4.2 项目名称、README 及代码中提及的任何应用名、公司名、商标、产品名（包括但不限于 "Douyin" / "抖音" / "FxxkDouyinSSL" 等）仅用于客观描述技术现象或指代协议栈名称，相关商标权、著作权及全部合法权益归各自权利人所有。
4.3 如任何权利人认为本项目名称、描述或代码内容存在不当引用或不希望被提及，请通过 Issue 或 GitHub 联系作者，作者将在核实后第一时间配合修改或下架。

## 5. 技术风险与兼容性免责
5.1 本项目按“现状”开源，**不保证任何版本下的稳定性、可用性、兼容性或安全性**。
5.2 Native Inline Hook 与 Xposed 注入存在天然风险，包括但不限于：目标 App 崩溃、闪退、卡死、白屏、数据损坏、封号、触发风控/反作弊/完整性校验、设备异常、系统不稳定等。
5.3 不同应用版本、系统版本、CPU 架构（arm64-v8a / armeabi-v7a）及加固/混淆方案可能导致 Hook 失败、进程异常或行为不一致，作者不承诺提供适配支持。
5.4 使用者应自行在具备完整备份与隔离条件的自有测试设备上进行测试，**切勿在主力设备、生产环境或包含敏感数据的环境中使用**。

## 6. 无担保与责任限制
6.1 本项目的全部源代码、文档、脚本及编译产物均以 **“AS IS”（按现状）** 提供，不附带任何明示或默示的担保，包括但不限于适销性、特定用途适用性、不侵权、无错误、无病毒或无中断运行的担保。
6.2 在任何情况下，作者、维护者或任何贡献者均**不对**因使用、无法使用、修改、传播或依赖本项目而导致的任何直接、间接、偶然、特殊、惩罚性或后果性损害承担责任，包括但不限于：数据丢失、设备故障、账号封禁、利润损失、业务中断、隐私泄露、名誉损害、行政处罚或第三方索赔，无论是否已被告知此类损害发生的可能性。
6.3 即便本项目存在缺陷、错误或安全漏洞，作者与贡献者亦无义务提供修复、更新、技术支持或维护服务。

## 7. 分发、传播与衍生作品限制
7.1 任何个人或组织在遵守 MIT 许可证及本免责声明的前提下，可自由学习、修改、编译本项目源码。
7.2 任何转载、分发、二次发布、打包或衍生作品**必须完整保留本免责声明与开源协议原文**，且不得删除、篡改或弱化其中任何免责条款。
7.3 **严禁将本项目用于商业销售、付费分发、灰产打包、引流变现，或以任何形式暗示作者对其提供官方支持、背书或安全保证。**

## 8. 英文简要免责声明（English Summary Disclaimer）
This project is provided strictly for **educational, security research, and authorized self-testing purposes only**. It is **not** affiliated with, endorsed by, or sponsored by Douyin, ByteDance, Google, Android, LSPosed, YukiHook, ShadowHook, or any other entity. Any trademarks mentioned belong to their respective owners.

**YOU MUST NOT** use this project or any derivative work to intercept, decrypt, scrape, or access any system, application, account, or network without explicit legal authorization from the owner. You are solely responsible for complying with all applicable laws, regulations, and terms of service in your jurisdiction.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED. IN NO EVENT SHALL THE AUTHORS OR CONTRIBUTORS BE LIABLE FOR ANY CLAIM, DAMAGES, ACCOUNT BANS, LEGAL LIABILITIES, DATA LOSS, OR OTHER LIABILITY ARISING FROM, OUT OF, OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## 9. 条款生效与最终解释
9.1 您获取、下载、克隆、阅读、编译、安装、运行或分发本项目的行为，即构成对本免责声明的完整接受。
9.2 如您不同意本免责声明的任何内容，请立即停止一切使用行为并删除本项目全部源码与构建产物。
9.3 开源许可证（[MIT License](LICENSE)）与本免责声明并行适用；在涉及法律合规与责任限制的范围内，本免责声明构成使用本项目的特别前提条件。
