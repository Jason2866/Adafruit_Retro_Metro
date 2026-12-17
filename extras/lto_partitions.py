Import("env")

# Increase the number of LTO partitions. With the default partitioning,
# esp_hw_support's DRAM log tag and esp_system's IPC mutex buffer end up in
# the same LTRANS object, where their mixed section types conflict.
# -flto=N only sets the number of parallel jobs; the partition count is a
# --param (GCC default 128).
env.Append(LINKFLAGS=["--param=lto-partitions=256"])
