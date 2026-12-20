set -ex
make b4-consumer
for pattern in 'test_crash*.py' test_b_closure.py test_b_syscall_adapters.py test_foreground.py; do
    timeout 90 python3 -B -m unittest discover -s tests -p "$pattern" -v
done
