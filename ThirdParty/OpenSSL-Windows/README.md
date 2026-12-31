# OpenSSL 3.5.10 for MSVC x64

Windows 构建只需 Visual Studio。根目录 CMake 按与 macOS 相同的 SHA-256
下载并校验上游源码。本目录保存上游工具生成的头文件、参数表、DER 常量和
两份源文件清单，使构建机无需运行 Perl、NASM 或下载可执行文件。
所有 C 文件在本机编译。许可证见 `../licenses/OpenSSL.txt`。

更新版本时，用根目录固定的源码包，在解压出的 `openssl-3.5.10` 旁新建空目录，
在其中创建 `cross.conf`。配置继承 VC-WIN64A，用 Unix Makefile 在 Unix
主机上生成源文件。禁用汇编、动态模块和配置文件自动加载。

```perl
my %targets = (
    "VC-cross" => {
        inherit_from => [ "VC-WIN64A" ],
        build_scheme => [ "unified", "unix" ],
        build_file => "Makefile",
        perl_platform => "Unix",
    },
);
```

在同一空目录生成文件，固定构建时间以便复现。

```sh
perl ../openssl-3.5.10/Configure --config=./cross.conf VC-cross no-asm no-shared no-tests no-docs no-apps no-module no-autoload-config no-dso no-engine --prefix=/openssl --libdir=lib
make build_generated
SOURCE_DATE_EPOCH=0 make crypto/buildinf.h $(grep -oE '^providers/common/(der/der_[a-z0-9_]+_gen.c|include/prov/der_[a-z0-9_]+.h):' Makefile | tr -d :)
```

保留生成目录里的所有 `.h` 和 `.c` 文件及其相对目录。分别读取 Makefile 中
`libcrypto.a` 和 `libssl.a` 的依赖列表（先合并续行），取每个 `.o` 规则的
第一个 `.c` 依赖，去掉 `../openssl-3.5.10/` 前缀，按字节排序后逐行存为
`crypto.txt` 和 `ssl.txt`。升级时一并核对编译宏和头文件搜索路径。
