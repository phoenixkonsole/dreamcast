cd $LAB/xd/saturn; source $KOS_BASE/environ.sh
rm -f ../build/saturn/jit.elf; make -j4 -k jit-test TESTS=$1 2>&1 | grep -E "[Ee]rror:|undefined"; [ -f ../build/saturn/jit.elf ] || { echo NOT BUILT; exit 1; }; $LAB/fly.sh $PWD/../build/saturn/jit.elf "JIT TEST" ${2:-25} $LAB/flyx.log
