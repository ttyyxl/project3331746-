set -ex
out=$1
mkdir "$out"
make -B MODE=phase3 all
bash docs/phase4/third/targets.sh "$out/guest"
