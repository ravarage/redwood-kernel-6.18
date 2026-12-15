# source this: kernel builds with the clang the daily build dir was configured with (23.1.5)
T=/home/rava/kernal/tools/toolchain-clang-23.1.5
export PATH=$T/usr/bin:$PATH LD_LIBRARY_PATH=$T/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
