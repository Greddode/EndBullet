// Windows laptops with two GPUs: the NVIDIA and AMD drivers look for these exports in the exe
// and then run the program on the dedicated GPU. Compiled into every executable that links
// the engine (engine/CMakeLists.txt), since a DLL's exports do not count. Off with the CMake
// option EB_DEDICATED_GPU.
#ifdef _WIN32
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#endif
typedef int eb_gpu_exports_not_empty;
