# ZGPU004 experimental
DX11/Vulkan shared shader candidate: reject empty lane ranges; hoist depth key; reject nonwinning depth before owner edge tests. Existing two-pass depth/owner semantics retained. Run BENCH_Z_GPU.bat. Compare against ZGPU003 on identical hardware and settings. No engine integration or adaptive dispatch yet. CI software parity is not hardware performance validation.
