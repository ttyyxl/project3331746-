set -ex
mkdir -p build/b44
cc -std=c11 -O2 -flto -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all -DB_C_FS_MOUNT -DB_FS_V1 -Itests/b_contract -Iinclude tests/b4_pipe.c kernel/pipe.c kernel/pipe_file.c kernel/fd.c -o build/b44/pipe
ulimit -c 0
timeout 10 build/b44/pipe
