# 构建与运行

## 构建源码

用 Visual Studio 打开 `IsaacLens.sln`，选择 `Release | Win32`。需要 MSVC `v145`、C++20、Windows SDK 和 C++ 桌面开发组件。使用 `Win32` 而不是 `x64`。

也可以在仓库根目录打开 PowerShell 7：

~~~powershell
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\Current\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw '找不到 MSBuild；请安装 Visual Studio 的 C++ 桌面开发组件。' }
& $msbuild .\IsaacLens.sln /m /p:Configuration=Release /p:Platform=Win32 /p:CopyControllerAssets=false
if ($LASTEXITCODE -ne 0) { throw '构建失败' }
~~~

主程序、代理和兼容工具在 `build\Release`，主测试程序在 `test_artifacts\Release`。构建本身不会联网下载数据库或游戏素材。

## 本地运行和测试

1. 准备合法取得的、与当前构建代际匹配的完整便携包。把它复制到新的本地测试目录，保留 `isaac_lens.db`、数据库清单、各图鉴 TSV、SQLite 与 C++ 运行库 DLL，以及各个图标、字体和媒体目录。
2. 若只想查看软件，直接运行完整包里的 `IsaacLens.exe`。若要试用自己构建的二进制，在测试副本中同时使用同批构建的 `IsaacLens.exe`、`IsaacLens.Agent.dll` 和 `IsaacLens.Compatibility.exe`，避免混用不同版本。原发布包不用改动。
3. 运行离线主回归时，用 `ISAAC_LENS_TEST_PACKAGE` 指向完整包，并在仓库根目录执行测试。需要资源的用例不能只用源码快照验证。

~~~powershell
$env:ISAAC_LENS_TEST_PACKAGE = 'D:\IsaacLens\我的便携测试副本'
& .\test_artifacts\Release\IsaacLens.Controller.Tests.exe
if ($LASTEXITCODE -ne 0) { throw '有离线用例未通过；检查日志及便携资源路径。' }
~~~

`tests\GameBuild.Tests.vcxproj` 可独立构建版本识别/ABI 单元测试；测试使用合成输入，不需要游戏进程。若自行改包并需要生成新的身份记录，只在测试副本运行 `tools\validate_release.ps1`，它会写入校验结果。

## 可选扩展词库

公开仓库不附带第三方项目生成的 `src/controller/isaacbox_search_keywords.h`。未提供该文件时，中文图鉴、拼音、编号及本地资料自带搜索词仍可用，只缺上游补充搜索词。已确认具备所需使用权限的开发者可以运行 `tools\generate_isaacbox_search_keywords.ps1`，按上游固定版本在本地生成；该文件默认被 Git 忽略。正式便携包本身没有改变。

## 源码布局

- `src/controller`：Win32 界面、离线资料、搜索、配装、操作队列和回读。
- `src/agent`：游戏端适配实现。
- `src/shared`：控制器与代理共享的协议和数据规则。
- `tests`：离线回归与专项测试。
- `tools`：只读兼容性诊断、开发期 UI 测量和发布核验。
