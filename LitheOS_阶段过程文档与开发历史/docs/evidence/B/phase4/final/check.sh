set -ex
out=$1
bash docs/phase4/third/host.sh
python3 -B tools/crash/report.py --input build/b45/negative --output "$out" || test $? = 1
cat "$out/comparison.csv"
grep -F '0/3' "$out/comparison.html"
grep -Fx 'log,create,original,3,3,0,0,0,0,0,3,0,0' "$out/comparison.csv"
