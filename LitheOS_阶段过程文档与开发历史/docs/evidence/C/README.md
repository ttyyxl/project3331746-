# C 独立证据

[阶段索引](../../members/C/README.md)列出原记录和提交。[存储实验](../../members/C/phase3/C_STORAGE_EXPERIMENT.md)记录历史实验方法。[ABC 联合证据](../ABC/)另行核对。

原始包由 C 本地保管，需向 C 获取授权副本。以下哈希用于下载后校验，仓库不包含这些附件。第 3 次包括回归与切点包，第 4 次仅确认日志目录，第 5～9 次各有独立包。汇总包另含第 7～9 次证据、第 8 次镜像与来源清单，不能替代最终 b411 矩阵。

```text
c10cbda8c378ae2af08699eb01deb5bec50af8485214e721d2525946d0f6c59d  C3-60208cf.tar.gz
6cd8b3633b7f5ec9dbd8e285edbe8e346bfbe3e2429c240f1e5e0d7ac679a107  C3-cuts01.tar.gz
1ee2c3e6525a1c26b7356e98309642dc726e434ae78d0fdb0235b34c3020cabb  C5-evidence.tar.gz
cf648ea0eb12be618e4bfd73c2e9396e909299def136f3ebc49fffe9f3d83170  C6-evidence.tar.gz
6a0d26283ec2d19ebdc86b3d79017180ed6be596a8e2906c3eeefb9f5a8a0fd8  C7-evidence.tar.gz
7168d65cdd45a5cca2a3ddd25c7b68cfb1e98be1ec1a2de4f99d15c9b8223f37  C8-evidence.tar.gz
5e1032aaaf71f9aa389cc5bde596cc0436dae7ffe949dfa33d652ebda36677ca  C9-evidence.tar.gz
fcc031b45a8529e8a89914e4be0c7eba6c799a222739b3885b8e3f8779018bdd  C-ABC-local-89c5648.tar.gz
```

先用 `sha256sum 文件名` 对照对应行。汇总包解压后，在包含内部清单的目录执行 `sha256sum -c SHA256SUMS`。本轮本地目录内的七项均已通过核对。
