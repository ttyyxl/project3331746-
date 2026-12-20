# B → A · workload 接口复核

**UNCHANGED（声明）**。继续以 917b504e9c8d2419993655a6710486b867f044bf 的 kernel/workload.h 为准。开工时 git show 与工作文件逐字节一致，两个 blob 见 base.txt。第六批保留头文件 blob 92a27317e17a4a01b6da859e640d40bdd5bbeccc。实现为 **COMPATIBLE_CHANGE**，workload.c 从 49c8b2338ff21e998722d5ac8d1e8f67aeaa9a79 变为 8fdf8fd7b16cccb82dff371c51581cc02b8c676e，见 pinned.txt 和第六次记录第 6 节。未改 syscall 或公共布局。

|签名或字段|调用与返回|生命周期和失败|
|---|---|---|
|int b_configure(const struct b_launch *)|每次启动一次，安装成功 0，缺字段或不支持 -EINVAL，重复 -EBUSY|调用时借用三个 const char *，新实现将 mode/scenario/journal 规范化到静态字符串，回调须全程有效|
|uint64_t (*writes)(void)|OP_END 前读取 A 的 trace_write_count()|成功块写的绝对游标，无单独 B 计数|
|void (*emit)(const struct b_event *)|BEGIN、真实分派、END，失败同样配对|栈事件仅同步借用，不能留指针，不能递归发事件|
|void (*finish)(int status)|结束一次，活动操作中忽略重复收尾，常规退出待回收后调用|参数为退出状态或启动负错误。恢复结果未接通时 0 转 -ENOSYS，回调无返回|
|const char *b_scenario(void)、bool b_recovery_only(void)|读取选定场景和模式|未配置场景为 NULL，标志本身不能证明配置成功|
|uint64_t b_active_op(void)|操作内为从 1 开始的关联 ID，外部为 0|单一测试进程范围，不是全局 seq 或 txn_id|
|void b_observe(struct trapframe *, void (*)(struct trapframe *))|仅测试构建，保留分派次数与 a0 结果|非变更调用直接透传，恢复模式不发 OP，实际启动门禁在 init_boot_start|
|int b_install_args(struct aspace *)|向未发布地址空间安装 workload 和场景作为 argv，成功 0|缺场景 -EINVAL，过长 -EFBIG，复制错误回传，init_spawn_image 负责释放|

b_event 中 event/op/path 是 const char *，op_id、length、after_write_index 为 uint64_t，return_value 为 int64_t。仅固定 /probe ELF 的 O_CREATE、write、mkdir、unlink 受观察，重新打开、关闭不重复计数。每次启动只配置一次，不提供跨运行清零接口。

旧 tests/b4_launch.c 的 12 次运行与新增 tests/b46_launch.c 的 24 次运行见 retest.txt。cursor.txt 验证成功与失败共享同一写游标。combined.txt 和 raw/boots/ 验证真实用户失败事件。适配器私有入口位于 kernel/workload_a.h，A 不必改动原回调结构。
